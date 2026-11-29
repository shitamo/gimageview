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
 *   undo                         the last renaming of gimv-ctl given back
 *   find [--name GLOB] [--tag TAG] [--not-tag TAG] [--person NAME]
 *        [--auto-tag TAG] [--dir DIR] [--from DATE] [--to DATE]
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
#include <string.h>

#include "gimageview.h"
#include "gimv_ctl_list.h"
#include "gimv_list_view.h"
#include "gimv_rename_files.h"
#include "gimv_thumb_view.h"
#include "prefs.h"

#ifdef ENABLE_INDEX
#  include "gimv_index_db.h"
#  include "gimv_index_search.h"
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

typedef struct {
   GDBusMethodInvocation *inv;
   GString               *out, *err;
   gchar                 *cwd;
   gchar                 *input;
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
run_paths (const gchar **from, const gchar **to, guint n, GString *out)
{
   gboolean *wanted = g_new (gboolean, n), *done = g_new0 (gboolean, n);
   RunData d = { from, to, out,
                 g_ptr_array_new_with_free_func (g_free),
                 g_ptr_array_new_with_free_func (g_free),
                 g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL) };
   guint i, count;

   for (i = 0; i < n; i++) wanted[i] = TRUE;
   count = gimv_rename_plan_run (from, to, n, wanted, done, cb_one_done, &d);
   refresh_dirs (d.dirs);
   g_hash_table_destroy (d.dirs);

   if (count) {
      if (last_from) g_ptr_array_unref (last_from);
      if (last_to) g_ptr_array_unref (last_to);
      last_from = d.done_from;
      last_to = d.done_to;
   } else {
      g_ptr_array_unref (d.done_from);
      g_ptr_array_unref (d.done_to);
   }
   g_free (wanted);
   g_free (done);
   return count;
}


/* the rows that are OK renamed; the status */
static gint
run_rows (Req *r, GPtrArray *rows)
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
   count = from->len ? run_paths ((const gchar **) from->pdata, (const gchar **) to->pdata,
                                  from->len, r->out)
                     : 0;
   if (count < from->len) problems += from->len - count;
   if (count)
      g_string_append_printf (r->err, ngettext ("%u file renamed.\n",
                                                "%u files renamed.\n", count), count);
   if (problems)
      g_string_append_printf (r->err, ngettext ("%u file could not be renamed.\n",
                                                "%u files could not be renamed.\n",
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
   GtkWidget *window;
   gboolean   decided;
} Confirm;


static const gchar *
state_text (GimvCtlRowState state)
{
   switch (state) {
   case GIMV_CTL_ROW_OK:        return _("To be renamed");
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
      req_finish (c->req, run_rows (c->req, c->rows));
   } else {
      write_rows (c->req->out, c->rows, FALSE);
      g_string_append (c->req->err, _("Cancelled in gimv: nothing renamed.\n"));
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
confirm_show (Req *r, GPtrArray *rows)
{
   Confirm *c = g_new0 (Confirm, 1);
   GtkWidget *window, *vbox, *label, *scroll, *view, *bbox, *cancel, *rename;
   GListStore *store = g_list_store_new (GIMV_TYPE_ROW);
   guint i, n_ok = 0, n_problems = 0;
   gchar *text;
   GtkEventController *keys;

   c->req = r;
   c->rows = g_ptr_array_ref (rows);

   for (i = 0; i < rows->len; i++) {
      GimvCtlRow *row = g_ptr_array_index (rows, i);
      gchar *name, *new_name, *dir;
      GimvRow *gr;

      if (row->state == GIMV_CTL_ROW_OK) n_ok++;
      else if (is_problem (row)) n_problems++;
      if (row->state == GIMV_CTL_ROW_SAME) continue;
      name = g_filename_display_basename (row->path);
      new_name = row->new_path ? g_filename_display_basename (row->new_path) : g_strdup ("");
      {
         gchar *d = g_path_get_dirname (row->path);
         dir = g_filename_display_name (d);
         g_free (d);
      }
      gr = gimv_row_new (N_COLS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
      gimv_row_set (gr, COL_STATE, state_text (row->state), COL_NAME, name,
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
   gtk_window_set_title (GTK_WINDOW (window), _("Rename from a List (gimv-ctl)"));
   gtk_window_set_default_size (GTK_WINDOW (window), 820, 520);

   vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 8);
   gtk_widget_set_margin_start (vbox, 12);
   gtk_widget_set_margin_end (vbox, 12);
   gtk_widget_set_margin_top (vbox, 12);
   gtk_widget_set_margin_bottom (vbox, 12);
   gtk_window_set_child (GTK_WINDOW (window), vbox);

   if (n_problems)
      text = g_strdup_printf (_("A script asks to rename %u files.  %u of them cannot be "
                                "renamed (shown why); the others can."), n_ok + n_problems,
                              n_problems);
   else
      text = g_strdup_printf (ngettext ("A script asks to rename %u file.",
                                        "A script asks to rename %u files.", n_ok), n_ok);
   label = gtk_label_new (text);
   g_free (text);
   gtk_label_set_wrap (GTK_LABEL (label), TRUE);
   gtk_label_set_xalign (GTK_LABEL (label), 0.0);
   gtk_box_append (GTK_BOX (vbox), label);
   label = gtk_label_new (_("The tags given by hand, the notes, the bookmarks and the "
                            "thumbnails go with the files.  No file is overwritten."));
   gtk_label_set_wrap (GTK_LABEL (label), TRUE);
   gtk_label_set_xalign (GTK_LABEL (label), 0.0);
   gtk_widget_add_css_class (label, "dim-label");
   gtk_box_append (GTK_BOX (vbox), label);

   view = gimv_column_view_new (G_LIST_MODEL (g_object_ref (store)), GTK_SELECTION_NONE);
   gtk_column_view_column_set_resizable (gimv_column_view_append_text (GTK_COLUMN_VIEW (view), _("State"), COL_STATE), TRUE);
   gtk_column_view_column_set_resizable (gimv_column_view_append_text (GTK_COLUMN_VIEW (view), _("Name Now"), COL_NAME), TRUE);
   gtk_column_view_column_set_resizable (gimv_column_view_append_text (GTK_COLUMN_VIEW (view), _("New Name"), COL_NEW), TRUE);
   gtk_column_view_column_set_resizable (gimv_column_view_append_text (GTK_COLUMN_VIEW (view), _("Folder"), COL_DIR), TRUE);
   scroll = gtk_scrolled_window_new ();
   gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scroll), view);
   gtk_widget_set_vexpand (scroll, TRUE);
   gtk_box_append (GTK_BOX (vbox), scroll);

   bbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
   gtk_widget_set_halign (bbox, GTK_ALIGN_END);
   cancel = gtk_button_new_with_mnemonic (_("_Cancel"));
   g_signal_connect (cancel, "clicked", G_CALLBACK (cb_confirm_cancel), c);
   text = g_strdup_printf (ngettext ("_Rename %u File", "_Rename %u Files", n_ok), n_ok);
   rename = gtk_button_new_with_mnemonic (text);
   g_free (text);
   gtk_widget_add_css_class (rename, "suggested-action");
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
      req_finish (r, run_rows (r, rows));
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
      req_finish (r, run_rows (r, rows));
   } else {
      confirm_show (r, rows);   /* answered there */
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
   count = run_paths ((const gchar **) from->pdata, (const gchar **) to->pdata, n, r->out);
   g_string_append_printf (r->err, ngettext ("%u file given its name back.\n",
                                             "%u files given their names back.\n", count),
                           count);
   g_ptr_array_unref (from);
   g_ptr_array_unref (to);
   req_finish (r, count == n ? GIMV_CTL_OK : GIMV_CTL_FAILED);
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
   } else if (!strcmp (argv[0], "undo")) {
      cmd_undo (r, argv);
   } else if (!strcmp (argv[0], "find")) {
      cmd_find (r, argv);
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
