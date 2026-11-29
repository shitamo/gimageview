/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: what scripts ask the gimv running to do (gimv-ctl).  See
 * gimv_ctl.h.
 *
 * One method on the session bus: Run (the arguments of gimv-ctl, its
 * folder, what it read from its standard input) -> (the exit status, the
 * standard output, the standard error).  The commands are here, so that
 * gimv-ctl stays a messenger.
 *
 *   version
 *   rename [--dry-run] PATH NEW-NAME
 *   rename-list [--yes] [--dry-run] LIST|-
 *   move [--yes] [--dry-run] PATH... DIR
 *   trash [--yes] [--dry-run] PATH...
 *   undo                         the last renaming or moving given back
 *   find [--name GLOB] [--tag TAG] [--not-tag TAG] [--person NAME]
 *        [--auto-tag TAG] [--dir DIR] [--from DATE] [--to DATE]
 *   tags PATH...  /  tag-add --tag TAG... PATH...  /  tag-remove --tag TAG... PATH...
 *   comment PATH  /  comment-set PATH TEXT|-
 *   bookmarks  /  bookmark-add PATH...  /  bookmark-remove PATH...
 *   open [--dir] [--recursive] [--dot] [--ignore-ext] [--image|--thumbnail]
 *        [--imagewin] [--thumbwin] [--wait] [PATH...]
 *                                the files opened as "gimv PATH..." does it
 *                                (a second gimv gives its files to this one);
 *                                --wait: answered when the windows and tabs
 *                                showing the files are closed
 *   (for gimv itself: open --display NAME --config DIR --hold ..., then
 *    wait ID: the second gimv ends when its files are closed, as it would
 *    have ended on its own; a gimv on another display or with other
 *    settings is not asked: GIMV_CTL_NOT_HERE)
 *
 * The lines written for scripts: a word, then the paths, by tabs
 * ("renamed<TAB>old<TAB>new", "exists<TAB>old<TAB>new<TAB>line", ...).
 * A list is shown in gimv to be confirmed unless --yes is given.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "gimv_ctl.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "gimageview.h"
#include "dirview.h"
#include "fileload.h"
#include "fileutil.h"
#include "fr-archive.h"
#include "gimv_bookmark.h"
#include "gimv_comment.h"
#include "gimv_ctl_list.h"
#include "gimv_image.h"
#include "gimv_image_info.h"
#include "gimv_image_win.h"
#include "gimv_list_view.h"
#include "gimv_rename_files.h"
#include "gimv_thumb_view.h"
#include "gimv_thumb_win.h"
#include "prefs.h"

#ifdef ENABLE_INDEX
#  include "gimv_index.h"
#  include "gimv_index_db.h"
#  include "gimv_index_search.h"
#  include "gimv_index_tags.h"
#endif

static const gchar introspection_xml[] =
   "<node>"
   "  <interface name='" GIMV_CTL_INTERFACE "'>"
   "    <method name='Run'>"
   "      <arg type='as' name='argv' direction='in'/>"
   "      <arg type='s' name='cwd' direction='in'/>"
   "      <arg type='s' name='input' direction='in'/>"
   "      <arg type='i' name='status' direction='out'/>"
   "      <arg type='s' name='out' direction='out'/>"
   "      <arg type='s' name='err' direction='out'/>"
   "    </method>"
   "  </interface>"
   "</node>";

static GDBusNodeInfo *introspection = NULL;

/* the last renaming: given back by "undo" (the paths after, the paths
   before) */
static GPtrArray *last_to = NULL, *last_from = NULL;
static gboolean last_moved = FALSE;      /* moved (otherwise renamed) */

/* what is done to the rows */
typedef enum { KIND_RENAME, KIND_MOVE, KIND_TRASH } Kind;

typedef struct {
   GDBusMethodInvocation *inv;
   GString               *out, *err;
   gchar                 *cwd;
   gchar                 *input;
   gint                   status;   /* answered later (open --wait, wait) */
} Req;


static void
req_finish (Req *r, gint status)
{
   g_dbus_method_invocation_return_value (r->inv,
                                          g_variant_new ("(iss)", status,
                                                         r->out->str, r->err->str));
   g_string_free (r->out, TRUE);
   g_string_free (r->err, TRUE);
   g_free (r->cwd);
   g_free (r->input);
   g_free (r);
}


/* the options (--x or --x VALUE) and the rest */
typedef struct {
   GHashTable *flags;      /* "--yes" -> "" */
   GPtrArray  *values;     /* "--tag", "A", "--tag", "B", ... */
   GPtrArray  *rest;
} Args;

static void
args_free (Args *a)
{
   g_hash_table_unref (a->flags);
   g_ptr_array_unref (a->values);
   g_ptr_array_unref (a->rest);
   g_free (a);
}


/* the options with a value: names; the others are flags */
static Args *
args_parse (gchar **argv, const gchar * const *with_value, const gchar * const *flags,
            GString *err)
{
   Args *a = g_new0 (Args, 1);
   gboolean opts = TRUE;
   gint i;

   a->flags = g_hash_table_new (g_str_hash, g_str_equal);
   a->values = g_ptr_array_new ();
   a->rest = g_ptr_array_new ();

   for (i = 1; argv[i]; i++) {
      const gchar *s = argv[i];
      if (opts && !strcmp (s, "--")) {
         opts = FALSE;
      } else if (opts && g_str_has_prefix (s, "--")) {
         if (with_value && g_strv_contains (with_value, s)) {
            if (!argv[i + 1]) {
               g_string_append_printf (err, _("%s needs a value.\n"), s);
               args_free (a);
               return NULL;
            }
            g_ptr_array_add (a->values, (gpointer) s);
            g_ptr_array_add (a->values, argv[++i]);
         } else if (flags && g_strv_contains (flags, s)) {
            g_hash_table_add (a->flags, (gpointer) s);
         } else {
            g_string_append_printf (err, _("Unknown option: %s\n"), s);
            args_free (a);
            return NULL;
         }
      } else {
         g_ptr_array_add (a->rest, (gpointer) s);
      }
   }
   return a;
}


/******************************************************************************
 *   renaming
 ******************************************************************************/

/* the rows to rename checked together: names taken, twice, going round */
static void
check_rows (GPtrArray *rows)
{
   GPtrArray *ok = g_ptr_array_new ();
   const gchar **paths, **new_paths;
   GimvRenameState *states;
   guint i;

   for (i = 0; i < rows->len; i++) {
      GimvCtlRow *row = g_ptr_array_index (rows, i);
      if (row->state == GIMV_CTL_ROW_OK) g_ptr_array_add (ok, row);
   }
   if (!ok->len) {
      g_ptr_array_free (ok, TRUE);
      return;
   }
   paths = g_new (const gchar *, ok->len);
   new_paths = g_new (const gchar *, ok->len);
   states = g_new (GimvRenameState, ok->len);
   for (i = 0; i < ok->len; i++) {
      GimvCtlRow *row = g_ptr_array_index (ok, i);
      paths[i] = row->path;
      new_paths[i] = row->new_path;
   }
   gimv_rename_plan_check (paths, new_paths, ok->len, states);
   for (i = 0; i < ok->len; i++) {
      GimvCtlRow *row = g_ptr_array_index (ok, i);
      switch (states[i]) {
      case GIMV_RENAME_OK:     break;
      case GIMV_RENAME_SAME:   row->state = GIMV_CTL_ROW_SAME; break;
      case GIMV_RENAME_TWICE:  row->state = GIMV_CTL_ROW_TWICE; break;
      case GIMV_RENAME_ROUND:  row->state = GIMV_CTL_ROW_ROUND; break;
      case GIMV_RENAME_BAD:    row->state = GIMV_CTL_ROW_BAD_NAME; break;
      default:                 row->state = GIMV_CTL_ROW_EXISTS; break;
      }
   }
   g_free (paths);
   g_free (new_paths);
   g_free (states);
   g_ptr_array_free (ok, TRUE);
}


static gboolean
is_problem (GimvCtlRow *row)
{
   return row->state != GIMV_CTL_ROW_OK && row->state != GIMV_CTL_ROW_SAME;
}


static void
row_line (GString *s, const gchar *word, GimvCtlRow *row)
{
   g_string_append_printf (s, "%s\t%s\t%s", word, row->path,
                           row->new_path ? row->new_path : "");
   if (row->line) g_string_append_printf (s, "\t%u", row->line);
   g_string_append_c (s, '\n');
}


/* the problems (and with all, the rows left as they are too) */
static guint
write_rows (GString *out, GPtrArray *rows, gboolean all)
{
   guint i, problems = 0;

   for (i = 0; i < rows->len; i++) {
      GimvCtlRow *row = g_ptr_array_index (rows, i);
      if (is_problem (row)) problems++;
      if (all || is_problem (row))
         row_line (out, gimv_ctl_row_state_word (row->state), row);
   }
   return problems;
}


/* the views of the folders renamed in: read again */
static void
refresh_dirs (GHashTable *dirs)
{
   GHashTableIter it;
   gpointer key;

   g_hash_table_iter_init (&it, dirs);
   while (g_hash_table_iter_next (&it, &key, NULL)) {
      gchar *slash = g_strconcat ((const gchar *) key, "/", NULL);
      GimvThumbView *tv = gimv_thumb_view_find_opened_dir (slash);
      if (tv) gimv_thumb_view_refresh_list (tv);
      g_free (slash);
   }
}


typedef struct {
   const gchar **from, **to;
   GString      *out;
   GPtrArray    *done_from, *done_to;
   GHashTable   *dirs;
} RunData;

static void
cb_one_done (guint i, gint error, gpointer data)
{
   RunData *d = data;

   if (!error) {
      gimv_thumb_view_rename_extras_path (d->from[i], d->to[i]);
      g_string_append_printf (d->out, "renamed\t%s\t%s\n", d->from[i], d->to[i]);
      g_ptr_array_add (d->done_from, g_strdup (d->from[i]));
      g_ptr_array_add (d->done_to, g_strdup (d->to[i]));
      g_hash_table_add (d->dirs, g_path_get_dirname (d->to[i]));
   } else {
      g_string_append_printf (d->out, "error\t%s\t%s\t%s\n", d->from[i], d->to[i],
                              g_strerror (error));
   }
}


/* from[i] to to[i] (all wanted); the number renamed; what was done kept
   for undo */
static guint
run_paths (const gchar **from, const gchar **to, guint n, gboolean move, GString *out)
{
   gboolean *wanted = g_new (gboolean, n), *done = g_new0 (gboolean, n);
   RunData d = { from, to, out,
                 g_ptr_array_new_with_free_func (g_free),
                 g_ptr_array_new_with_free_func (g_free),
                 g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL) };
   guint i, count = 0;

   if (move) {
      /* to another folder (another file system too: copied then deleted);
         nothing overwritten */
      for (i = 0; i < n; i++) {
         GFile *src = g_file_new_for_path (from[i]), *dst = g_file_new_for_path (to[i]);
         GError *error = NULL;

         if (g_file_move (src, dst, G_FILE_COPY_NOFOLLOW_SYMLINKS | G_FILE_COPY_ALL_METADATA,
                          NULL, NULL, NULL, &error)) {
            gimv_thumb_view_rename_extras_path (from[i], to[i]);
            g_string_append_printf (out, "moved\t%s\t%s\n", from[i], to[i]);
            g_ptr_array_add (d.done_from, g_strdup (from[i]));
            g_ptr_array_add (d.done_to, g_strdup (to[i]));
            g_hash_table_add (d.dirs, g_path_get_dirname (from[i]));
            g_hash_table_add (d.dirs, g_path_get_dirname (to[i]));
            count++;
         } else {
            g_string_append_printf (out, "error\t%s\t%s\t%s\n", from[i], to[i], error->message);
            g_error_free (error);
         }
         g_object_unref (src);
         g_object_unref (dst);
      }
   } else {
      for (i = 0; i < n; i++) wanted[i] = TRUE;
      count = gimv_rename_plan_run (from, to, n, wanted, done, cb_one_done, &d);
   }
   refresh_dirs (d.dirs);
   g_hash_table_destroy (d.dirs);

   if (count) {
      if (last_from) g_ptr_array_unref (last_from);
      if (last_to) g_ptr_array_unref (last_to);
      last_from = d.done_from;
      last_to = d.done_to;
      last_moved = move;
   } else {
      g_ptr_array_unref (d.done_from);
      g_ptr_array_unref (d.done_to);
   }
   g_free (wanted);
   g_free (done);
   return count;
}


/* the rows to the trash: the comment and the bookmark stay (they come
   back with the file from the trash) */
static guint
trash_paths (const gchar **paths, guint n, GString *out)
{
   GHashTable *dirs = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
   guint i, count = 0;

   for (i = 0; i < n; i++) {
      GFile *file = g_file_new_for_path (paths[i]);
      GError *error = NULL;

      if (g_file_trash (file, NULL, &error)) {
         g_string_append_printf (out, "trashed\t%s\n", paths[i]);
         g_hash_table_add (dirs, g_path_get_dirname (paths[i]));
         count++;
      } else {
         g_string_append_printf (out, "error\t%s\t\t%s\n", paths[i], error->message);
         g_error_free (error);
      }
      g_object_unref (file);
   }
   refresh_dirs (dirs);
   g_hash_table_destroy (dirs);
   return count;
}


/* the rows that are OK done; the status */
static gint
run_rows (Req *r, GPtrArray *rows, Kind kind)
{
   GPtrArray *from = g_ptr_array_new (), *to = g_ptr_array_new ();
   guint i, problems = 0, count;

   for (i = 0; i < rows->len; i++) {
      GimvCtlRow *row = g_ptr_array_index (rows, i);
      if (row->state == GIMV_CTL_ROW_OK) {
         g_ptr_array_add (from, row->path);
         g_ptr_array_add (to, row->new_path);
      }
   }
   problems = write_rows (r->out, rows, FALSE);
   if (!from->len)
      count = 0;
   else if (kind == KIND_TRASH)
      count = trash_paths ((const gchar **) from->pdata, from->len, r->out);
   else
      count = run_paths ((const gchar **) from->pdata, (const gchar **) to->pdata,
                         from->len, kind == KIND_MOVE, r->out);
   if (count < from->len) problems += from->len - count;
   if (count)
      g_string_append_printf (r->err,
                              kind == KIND_MOVE ? ngettext ("%u file moved.\n",
                                                            "%u files moved.\n", count)
                            : kind == KIND_TRASH ? ngettext ("%u file moved to the trash.\n",
                                                             "%u files moved to the trash.\n", count)
                            : ngettext ("%u file renamed.\n", "%u files renamed.\n", count),
                              count);
   if (problems)
      g_string_append_printf (r->err, ngettext ("%u file could not be done.\n",
                                                "%u files could not be done.\n",
                                                problems), problems);
   g_ptr_array_free (from, TRUE);
   g_ptr_array_free (to, TRUE);
   return problems ? GIMV_CTL_FAILED : GIMV_CTL_OK;
}


/******************************************************************************
 *   the list shown in gimv to be confirmed
 ******************************************************************************/

enum { COL_STATE, COL_NAME, COL_NEW, COL_DIR, N_COLS };

typedef struct {
   Req       *req;
   GPtrArray *rows;
   Kind       kind;
   GtkWidget *window;
   gboolean   decided;
} Confirm;


static const gchar *
state_text (GimvCtlRowState state, Kind kind)
{
   switch (state) {
   case GIMV_CTL_ROW_OK:        return kind == KIND_MOVE ? _("To be moved")
                                     : kind == KIND_TRASH ? _("To the trash")
                                     : _("To be renamed");
   case GIMV_CTL_ROW_SAME:      return _("No change");
   case GIMV_CTL_ROW_NO_NAME:   return _("No new name");
   case GIMV_CTL_ROW_MISSING:   return _("Not found");
   case GIMV_CTL_ROW_BAD_NAME:  return _("Not a name");
   case GIMV_CTL_ROW_OTHER_DIR: return _("Another folder");
   case GIMV_CTL_ROW_EXISTS:    return _("The name is taken");
   case GIMV_CTL_ROW_TWICE:     return _("The same name twice");
   case GIMV_CTL_ROW_ROUND:     return _("Names going round");
   default:                     return "";
   }
}


static void
confirm_decide (Confirm *c, gboolean rename)
{
   if (c->decided) return;
   c->decided = TRUE;
   if (rename) {
      req_finish (c->req, run_rows (c->req, c->rows, c->kind));
   } else {
      write_rows (c->req->out, c->rows, FALSE);
      g_string_append (c->req->err, _("Cancelled in gimv: nothing done.\n"));
      req_finish (c->req, GIMV_CTL_CANCELLED);
   }
   c->req = NULL;
}


static void
cb_confirm_rename (GtkButton *b, Confirm *c)
{
   confirm_decide (c, TRUE);
   gtk_window_destroy (GTK_WINDOW (c->window));
}


static void
cb_confirm_cancel (GtkButton *b, Confirm *c)
{
   gtk_window_destroy (GTK_WINDOW (c->window));
}


static void
confirm_free (gpointer p)
{
   Confirm *c = p;

   /* closed: as cancelled */
   confirm_decide (c, FALSE);
   g_ptr_array_unref (c->rows);
   g_free (c);
}


static void
confirm_show (Req *r, GPtrArray *rows, Kind kind)
{
   Confirm *c = g_new0 (Confirm, 1);
   GtkWidget *window, *vbox, *label, *scroll, *view, *bbox, *cancel, *rename;
   GListStore *store = g_list_store_new (GIMV_TYPE_ROW);
   guint i, n_ok = 0, n_problems = 0;
   gchar *text;
   GtkEventController *keys;

   c->req = r;
   c->rows = g_ptr_array_ref (rows);
   c->kind = kind;

   for (i = 0; i < rows->len; i++) {
      GimvCtlRow *row = g_ptr_array_index (rows, i);
      gchar *name, *new_name, *dir;
      GimvRow *gr;

      if (row->state == GIMV_CTL_ROW_OK) n_ok++;
      else if (is_problem (row)) n_problems++;
      if (row->state == GIMV_CTL_ROW_SAME) continue;
      name = g_filename_display_basename (row->path);
      if (kind == KIND_MOVE && row->new_path) {
         gchar *d = g_path_get_dirname (row->new_path);
         new_name = g_filename_display_name (d);
         g_free (d);
      } else {
         new_name = row->new_path ? g_filename_display_basename (row->new_path) : g_strdup ("");
      }
      {
         gchar *d = g_path_get_dirname (row->path);
         dir = g_filename_display_name (d);
         g_free (d);
      }
      gr = gimv_row_new (N_COLS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
      gimv_row_set (gr, COL_STATE, state_text (row->state, kind), COL_NAME, name,
                    COL_NEW, new_name, COL_DIR, dir, -1);
      g_list_store_append (store, gr);
      g_object_unref (gr);
      g_free (name);
      g_free (new_name);
      g_free (dir);
   }

   window = gtk_window_new ();
   c->window = window;
   g_object_set_data_full (G_OBJECT (window), "gimv-ctl-confirm", c, confirm_free);
   gtk_window_set_title (GTK_WINDOW (window),
                         kind == KIND_MOVE ? _("Move Files (gimv-ctl)")
                       : kind == KIND_TRASH ? _("Move Files to the Trash (gimv-ctl)")
                       : _("Rename from a List (gimv-ctl)"));
   gtk_window_set_default_size (GTK_WINDOW (window), 820, 520);

   vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 8);
   gtk_widget_set_margin_start (vbox, 12);
   gtk_widget_set_margin_end (vbox, 12);
   gtk_widget_set_margin_top (vbox, 12);
   gtk_widget_set_margin_bottom (vbox, 12);
   gtk_window_set_child (GTK_WINDOW (window), vbox);

   if (kind == KIND_MOVE)
      text = g_strdup_printf (ngettext ("A script asks to move %u file.",
                                        "A script asks to move %u files.", n_ok + n_problems),
                              n_ok + n_problems);
   else if (kind == KIND_TRASH)
      text = g_strdup_printf (ngettext ("A script asks to move %u file to the trash.",
                                        "A script asks to move %u files to the trash.",
                                        n_ok + n_problems), n_ok + n_problems);
   else
      text = g_strdup_printf (ngettext ("A script asks to rename %u file.",
                                        "A script asks to rename %u files.", n_ok + n_problems),
                              n_ok + n_problems);
   if (n_problems) {
      gchar *t = g_strdup_printf (ngettext ("%s  %u of them cannot be done (shown why); the "
                                            "others can.",
                                            "%s  %u of them cannot be done (shown why); the "
                                            "others can.", n_problems), text, n_problems);
      g_free (text);
      text = t;
   }
   label = gtk_label_new (text);
   g_free (text);
   gtk_label_set_wrap (GTK_LABEL (label), TRUE);
   gtk_label_set_xalign (GTK_LABEL (label), 0.0);
   gtk_box_append (GTK_BOX (vbox), label);
   label = gtk_label_new (kind == KIND_TRASH
                          ? _("The files can be taken back from the trash; their tags, notes "
                              "and bookmarks are kept for them.")
                          : _("The tags given by hand, the notes, the bookmarks and the "
                              "thumbnails go with the files.  No file is overwritten."));
   gtk_label_set_wrap (GTK_LABEL (label), TRUE);
   gtk_label_set_xalign (GTK_LABEL (label), 0.0);
   gtk_widget_add_css_class (label, "dim-label");
   gtk_box_append (GTK_BOX (vbox), label);

   view = gimv_column_view_new (G_LIST_MODEL (g_object_ref (store)), GTK_SELECTION_NONE);
   gtk_column_view_column_set_resizable (gimv_column_view_append_text (GTK_COLUMN_VIEW (view), _("State"), COL_STATE), TRUE);
   gtk_column_view_column_set_resizable (gimv_column_view_append_text (GTK_COLUMN_VIEW (view), _("Name Now"), COL_NAME), TRUE);
   if (kind != KIND_TRASH)
      gtk_column_view_column_set_resizable (gimv_column_view_append_text (GTK_COLUMN_VIEW (view),
                                               kind == KIND_MOVE ? _("Move To") : _("New Name"),
                                               COL_NEW), TRUE);
   gtk_column_view_column_set_resizable (gimv_column_view_append_text (GTK_COLUMN_VIEW (view), _("Folder"), COL_DIR), TRUE);
   scroll = gtk_scrolled_window_new ();
   gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scroll), view);
   gtk_widget_set_vexpand (scroll, TRUE);
   gtk_box_append (GTK_BOX (vbox), scroll);

   bbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
   gtk_widget_set_halign (bbox, GTK_ALIGN_END);
   cancel = gtk_button_new_with_mnemonic (_("_Cancel"));
   g_signal_connect (cancel, "clicked", G_CALLBACK (cb_confirm_cancel), c);
   if (kind == KIND_MOVE)
      text = g_strdup_printf (ngettext ("_Move %u File", "_Move %u Files", n_ok), n_ok);
   else if (kind == KIND_TRASH)
      text = g_strdup_printf (ngettext ("_Move %u File to the Trash",
                                        "_Move %u Files to the Trash", n_ok), n_ok);
   else
      text = g_strdup_printf (ngettext ("_Rename %u File", "_Rename %u Files", n_ok), n_ok);
   rename = gtk_button_new_with_mnemonic (text);
   g_free (text);
   gtk_widget_add_css_class (rename, kind == KIND_TRASH ? "destructive-action" : "suggested-action");
   gtk_widget_set_sensitive (rename, n_ok > 0);
   g_signal_connect (rename, "clicked", G_CALLBACK (cb_confirm_rename), c);
   gtk_box_append (GTK_BOX (bbox), cancel);
   gtk_box_append (GTK_BOX (bbox), rename);
   gtk_box_append (GTK_BOX (vbox), bbox);

   keys = gtk_shortcut_controller_new ();
   gtk_shortcut_controller_add_shortcut (GTK_SHORTCUT_CONTROLLER (keys),
      gtk_shortcut_new (gtk_shortcut_trigger_parse_string ("Escape"),
                        gtk_named_action_new ("window.close")));
   gtk_widget_add_controller (window, keys);

   g_object_unref (store);
   gtk_window_present (GTK_WINDOW (window));
   gtk_widget_grab_focus (n_ok ? rename : cancel);
}


/******************************************************************************
 *   the commands
 ******************************************************************************/

static void
cmd_rename (Req *r, gchar **argv)
{
   static const gchar *flags[] = { "--dry-run", NULL };
   Args *a = args_parse (argv, NULL, flags, r->err);
   GPtrArray *rows;

   if (!a) {
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   if (a->rest->len != 2) {
      g_string_append (r->err, _("Usage: gimv-ctl rename [--dry-run] PATH NEW-NAME\n"));
      args_free (a);
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   rows = g_ptr_array_new_with_free_func (gimv_ctl_row_free);
   g_ptr_array_add (rows, gimv_ctl_row_new (g_ptr_array_index (a->rest, 0),
                                            g_ptr_array_index (a->rest, 1), r->cwd, 0));
   check_rows (rows);
   if (g_hash_table_contains (a->flags, "--dry-run")) {
      gint problems = write_rows (r->out, rows, TRUE);
      req_finish (r, problems ? GIMV_CTL_FAILED : GIMV_CTL_OK);
   } else {
      req_finish (r, run_rows (r, rows, KIND_RENAME));
   }
   g_ptr_array_unref (rows);
   args_free (a);
}


static void
cmd_rename_list (Req *r, gchar **argv)
{
   static const gchar *flags[] = { "--yes", "--dry-run", NULL };
   Args *a = args_parse (argv, NULL, flags, r->err);
   const gchar *file;
   gchar *text = NULL;
   GPtrArray *rows;
   guint i, n_ok = 0;

   if (!a) {
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   if (a->rest->len != 1) {
      g_string_append (r->err, _("Usage: gimv-ctl rename-list [--yes] [--dry-run] LIST|-\n"));
      args_free (a);
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   file = g_ptr_array_index (a->rest, 0);
   if (!strcmp (file, "-")) {
      text = g_strdup (r->input ? r->input : "");
   } else {
      gchar *path = g_canonicalize_filename (file, r->cwd);
      GError *error = NULL;
      if (!g_file_get_contents (path, &text, NULL, &error)) {
         g_string_append_printf (r->err, "%s\n", error->message);
         g_error_free (error);
         g_free (path);
         args_free (a);
         req_finish (r, GIMV_CTL_USAGE);
         return;
      }
      g_free (path);
   }

   rows = gimv_ctl_list_parse (text, r->cwd);
   g_free (text);
   check_rows (rows);
   for (i = 0; i < rows->len; i++)
      if (((GimvCtlRow *) g_ptr_array_index (rows, i))->state == GIMV_CTL_ROW_OK) n_ok++;

   if (g_hash_table_contains (a->flags, "--dry-run")) {
      gint problems = write_rows (r->out, rows, TRUE);
      req_finish (r, problems ? GIMV_CTL_FAILED : GIMV_CTL_OK);
   } else if (!n_ok) {
      gint problems = write_rows (r->out, rows, FALSE);
      g_string_append (r->err, _("Nothing to rename.\n"));
      req_finish (r, problems ? GIMV_CTL_FAILED : GIMV_CTL_OK);
   } else if (g_hash_table_contains (a->flags, "--yes")) {
      req_finish (r, run_rows (r, rows, KIND_RENAME));
   } else {
      confirm_show (r, rows, KIND_RENAME);   /* answered there */
   }
   g_ptr_array_unref (rows);
   args_free (a);
}


static void
cmd_undo (Req *r, gchar **argv)
{
   GPtrArray *from, *to;
   guint count, n;

   if (argv[1]) {
      g_string_append (r->err, _("Usage: gimv-ctl undo\n"));
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   if (!last_to || !last_to->len) {
      g_string_append (r->err, _("Nothing to undo.\n"));
      req_finish (r, GIMV_CTL_FAILED);
      return;
   }
   /* taken: the undo is not undone by itself, but run_paths keeps what it
      does (an undo of the undo) */
   from = last_to;
   to = last_from;
   last_to = last_from = NULL;
   n = from->len;
   count = run_paths ((const gchar **) from->pdata, (const gchar **) to->pdata, n,
                      last_moved, r->out);
   g_string_append_printf (r->err, ngettext ("%u file given back.\n",
                                             "%u files given back.\n", count),
                           count);
   g_ptr_array_unref (from);
   g_ptr_array_unref (to);
   req_finish (r, count == n ? GIMV_CTL_OK : GIMV_CTL_FAILED);
}



/* the files (the last argument of move: the folder) */
static GPtrArray *
file_rows (Req *r, GPtrArray *rest, guint n, const gchar *dir)
{
   GPtrArray *rows = g_ptr_array_new_with_free_func (gimv_ctl_row_free);
   GHashTable *seen = g_hash_table_new (g_str_hash, g_str_equal);
   guint i;

   for (i = 0; i < n; i++) {
      GimvCtlRow *row = g_new0 (GimvCtlRow, 1);
      struct stat st;

      row->path = g_canonicalize_filename (g_ptr_array_index (rest, i), r->cwd);
      if (dir) {
         gchar *base = g_path_get_basename (row->path);
         row->new_path = g_build_filename (dir, base, NULL);
         g_free (base);
      }
      if (lstat (row->path, &st) < 0)
         row->state = GIMV_CTL_ROW_MISSING;
      else if (dir && !strcmp (row->path, row->new_path))
         row->state = GIMV_CTL_ROW_SAME;
      else if (dir && lstat (row->new_path, &st) == 0)
         row->state = GIMV_CTL_ROW_EXISTS;
      else if (dir && g_hash_table_contains (seen, row->new_path))
         row->state = GIMV_CTL_ROW_TWICE;
      if (row->new_path) g_hash_table_add (seen, row->new_path);
      g_ptr_array_add (rows, row);
   }
   g_hash_table_destroy (seen);
   return rows;
}


static guint
count_ok (GPtrArray *rows)
{
   guint i, n = 0;

   for (i = 0; i < rows->len; i++)
      if (((GimvCtlRow *) g_ptr_array_index (rows, i))->state == GIMV_CTL_ROW_OK) n++;
   return n;
}


/* move and trash: checked, shown in gimv unless --yes (move: one file is
   moved without asking) */
static void
cmd_files (Req *r, gchar **argv, Kind kind)
{
   static const gchar *flags[] = { "--yes", "--dry-run", NULL };
   Args *a = args_parse (argv, NULL, flags, r->err);
   GPtrArray *rows;
   gchar *dir = NULL;
   guint n_ok;

   if (!a) {
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   if (a->rest->len < (kind == KIND_MOVE ? 2u : 1u)) {
      g_string_append (r->err, kind == KIND_MOVE
                       ? _("Usage: gimv-ctl move [--yes] [--dry-run] PATH... FOLDER\n")
                       : _("Usage: gimv-ctl trash [--yes] [--dry-run] PATH...\n"));
      args_free (a);
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   if (kind == KIND_MOVE) {
      dir = g_canonicalize_filename (g_ptr_array_index (a->rest, a->rest->len - 1), r->cwd);
      if (!g_file_test (dir, G_FILE_TEST_IS_DIR)) {
         g_string_append_printf (r->err, _("Not a folder: %s\n"), dir);
         g_free (dir);
         args_free (a);
         req_finish (r, GIMV_CTL_USAGE);
         return;
      }
   }
   rows = file_rows (r, a->rest, kind == KIND_MOVE ? a->rest->len - 1 : a->rest->len, dir);
   n_ok = count_ok (rows);

   if (g_hash_table_contains (a->flags, "--dry-run")) {
      gint problems = write_rows (r->out, rows, TRUE);
      req_finish (r, problems ? GIMV_CTL_FAILED : GIMV_CTL_OK);
   } else if (!n_ok) {
      gint problems = write_rows (r->out, rows, FALSE);
      g_string_append (r->err, _("Nothing to do.\n"));
      req_finish (r, problems ? GIMV_CTL_FAILED : GIMV_CTL_OK);
   } else if (g_hash_table_contains (a->flags, "--yes")
              || (kind == KIND_MOVE && rows->len == 1)) {
      req_finish (r, run_rows (r, rows, kind));
   } else {
      confirm_show (r, rows, kind);   /* answered there */
   }
   g_ptr_array_unref (rows);
   g_free (dir);
   args_free (a);
}


/* the paths of the rest, absolute; a missing one said (FALSE) */
static gboolean
path_ok (Req *r, const gchar *arg, gchar **path)
{
   *path = g_canonicalize_filename (arg, r->cwd);
   if (!g_file_test (*path, G_FILE_TEST_IS_REGULAR)) {
      g_string_append_printf (r->out, "missing\t%s\n", *path);
      g_free (*path);
      *path = NULL;
      return FALSE;
   }
   return TRUE;
}


static void
cmd_tags (Req *r, gchar **argv, gint how)   /* 0: show, 1: add, -1: remove */
{
#ifdef ENABLE_INDEX
   static const gchar *with_value[] = { "--tag", NULL };
   Args *a = args_parse (argv, how ? with_value : NULL, NULL, r->err);
   GPtrArray *want;
   guint i, j, bad = 0;

   if (!a) {
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   want = g_ptr_array_new ();
   for (i = 1; i < a->values->len; i += 2)
      g_ptr_array_add (want, g_ptr_array_index (a->values, i));
   if (!a->rest->len || (how && !want->len)) {
      g_string_append (r->err, how > 0 ? _("Usage: gimv-ctl tag-add --tag TAG... PATH...\n")
                             : how < 0 ? _("Usage: gimv-ctl tag-remove --tag TAG... PATH...\n")
                             : _("Usage: gimv-ctl tags PATH...\n"));
      g_ptr_array_free (want, TRUE);
      args_free (a);
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   /* the names of people come from the faces named */
   for (j = 0; j < want->len; j++) {
      const gchar *t = g_ptr_array_index (want, j);
      if (!*t || strchr (t, ',') || g_str_has_prefix (t, "person/")) {
         g_string_append_printf (r->err, _("Not a tag to put by hand: %s (the names of people "
                                           "are given to the faces; no commas)\n"), t);
         g_ptr_array_free (want, TRUE);
         args_free (a);
         req_finish (r, GIMV_CTL_USAGE);
         return;
      }
   }

   for (i = 0; i < a->rest->len; i++) {
      gchar *path;
      GPtrArray *tags;
      gboolean changed = FALSE;

      if (!path_ok (r, g_ptr_array_index (a->rest, i), &path)) {
         bad++;
         continue;
      }
      tags = gimv_index_tags_read (path);
      if (!how) {
         g_string_append (r->out, path);
         for (j = 0; j < tags->len; j++)
            g_string_append_printf (r->out, "\t%s", (gchar *) g_ptr_array_index (tags, j));
         g_string_append_c (r->out, '\n');
      } else {
         for (j = 0; j < want->len; j++) {
            const gchar *t = g_ptr_array_index (want, j);
            guint at;
            gboolean has = g_ptr_array_find_with_equal_func (tags, t, g_str_equal, &at);
            if (how > 0 && !has) {
               g_ptr_array_add (tags, g_strdup (t));
               changed = TRUE;
            } else if (how < 0 && has) {
               g_ptr_array_remove_index (tags, at);
               changed = TRUE;
            }
         }
         if (!changed) {
            g_string_append_printf (r->out, "same\t%s\n", path);
         } else if (gimv_index_tags_write (path, tags)) {
            g_string_append_printf (r->out, "tagged\t%s\n", path);
         } else {
            g_string_append_printf (r->out, "error\t%s\t\t%s\n", path,
                                    _("too many tags (a line holds 4096 bytes)"));
            bad++;
         }
      }
      g_ptr_array_unref (tags);
      g_free (path);
   }
   g_ptr_array_free (want, TRUE);
   args_free (a);
   req_finish (r, bad ? GIMV_CTL_FAILED : GIMV_CTL_OK);
#else
   g_string_append (r->err, _("This gimv is built without the index.\n"));
   req_finish (r, GIMV_CTL_FAILED);
#endif
}


static void
cmd_comment (Req *r, gchar **argv, gboolean set)
{
   gchar *path;
   GimvImageInfo *info;
   GimvComment *comment;

   if (!argv[1] || (set ? !argv[2] || argv[3] : argv[2] != NULL)) {
      g_string_append (r->err, set ? _("Usage: gimv-ctl comment-set PATH TEXT|-\n")
                                   : _("Usage: gimv-ctl comment PATH\n"));
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   if (!path_ok (r, argv[1], &path)) {
      req_finish (r, GIMV_CTL_FAILED);
      return;
   }
   info = gimv_image_info_get (path);
   if (!info) {
      g_free (path);
      req_finish (r, GIMV_CTL_FAILED);
      return;
   }

   if (!set) {
      gchar *cfile = gimv_comment_find_file (path);
      if (cfile) {
         comment = gimv_comment_get_from_image_info (info);
         if (comment && comment->note) g_string_append (r->out, comment->note);
         if (comment) gimv_comment_unref (comment);
         g_free (cfile);
      }
      if (r->out->len && r->out->str[r->out->len - 1] != '\n')
         g_string_append_c (r->out, '\n');
   } else {
      const gchar *text = !strcmp (argv[2], "-") ? (r->input ? r->input : "") : argv[2];
      gchar *cfile = gimv_comment_find_file (path);

      /* nothing to clear: no comment file made for it */
      if (*text || cfile) {
         gchar *note = g_strdup (text);
         gsize len = strlen (note);

         /* the newline at the end of the standard input */
         while (len && note[len - 1] == '\n') note[--len] = '\0';
         comment = gimv_comment_get_from_image_info (info);
         if (comment) {
            if (*note) {
               gimv_comment_update_note (comment, note);
            } else {
               g_free (comment->note);
               comment->note = NULL;
            }
            gimv_comment_save_file (comment);
            gimv_comment_unref (comment);
#ifdef ENABLE_INDEX
            gimv_index_tags_changed (path);
#endif
         }
         g_free (note);
      }
      g_free (cfile);
      g_string_append_printf (r->out, "commented\t%s\n", path);
   }
   gimv_image_info_unref (info);
   g_free (path);
   req_finish (r, GIMV_CTL_OK);
}


static void
cmd_bookmarks (Req *r, gchar **argv, gint how)   /* 0: list, 1: add, -1: remove */
{
   guint i, bad = 0;

   if (!how) {
      GPtrArray *list;

      if (argv[1]) {
         g_string_append (r->err, _("Usage: gimv-ctl bookmarks\n"));
         req_finish (r, GIMV_CTL_USAGE);
         return;
      }
      list = gimv_bookmark_list ();
      for (i = 0; list && i < list->len; i++) {
         GimvBookmark *bm = g_ptr_array_index (list, i);
         g_string_append_printf (r->out, "%s\t%s\n", bm->path, bm->note ? bm->note : "");
      }
      if (list) g_ptr_array_unref (list);
      req_finish (r, GIMV_CTL_OK);
      return;
   }
   if (!argv[1]) {
      g_string_append (r->err, how > 0 ? _("Usage: gimv-ctl bookmark-add PATH...\n")
                                       : _("Usage: gimv-ctl bookmark-remove PATH...\n"));
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   for (i = 1; argv[i]; i++) {
      gchar *path = g_canonicalize_filename (argv[i], r->cwd);

      if (how > 0) {
         if (!g_file_test (path, G_FILE_TEST_EXISTS)) {
            g_string_append_printf (r->out, "missing\t%s\n", path);
            bad++;
         } else if (gimv_bookmark_has (path)) {
            g_string_append_printf (r->out, "same\t%s\n", path);
         } else if (gimv_bookmark_add (path)) {
            g_string_append_printf (r->out, "bookmarked\t%s\n", path);
         } else {
            g_string_append_printf (r->out, "error\t%s\n", path);
            bad++;
         }
      } else {
         if (!gimv_bookmark_has (path)) {
            g_string_append_printf (r->out, "same\t%s\n", path);
         } else {
            gimv_bookmark_remove (path);
            g_string_append_printf (r->out, "unbookmarked\t%s\n", path);
         }
      }
      g_free (path);
   }
   req_finish (r, bad ? GIMV_CTL_FAILED : GIMV_CTL_OK);
}


#ifdef ENABLE_INDEX

typedef struct {
   GString   *sql;
   GPtrArray *args;
} Find;

static void
find_free (Find *f)
{
   g_string_free (f->sql, TRUE);
   g_ptr_array_unref (f->args);
   g_free (f);
}


static void
find_thread (GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
   Find *f = data;
   gchar *dbfile = gimv_index_db_default_path ();
   sqlite3 *db = NULL;
   sqlite3_stmt *st;
   GString *out = g_string_new (NULL);
   guint i;

   if (gimv_index_db_open (dbfile, FALSE, &db, NULL) != GIMV_INDEX_DB_OK || !db) {
      g_free (dbfile);
      if (db) sqlite3_close (db);
      g_string_free (out, TRUE);
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_FOUND,
                               _("The index is not made."));
      return;
   }
   g_free (dbfile);
   gimv_index_db_wait_busy (db, 10);
   if (sqlite3_prepare_v2 (db, f->sql->str, -1, &st, NULL) == SQLITE_OK) {
      for (i = 0; i < f->args->len; i++)
         sqlite3_bind_text (st, i + 1, g_ptr_array_index (f->args, i), -1, SQLITE_TRANSIENT);
      while (sqlite3_step (st) == SQLITE_ROW) {
         gchar *path = g_build_filename ((const gchar *) sqlite3_column_text (st, 0),
                                         (const gchar *) sqlite3_column_text (st, 1), NULL);
         g_string_append_printf (out, "%s\n", path);
         g_free (path);
      }
      sqlite3_finalize (st);
   } else {
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s", sqlite3_errmsg (db));
      sqlite3_close (db);
      g_string_free (out, TRUE);
      return;
   }
   sqlite3_close (db);
   g_task_return_pointer (task, out, NULL);
}


static void
find_done (GObject *source, GAsyncResult *res, gpointer data)
{
   Req *r = data;
   GError *error = NULL;
   GString *out = g_task_propagate_pointer (G_TASK (res), &error);

   if (!out) {
      g_string_append_printf (r->err, "%s\n", error->message);
      g_error_free (error);
      req_finish (r, GIMV_CTL_FAILED);
      return;
   }
   g_string_append (r->out, out->str);
   g_string_free (out, TRUE);
   req_finish (r, GIMV_CTL_OK);
}

#endif /* ENABLE_INDEX */


static void
cmd_find (Req *r, gchar **argv)
{
#ifdef ENABLE_INDEX
   static const gchar *with_value[] = {
      "--name", "--tag", "--not-tag", "--person", "--auto-tag", "--dir", "--from", "--to", NULL,
   };
   Args *a = args_parse (argv, with_value, NULL, r->err);
   Find *f;
   GTask *task;
   guint i;

   if (!a) {
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   if (!conf.index_enable) {
      g_string_append (r->err, _("The index is turned off ([Preferences | Index]).\n"));
      args_free (a);
      req_finish (r, GIMV_CTL_FAILED);
      return;
   }
   if (a->rest->len || !a->values->len) {
      g_string_append (r->err, _("Usage: gimv-ctl find [--name GLOB] [--tag TAG] [--not-tag TAG] "
                                 "[--person NAME] [--auto-tag TAG] [--dir DIR] [--from DATE] "
                                 "[--to DATE]\n"));
      args_free (a);
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }

   f = g_new0 (Find, 1);
   f->sql = g_string_new ("SELECT d.path, f.name FROM files f JOIN dirs d ON d.id = f.dir_id "
                          "WHERE 1");
   f->args = g_ptr_array_new_with_free_func (g_free);
   for (i = 0; i + 1 < a->values->len; i += 2) {
      const gchar *opt = g_ptr_array_index (a->values, i);
      const gchar *val = g_ptr_array_index (a->values, i + 1);

      if (!strcmp (opt, "--name")) {
         g_string_append (f->sql, " AND f.name GLOB ?");
         g_ptr_array_add (f->args, g_strdup (val));
      } else if (!strcmp (opt, "--dir")) {
         /* the folder and the folders in it */
         gchar *dir = g_canonicalize_filename (val, r->cwd);
         g_string_append (f->sql, " AND (d.path = ? OR (d.path >= ? AND d.path < ?))");
         g_ptr_array_add (f->args, g_strdup (dir));
         g_ptr_array_add (f->args, g_strconcat (dir, "/", NULL));
         g_ptr_array_add (f->args, g_strconcat (dir, "0", NULL));   /* '/' + 1 */
         g_free (dir);
      } else if (!strcmp (opt, "--from")) {
         /* the dates of the index are "YYYY-MM-DD HH:MM:SS": a prefix is a span */
         g_string_append (f->sql, " AND f.date >= ?");
         g_ptr_array_add (f->args, g_strdup (val));
      } else if (!strcmp (opt, "--to")) {
         g_string_append (f->sql, " AND f.date < ? || '~'");
         g_ptr_array_add (f->args, g_strdup (val));
      } else {
         gchar *key = !strcmp (opt, "--person") ? g_strconcat ("person/", val, NULL)
                    : !strcmp (opt, "--auto-tag") ? g_strconcat (",", val, NULL)
                    : g_strdup (val);
         gchar *c = gimv_index_search_key_sql (key, !strcmp (opt, "--not-tag"), f->args);
         g_string_append_printf (f->sql, " AND %s", c);
         g_free (c);
         g_free (key);
      }
   }
   g_string_append (f->sql, " ORDER BY d.path, f.name");
   args_free (a);

   task = g_task_new (NULL, NULL, find_done, r);
   g_task_set_task_data (task, f, (GDestroyNotify) find_free);
   g_task_run_in_thread (task, find_thread);
   g_object_unref (task);
#else
   g_string_append (r->err, _("This gimv is built without the index.\n"));
   req_finish (r, GIMV_CTL_FAILED);
#endif
}


/******************************************************************************
 *   opening (a second gimv gives its files to this one)
 ******************************************************************************/

/* the files a second gimv gave, kept open: it ends when they are closed
   (a temporary file of a mailer is removed when gimv ends) */
typedef struct {
   guint       id;
   GHashTable *objs;          /* the image windows and the tabs showing them */
   GSList     *reqs;          /* waiting for them */
   gboolean    opened;        /* the opening done (otherwise: still to come) */
   guint       drop_id;       /* done, nobody waiting yet: dropped after a while */
} Hold;

static GHashTable *holds = NULL;     /* id -> Hold */
static guint hold_last_id = 0;


static gboolean
hold_drop (gpointer data)
{
   Hold *h = data;

   h->drop_id = 0;
   g_hash_table_remove (holds, GUINT_TO_POINTER (h->id));
   return G_SOURCE_REMOVE;
}


static void
hold_free (gpointer data)
{
   Hold *h = data;

   if (h->drop_id) g_source_remove (h->drop_id);
   g_hash_table_unref (h->objs);
   g_free (h);
}


/* nothing (more) shown: those waiting are answered */
static void
hold_check (Hold *h)
{
   GSList *node;

   if (!h->opened || g_hash_table_size (h->objs) > 0) return;
   if (!h->reqs) {
      if (!h->drop_id) h->drop_id = g_timeout_add_seconds (60, hold_drop, h);
      return;
   }
   for (node = h->reqs; node; node = g_slist_next (node)) {
      Req *r = node->data;
      req_finish (r, r->status);
   }
   g_slist_free (h->reqs);
   h->reqs = NULL;
   g_hash_table_remove (holds, GUINT_TO_POINTER (h->id));
}


static void
cb_hold_obj_destroy (GObject *obj, Hold *h)
{
   g_signal_handlers_disconnect_by_data (obj, h);
   if (g_hash_table_remove (h->objs, obj))
      hold_check (h);
}


static void
hold_add (Hold *h, gpointer obj)
{
   if (!h || !obj || g_hash_table_contains (h->objs, obj)) return;
   g_hash_table_add (h->objs, obj);
   g_signal_connect (obj, "destroy", G_CALLBACK (cb_hold_obj_destroy), h);
}


static Hold *
hold_new (void)
{
   Hold *h = g_new0 (Hold, 1);

   if (!holds)
      holds = g_hash_table_new_full (g_direct_hash, g_direct_equal, NULL, hold_free);
   h->id = ++hold_last_id;
   h->objs = g_hash_table_new (g_direct_hash, g_direct_equal);
   g_hash_table_insert (holds, GUINT_TO_POINTER (h->id), h);
   return h;
}


/* what shows the files now: the image windows showing one of them, the
   tab they were put in, the tab of an archive */
static void
hold_find (Hold *h, GList *files, GimvThumbWin *tw)
{
   GHashTable *set = g_hash_table_new (g_str_hash, g_str_equal);
   GList *node;

   for (node = files; node; node = g_list_next (node)) {
      g_hash_table_add (set, node->data);
      if (fr_archive_utils_get_file_name_ext (node->data))
         hold_add (h, gimv_thumb_view_find_opened_archive (node->data));
   }
   for (node = gimv_image_win_get_list (); node; node = g_list_next (node)) {
      GimvImageWin *iw = node->data;
      const gchar *path = iw->iv && iw->iv->info
                          ? gimv_image_info_get_path (iw->iv->info) : NULL;
      if (path && g_hash_table_contains (set, path))
         hold_add (h, iw);
   }
   if (tw && g_list_find (gimv_thumb_win_get_list (), tw))
      hold_add (h, gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE));
   g_hash_table_destroy (set);
}


typedef struct {
   Hold     *hold;               /* NULL: not kept */
   GList    *files, *dirs;       /* absolute paths */
   gboolean  read_dir, recursive, dot, ignore_ext;
   gint      open_in;            /* 0: as set, 1: the image window, 2: thumbnails */
   gboolean  imagewin, thumbwin;
} Open;


static void
open_free (Open *o)
{
   g_list_free_full (o->files, g_free);
   g_list_free_full (o->dirs, g_free);
   g_free (o);
}


static GimvThumbWin *
open_thumb_win (void)
{
   GList *node = g_list_last (gimv_thumb_win_get_list ());
   return node ? node->data : gimv_thumb_win_open_window ();
}


/* after the answer: the windows opened as "gimv PATH..." opens them.  The
   settings that the options of gimv change at its start are changed for
   this opening only. */
static gboolean
idle_open (gpointer data)
{
   Open *o = data;
   gint file_win = conf.default_file_open_window;
   gboolean dot = conf.read_dotfile, by_ext = conf.detect_filetype_by_ext;
   gboolean had_files = o->files != NULL;
   GtkWindow *shown = NULL;       /* a weak pointer: brought to the front */
   GList *node;

   if (o->open_in == 1) conf.default_file_open_window = IMAGE_VIEW_WINDOW;
   if (o->open_in == 2) conf.default_file_open_window = THUMBNAIL_WINDOW;
   if (o->dot)        conf.read_dotfile = TRUE;
   if (o->ignore_ext) conf.detect_filetype_by_ext = FALSE;

   if (o->thumbwin)
      g_set_weak_pointer (&shown, GTK_WINDOW (open_thumb_win ()));
   if (o->imagewin) {
      node = g_list_last (gimv_image_win_get_list ());
      g_set_weak_pointer (&shown, GTK_WINDOW (node ? node->data
                                              : gimv_image_win_open_window (NULL)));
   }

   if (o->files) {
      FilesLoader *files = files_loader_new ();
      GimvThumbWin *tw = NULL;
      files->filelist = o->files;
      o->files = NULL;
      if (conf.default_file_open_window == THUMBNAIL_WINDOW) {
         tw = open_thumb_win ();
         g_set_weak_pointer (&shown, GTK_WINDOW (tw));
      }
      open_image_files (files);
      if (conf.default_file_open_window != THUMBNAIL_WINDOW) {
         node = g_list_last (gimv_image_win_get_list ());
         if (node) g_set_weak_pointer (&shown, GTK_WINDOW (node->data));
      }
      /* kept: the windows and the tab showing them */
      if (o->hold) hold_find (o->hold, files->filelist, tw);
      files_loader_delete (files);    /* the list too */
   }

   if (o->read_dir) {
      for (node = o->dirs; node; node = g_list_next (node)) {
         if (o->recursive || conf.default_dir_open_window != THUMBNAIL_WINDOW) {
            open_dir_images (node->data, NULL, NULL, LOAD_CACHE,
                             o->recursive ? SCAN_SUB_DIR : SCAN_SUB_DIR_NONE);
         } else {
            /* the window shown at once, the folder read by a thread */
            GimvThumbWin *tw = open_thumb_win ();
            g_set_weak_pointer (&shown, GTK_WINDOW (tw));
            open_dir_images_async (node->data, tw, SCAN_SUB_DIR_NONE);
         }
      }
   } else if (o->dirs) {
      /* as at the start: the folder shown in the directory view */
      GimvThumbWin *tw = open_thumb_win ();
      dirview_change_root (tw->dv, g_list_last (o->dirs)->data);
      g_set_weak_pointer (&shown, GTK_WINDOW (tw));
   }

   /* nothing to open ("gimv" alone): the thumbnail window */
   if (!shown && !had_files && !o->dirs)
      g_set_weak_pointer (&shown, GTK_WINDOW (open_thumb_win ()));
   if (shown)
      gtk_window_present (shown);
   g_clear_weak_pointer (&shown);

   conf.default_file_open_window = file_win;
   conf.read_dotfile = dot;
   conf.detect_filetype_by_ext = by_ext;
   if (o->hold) {
      o->hold->opened = TRUE;
      hold_check (o->hold);
   }
   open_free (o);
   return G_SOURCE_REMOVE;
}


static void
cmd_open (Req *r, gchar **argv)
{
   static const gchar *flags[] = { "--dir", "--recursive", "--dot", "--ignore-ext",
                                   "--image", "--thumbnail", "--imagewin", "--thumbwin",
                                   "--wait", "--hold", NULL };
   static const gchar *with_value[] = { "--display", "--config", NULL };
   Args *a = args_parse (argv, with_value, flags, r->err);
   Open *o;
   guint i, bad = 0;
   gboolean wait;

   if (!a) {
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }

   /* a gimv on another display, or with other settings, starts on its own */
   for (i = 0; i + 1 < a->values->len; i += 2) {
      const gchar *opt = g_ptr_array_index (a->values, i);
      const gchar *val = g_ptr_array_index (a->values, i + 1);
      gchar *mine = !strcmp (opt, "--display") ? gimv_ctl_display_name ()
                                                : gimv_ctl_config_dir ();
      gboolean same = !strcmp (mine, val);
      g_free (mine);
      if (!same) {
         g_string_append_printf (r->err, _("This gimv is not for it (%s %s).\n"), opt, val);
         args_free (a);
         req_finish (r, GIMV_CTL_NOT_HERE);
         return;
      }
   }

   o = g_new0 (Open, 1);
   o->read_dir   = g_hash_table_contains (a->flags, "--dir")
                   || g_hash_table_contains (a->flags, "--recursive");
   o->recursive  = g_hash_table_contains (a->flags, "--recursive");
   o->dot        = g_hash_table_contains (a->flags, "--dot");
   o->ignore_ext = g_hash_table_contains (a->flags, "--ignore-ext");
   o->imagewin   = g_hash_table_contains (a->flags, "--imagewin");
   o->thumbwin   = g_hash_table_contains (a->flags, "--thumbwin");
   if (g_hash_table_contains (a->flags, "--image"))     o->open_in = 1;
   if (g_hash_table_contains (a->flags, "--thumbnail")) o->open_in = 2;

   /* as gimv takes its arguments: folders, and images by their names */
   for (i = 0; i < a->rest->len; i++) {
      gchar *path = g_canonicalize_filename (g_ptr_array_index (a->rest, i), r->cwd);

      if (isdir (path)) {
         o->dirs = g_list_append (o->dirs, path);
         g_string_append_printf (r->out, "opened\t%s\n", path);
      } else if (!file_exists (path)) {
         g_string_append_printf (r->out, "missing\t%s\n", path);
         g_string_append_printf (r->err, _("No such file: %s\n"), path);
         g_free (path);
         bad++;
      } else if (o->ignore_ext
                 || gimv_image_detect_type_by_ext (path)
                 || fr_archive_utils_get_file_name_ext (path)) {
         o->files = g_list_append (o->files, path);
         g_string_append_printf (r->out, "opened\t%s\n", path);
      } else {
         g_string_append_printf (r->out, "not-image\t%s\n", path);
         g_string_append_printf (r->err, _("Not an image (by its name): %s\n"), path);
         g_free (path);
         bad++;
      }
   }
   wait = g_hash_table_contains (a->flags, "--wait");
   if (wait || g_hash_table_contains (a->flags, "--hold")) {
      o->hold = hold_new ();
      if (!wait)
         g_string_append_printf (r->out, "held\t%u\n", o->hold->id);
   }
   args_free (a);

   g_idle_add (idle_open, o);
   r->status = bad ? GIMV_CTL_FAILED : GIMV_CTL_OK;
   if (wait) {
      /* answered when the files are closed */
      o->hold->reqs = g_slist_append (o->hold->reqs, r);
   } else {
      /* answered first: the other gimv waits with "wait ID" */
      req_finish (r, r->status);
   }
}


/* wait ID: answered when the files of "open --hold" are closed */
static void
cmd_wait (Req *r, gchar **argv)
{
   Hold *h = NULL;

   if (!argv[1] || argv[2]) {
      g_string_append (r->err, _("Usage: gimv-ctl wait ID\n"));
      req_finish (r, GIMV_CTL_USAGE);
      return;
   }
   if (holds)
      h = g_hash_table_lookup (holds, GUINT_TO_POINTER ((guint) strtoul (argv[1], NULL, 10)));
   r->status = GIMV_CTL_OK;
   if (!h) {
      req_finish (r, r->status);      /* closed already */
      return;
   }
   if (h->drop_id) {
      g_source_remove (h->drop_id);
      h->drop_id = 0;
   }
   h->reqs = g_slist_append (h->reqs, r);
   hold_check (h);
}


/* the display of this gimv, its settings folder: a second gimv gives its
   files only to a gimv on its display with its settings */
gchar *
gimv_ctl_display_name (void)
{
   GdkDisplay *display = gdk_display_get_default ();
   return g_strdup (display ? gdk_display_get_name (display) : "");
}


gchar *
gimv_ctl_config_dir (void)
{
   gchar *dir = g_build_filename (g_getenv ("HOME") ? g_getenv ("HOME") : g_get_home_dir (),
                                  GIMV_RC_DIR, NULL);
   gchar *real = realpath (dir, NULL);

   if (real) {
      gchar *ret = g_strdup (real);
      free (real);
      g_free (dir);
      return ret;
   }
   return dir;
}


static void
cb_method_call (GDBusConnection *conn, const gchar *sender, const gchar *path,
                const gchar *iface, const gchar *method, GVariant *params,
                GDBusMethodInvocation *inv, gpointer data)
{
   Req *r;
   gchar **argv = NULL;
   const gchar *cwd, *input;

   if (strcmp (method, "Run")) {
      g_dbus_method_invocation_return_error (inv, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_METHOD,
                                             "%s", method);
      return;
   }
   g_variant_get (params, "(^as&s&s)", &argv, &cwd, &input);
   r = g_new0 (Req, 1);
   r->inv = inv;
   r->out = g_string_new (NULL);
   r->err = g_string_new (NULL);
   r->cwd = g_strdup (*cwd ? cwd : g_get_home_dir ());
   r->input = g_strdup (input);

   if (!argv[0]) {
      g_string_append (r->err, _("No command.  See gimv-ctl --help.\n"));
      req_finish (r, GIMV_CTL_USAGE);
   } else if (!strcmp (argv[0], "version")) {
      g_string_append_printf (r->out, "gimv %s\n", VERSION);
      req_finish (r, GIMV_CTL_OK);
   } else if (!strcmp (argv[0], "rename")) {
      cmd_rename (r, argv);
   } else if (!strcmp (argv[0], "rename-list")) {
      cmd_rename_list (r, argv);
   } else if (!strcmp (argv[0], "move")) {
      cmd_files (r, argv, KIND_MOVE);
   } else if (!strcmp (argv[0], "trash")) {
      cmd_files (r, argv, KIND_TRASH);
   } else if (!strcmp (argv[0], "tags")) {
      cmd_tags (r, argv, 0);
   } else if (!strcmp (argv[0], "tag-add")) {
      cmd_tags (r, argv, 1);
   } else if (!strcmp (argv[0], "tag-remove")) {
      cmd_tags (r, argv, -1);
   } else if (!strcmp (argv[0], "comment")) {
      cmd_comment (r, argv, FALSE);
   } else if (!strcmp (argv[0], "comment-set")) {
      cmd_comment (r, argv, TRUE);
   } else if (!strcmp (argv[0], "bookmarks")) {
      cmd_bookmarks (r, argv, 0);
   } else if (!strcmp (argv[0], "bookmark-add")) {
      cmd_bookmarks (r, argv, 1);
   } else if (!strcmp (argv[0], "bookmark-remove")) {
      cmd_bookmarks (r, argv, -1);
   } else if (!strcmp (argv[0], "undo")) {
      cmd_undo (r, argv);
   } else if (!strcmp (argv[0], "find")) {
      cmd_find (r, argv);
   } else if (!strcmp (argv[0], "open")) {
      cmd_open (r, argv);
   } else if (!strcmp (argv[0], "wait")) {
      cmd_wait (r, argv);
   } else {
      g_string_append_printf (r->err, _("Unknown command: %s.  See gimv-ctl --help.\n"),
                              argv[0]);
      req_finish (r, GIMV_CTL_USAGE);
   }
   g_strfreev (argv);
}


static const GDBusInterfaceVTable vtable = { cb_method_call, NULL, NULL, { 0 } };


static void
cb_bus_acquired (GDBusConnection *conn, const gchar *name, gpointer data)
{
   GError *error = NULL;

   if (!g_dbus_connection_register_object (conn, GIMV_CTL_PATH,
                                           introspection->interfaces[0],
                                           &vtable, NULL, NULL, &error)) {
      g_printerr ("gimv-ctl: %s\n", error->message);
      g_error_free (error);
   }
}


static void
cb_name_lost (GDBusConnection *conn, const gchar *name, gpointer data)
{
   /* no session bus, or another gimv answers: gimv-ctl talks to it */
}


void
gimv_ctl_init (void)
{
   if (introspection) return;
   introspection = g_dbus_node_info_new_for_xml (introspection_xml, NULL);
   g_bus_own_name (G_BUS_TYPE_SESSION, GIMV_CTL_BUS_NAME, G_BUS_NAME_OWNER_FLAGS_NONE,
                   cb_bus_acquired, NULL, cb_name_lost, NULL, NULL);
}


int
gimv_ctl_forward (char **argv)
{
   GDBusConnection *conn;
   GError *error = NULL;
   GVariant *ret;
   gchar *cwd, *id = NULL;
   const gchar *out, *err;
   gint status = -1;

   conn = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, &error);
   if (!conn) {
      g_clear_error (&error);
      return -1;
   }
   cwd = g_get_current_dir ();
   /* the one running answers at once (the files open after) */
   ret = g_dbus_connection_call_sync (conn, GIMV_CTL_BUS_NAME, GIMV_CTL_PATH,
                                      GIMV_CTL_INTERFACE, "Run",
                                      g_variant_new ("(^as@s@s)", argv,
                                                     g_variant_new_string (cwd),
                                                     g_variant_new_string ("")),
                                      G_VARIANT_TYPE ("(iss)"),
                                      G_DBUS_CALL_FLAGS_NO_AUTO_START, 10000,
                                      NULL, &error);
   g_free (cwd);
   if (!ret) {
      /* none running (or not answering): this one starts */
      if (!g_error_matches (error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)
          && !g_error_matches (error, G_DBUS_ERROR, G_DBUS_ERROR_NAME_HAS_NO_OWNER)
          && !g_error_matches (error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_OBJECT))
         g_printerr (_("gimv: the gimv running did not answer (%s); starting another one.\n"),
                     error->message);
      g_error_free (error);
      g_object_unref (conn);
      return -1;
   }
   g_variant_get (ret, "(i&s&s)", &status, &out, &err);
   if (status == GIMV_CTL_USAGE || status == GIMV_CTL_NOT_HERE) {
      /* an older gimv (without "open"), or one on another display or with
         other settings */
      status = -1;
   } else {
      const gchar *held = strstr (out, "held\t");
      fputs (err, stderr);
      if (held && (held == out || held[-1] == '\n'))
         id = g_strndup (held + 5, strcspn (held + 5, "\n"));
   }
   g_variant_unref (ret);

   /* ends when its files are closed there (or that gimv ends) */
   if (id) {
      gchar *wargv[] = { "wait", id, NULL };
      ret = g_dbus_connection_call_sync (conn, GIMV_CTL_BUS_NAME, GIMV_CTL_PATH,
                                         GIMV_CTL_INTERFACE, "Run",
                                         g_variant_new ("(^as@s@s)", wargv,
                                                        g_variant_new_string ("/"),
                                                        g_variant_new_string ("")),
                                         G_VARIANT_TYPE ("(iss)"),
                                         G_DBUS_CALL_FLAGS_NO_AUTO_START, G_MAXINT,
                                         NULL, NULL);
      if (ret) g_variant_unref (ret);
      g_free (id);
   }
   g_object_unref (conn);
   return status;
}
