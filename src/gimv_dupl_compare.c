/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: the window comparing two images of a group of the duplicate
 * images, or any two put in it.  See gimv_dupl_compare.h.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "gimv_dupl_compare.h"

#include <math.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "gimageview.h"
#include "gimv_compare_view.h"
#include "gimv_dupl_classify.h"

/* the rows of the facts: name, pixels, file, date, folder, how */
enum { ROW_NAME, ROW_PIXELS, ROW_FILE, ROW_DATE, ROW_DIR, ROW_NOTE, N_ROWS };

typedef struct {
   GtkWidget                 *window;
   GimvDuplCompareHost        host;
   gpointer                   data;

   GPtrArray                 *items;
   guint                      a, b;

   GtkWidget                 *view;
   GtkWidget                 *mode_button[GIMV_COMPARE_N_MODES];
   GtkWidget                 *actual;
   GtkWidget                 *zoom_label;
   GtkWidget                 *blink_box;
   GtkWidget                 *blink_auto;
   GtkWidget                 *diff_box;
   GtkWidget                 *diff_over;
   GtkWidget                 *diff_only;
   GtkWidget                 *gain;
   GtkWidget                 *facts[2][N_ROWS];
   GtkWidget                 *keep[2], *del[2];
   GtkWidget                 *prev, *next, *pos_label;
   gboolean                   updating;

   /* on its own (gimv_dupl_compare_open_files ()): A and B put in */
   gboolean                   free_mode;
   GtkWidget                 *open[2];
   GtkWidget                 *fact_name[2][N_ROWS];
   gchar                     *last_dir;      /* of [Open...] */
} Compare;

#define COMPARE_KEY "gimv-dupl-compare"

static void cb_open_clicked (GtkButton *button, Compare *c);


void
gimv_dupl_compare_item_free (gpointer p)
{
   GimvDuplCompareItem *item = p;

   if (!item) return;
   g_free (item->path);
   g_free (item->date);
   g_free (item->note);
   g_free (item);
}


static GimvDuplCompareItem *
item_of (Compare *c, gint which)
{
   guint i = which == 0 ? c->a : c->b;

   if (!c->items || i >= c->items->len) return NULL;
   return g_ptr_array_index (c->items, i);
}


/******************************************************************************
 *   the facts
 ******************************************************************************/

static gchar *
fact_text (GimvDuplCompareItem *item, gint row)
{
   switch (row) {
   case ROW_NAME:
      return g_filename_display_basename (item->path);
   case ROW_PIXELS:
      return item->width > 0 ? g_strdup_printf ("%d × %d", item->width, item->height)
                             : g_strdup ("—");
   case ROW_FILE: {
      gchar *size = g_format_size (item->size);
      const gchar *ext = strrchr (item->path, '.');
      gchar *up = ext && !strchr (ext, '/') ? g_ascii_strup (ext + 1, -1) : g_strdup ("");
      gchar *text = *up ? g_strdup_printf ("%s · %s", size, up) : g_strdup (size);
      if (item->quality > 0) {
         gchar *t = g_strdup_printf (_("%s · quality %d"), text, item->quality);
         g_free (text);
         text = t;
      }
      g_free (up);
      g_free (size);
      return text;
   }
   case ROW_DATE:
      return g_strdup (item->date ? item->date : "");
   case ROW_DIR: {
      gchar *d = g_path_get_dirname (item->path);
      gchar *text = g_filename_display_name (d);
      g_free (d);
      return text;
   }
   case ROW_NOTE:
      return g_strdup (item->note ? item->note : "");
   default:
      return g_strdup ("");
   }
}


static void
update_facts (Compare *c)
{
   GimvDuplCompareItem *it[2] = { item_of (c, 0), item_of (c, 1) };
   gint row, k;

   for (row = 0; row < N_ROWS; row++) {
      gchar *t[2] = { NULL, NULL };
      for (k = 0; k < 2; k++)
         t[k] = it[k] ? fact_text (it[k], row) : g_strdup ("");
      for (k = 0; k < 2; k++) {
         /* what differs stands out (the name and the note always differ) */
         gboolean differs = row != ROW_NAME && row != ROW_NOTE
                            && it[0] && it[1] && strcmp (t[0], t[1]);
         gchar *markup = differs ? g_markup_printf_escaped ("<b>%s</b>", t[k])
                                 : g_markup_escape_text (t[k], -1);
         gtk_label_set_markup (GTK_LABEL (c->facts[k][row]), markup);
         gtk_widget_set_tooltip_text (c->facts[k][row],
                                      row == ROW_NAME || row == ROW_DIR
                                      ? (it[k] ? it[k]->path : NULL) : NULL);
         g_free (markup);
      }
      g_free (t[0]);
      g_free (t[1]);
   }

   {
      gchar *text = c->items
         ? g_strdup_printf ("%u / %u", c->b + 1, c->items->len) : g_strdup ("");
      gtk_label_set_text (GTK_LABEL (c->pos_label), text);
      g_free (text);
      gtk_widget_set_sensitive (c->prev, c->items && c->items->len > 2);
      gtk_widget_set_sensitive (c->next, c->items && c->items->len > 2);
   }

   if (c->free_mode && (!it[0] || !it[1])) {
      gtk_window_set_title (GTK_WINDOW (c->window), _("Compare Images"));
   } else if (it[0] && it[1]) {
      gchar *na = g_filename_display_basename (it[0]->path);
      gchar *nb = g_filename_display_basename (it[1]->path);
      gchar *title = g_strdup_printf (_("Compare: %s ⇔ %s"), na, nb);
      gtk_window_set_title (GTK_WINDOW (c->window), title);
      g_free (title);
      g_free (na);
      g_free (nb);
   }
}


static void
mark_buttons_update (Compare *c, gint k, gboolean del)
{
   gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (del ? c->del[k] : c->keep[k]), TRUE);
   if (del) {
      gtk_widget_add_css_class (c->del[k], "destructive-action");
      gtk_widget_remove_css_class (c->keep[k], "suggested-action");
   } else {
      gtk_widget_remove_css_class (c->del[k], "destructive-action");
      gtk_widget_add_css_class (c->keep[k], "suggested-action");
   }
}


static void
update_marks (Compare *c)
{
   gint k;

   c->updating = TRUE;
   for (k = 0; k < 2; k++) {
      GimvDuplCompareItem *it = item_of (c, k);
      gboolean del = it && c->host.get_delete ? c->host.get_delete (it->path, c->data) : FALSE;
      mark_buttons_update (c, k, del);
      gtk_widget_set_sensitive (c->keep[k], it != NULL);
      gtk_widget_set_sensitive (c->del[k], it != NULL);
   }
   c->updating = FALSE;
}


static void
cb_mark_toggled (GtkToggleButton *button, Compare *c)
{
   gint k = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (button), "gimv-which"));
   gboolean del = GTK_WIDGET (button) == c->del[k];
   GimvDuplCompareItem *it = item_of (c, k);

   if (c->updating || !gtk_toggle_button_get_active (button) || !it) return;
   if (c->host.set_delete) c->host.set_delete (it->path, del, c->data);
   update_marks (c);
}


/******************************************************************************
 *   A and B
 ******************************************************************************/

static void
show_item (Compare *c, gint which)
{
   GimvDuplCompareItem *it = item_of (c, which);
   GdkPaintable *ph = NULL;

   if (it && c->host.placeholder) ph = c->host.placeholder (it->path, c->data);
   gimv_compare_view_set_file (GIMV_COMPARE_VIEW (c->view), which,
                               it ? it->path : NULL,
                               it ? it->width : 0, it ? it->height : 0, ph);
   g_clear_object (&ph);
}


static void
step_b (Compare *c, gint dir)
{
   guint n;

   if (!c->items || c->items->len < 3) return;
   n = c->items->len;
   do {
      c->b = (c->b + n + dir) % n;
   } while (c->b == c->a);
   show_item (c, 1);
   update_facts (c);
   update_marks (c);
}


static void
swap_ab (Compare *c)
{
   guint t = c->a;

   c->a = c->b;
   c->b = t;
   gimv_compare_view_swap (GIMV_COMPARE_VIEW (c->view));
   update_facts (c);
   update_marks (c);
}


/******************************************************************************
 *   the bar
 ******************************************************************************/

static void
update_bar (Compare *c)
{
   GimvCompareView *cv = GIMV_COMPARE_VIEW (c->view);
   GimvCompareMode mode = gimv_compare_view_get_mode (cv);
   gchar *text;
   gint i;

   for (i = 0; i < GIMV_COMPARE_N_MODES; i++)
      if (gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (c->mode_button[i])) != (i == (gint) mode))
         gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (c->mode_button[i]), i == (gint) mode);
   gtk_widget_set_visible (c->actual, mode == GIMV_COMPARE_SIDE);
   gtk_widget_set_visible (c->blink_box, mode == GIMV_COMPARE_BLINK);
   gtk_widget_set_visible (c->diff_box, mode == GIMV_COMPARE_DIFF);
   text = g_strdup_printf ("%.0f%%", gimv_compare_view_get_zoom (cv) * 100.0);
   gtk_label_set_text (GTK_LABEL (c->zoom_label), text);
   g_free (text);
}


static void
cb_view_changed (GimvCompareView *cv, Compare *c)
{
   gint k;

   update_bar (c);

   /* put in: the pixels known once the picture is read */
   if (!c->free_mode) return;
   for (k = 0; k < 2; k++) {
      GimvDuplCompareItem *it = item_of (c, k);
      gint w, h;
      if (it && it->width <= 0 && gimv_compare_view_get_pixels (cv, k, &w, &h)) {
         it->width = w;
         it->height = h;
         update_facts (c);
      }
   }
}


static void
cb_mode_toggled (GtkToggleButton *button, Compare *c)
{
   if (!gtk_toggle_button_get_active (button)) return;
   gimv_compare_view_set_mode (GIMV_COMPARE_VIEW (c->view),
                               GPOINTER_TO_INT (g_object_get_data (G_OBJECT (button), "gimv-mode")));
   if (gimv_compare_view_get_mode (GIMV_COMPARE_VIEW (c->view)) == GIMV_COMPARE_BLINK)
      gimv_compare_view_set_blink_auto (GIMV_COMPARE_VIEW (c->view),
                                        gtk_check_button_get_active (GTK_CHECK_BUTTON (c->blink_auto)));
   gtk_widget_grab_focus (c->view);
}


static void
cb_actual_toggled (GtkToggleButton *button, Compare *c)
{
   gimv_compare_view_set_actual (GIMV_COMPARE_VIEW (c->view),
                                 gtk_toggle_button_get_active (button));
}


static void
cb_fit (GtkButton *button, Compare *c)
{
   gimv_compare_view_fit (GIMV_COMPARE_VIEW (c->view));
}


static void
cb_100 (GtkButton *button, Compare *c)
{
   gimv_compare_view_zoom_100 (GIMV_COMPARE_VIEW (c->view));
}


static void
cb_blink_auto (GtkCheckButton *button, Compare *c)
{
   gimv_compare_view_set_blink_auto (GIMV_COMPARE_VIEW (c->view),
                                     gtk_check_button_get_active (button));
}


static void
cb_diff_over (GtkToggleButton *button, Compare *c)
{
   if (!gtk_toggle_button_get_active (button)) return;
   gimv_compare_view_set_diff_over (GIMV_COMPARE_VIEW (c->view),
                                    GTK_WIDGET (button) == c->diff_over);
}


static void
cb_gain (GtkRange *range, Compare *c)
{
   gimv_compare_view_set_diff_gain (GIMV_COMPARE_VIEW (c->view),
                                    pow (2.0, gtk_range_get_value (range)));
}


static void cb_swap (GtkButton *b, Compare *c) { swap_ab (c); }
static void cb_prev (GtkButton *b, Compare *c) { step_b (c, -1); }
static void cb_next (GtkButton *b, Compare *c) { step_b (c, 1); }


/******************************************************************************
 *   keys
 ******************************************************************************/

static gboolean
key_action (GtkWidget *widget, GVariant *args, gpointer data)
{
   Compare *c = g_object_get_data (G_OBJECT (widget), COMPARE_KEY);
   GimvCompareView *cv;
   const gchar *what = g_variant_get_string (args, NULL);

   if (!c) return FALSE;
   cv = GIMV_COMPARE_VIEW (c->view);
   if (!strcmp (what, "side"))
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (c->mode_button[GIMV_COMPARE_SIDE]), TRUE);
   else if (!strcmp (what, "blink"))
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (c->mode_button[GIMV_COMPARE_BLINK]), TRUE);
   else if (!strcmp (what, "swipe"))
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (c->mode_button[GIMV_COMPARE_SWIPE]), TRUE);
   else if (!strcmp (what, "diff"))
      gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (c->mode_button[GIMV_COMPARE_DIFF]), TRUE);
   else if (!strcmp (what, "space")) {
      /* A, B, A, ...: shown one after the other */
      if (gimv_compare_view_get_mode (cv) != GIMV_COMPARE_BLINK)
         gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (c->mode_button[GIMV_COMPARE_BLINK]), TRUE);
      else
         gimv_compare_view_set_blink_b (cv, !gimv_compare_view_get_blink_b (cv));
   }
   else if (!strcmp (what, "prev")) step_b (c, -1);
   else if (!strcmp (what, "next")) step_b (c, 1);
   else if (!strcmp (what, "swap")) swap_ab (c);
   else if (!strcmp (what, "fit")) gimv_compare_view_fit (cv);
   else if (!strcmp (what, "100")) gimv_compare_view_zoom_100 (cv);
   else if (!strcmp (what, "in")) gimv_compare_view_zoom_by (cv, 1.25);
   else if (!strcmp (what, "out")) gimv_compare_view_zoom_by (cv, 1.0 / 1.25);
   else if (!strcmp (what, "close")) gtk_window_close (GTK_WINDOW (widget));
   else return FALSE;
   return TRUE;
}


static void
add_key (GtkShortcutController *sc, const gchar *keys, const gchar *what)
{
   GtkShortcut *sh = gtk_shortcut_new (gtk_shortcut_trigger_parse_string (keys),
                                       gtk_callback_action_new (key_action, NULL, NULL));
   gtk_shortcut_set_arguments (sh, g_variant_new_string (what));
   gtk_shortcut_controller_add_shortcut (sc, sh);
}


/******************************************************************************
 *   on its own: A and B put in
 ******************************************************************************/

static gchar *
mtime_text (time_t t)
{
   struct tm tm;
   gchar buf[32];

   if (!localtime_r (&t, &tm) || strftime (buf, sizeof buf, "%Y/%m/%d %H:%M", &tm) == 0)
      return g_strdup ("");
   return g_strdup (buf);
}


/* the image of A (0) or B (1) put in: shown and told (its pixels when it
   is read) */
static void
put_in (Compare *c, gint which, const gchar *path)
{
   GimvDuplCompareItem *it;
   struct stat st;
   guint i = which == 0 ? c->a : c->b;

   if (!path || stat (path, &st) < 0 || !S_ISREG (st.st_mode)) return;

   it = g_new0 (GimvDuplCompareItem, 1);
   it->path = g_strdup (path);
   it->size = st.st_size;
   it->date = mtime_text (st.st_mtime);
   it->quality = gimv_dupl_jpeg_quality (path);   /* the header only */
   if (it->quality == 0) it->quality = -1;
   gimv_dupl_compare_item_free (g_ptr_array_index (c->items, i));
   g_ptr_array_index (c->items, i) = it;

   g_free (c->last_dir);
   c->last_dir = g_path_get_dirname (path);

   show_item (c, which);
   gimv_compare_view_fit (GIMV_COMPARE_VIEW (c->view));
   update_facts (c);
   gtk_widget_grab_focus (c->view);
}


static void
cb_open_done (GObject *source, GAsyncResult *res, gpointer data)
{
   GtkWidget *button = data;
   Compare *c = g_object_get_data (G_OBJECT (button), "gimv-compare");
   GFile *file = gtk_file_dialog_open_finish (GTK_FILE_DIALOG (source), res, NULL);

   if (file && c) {
      gchar *path = g_file_get_path (file);
      put_in (c, GPOINTER_TO_INT (g_object_get_data (G_OBJECT (button), "gimv-which")), path);
      g_free (path);
   }
   g_clear_object (&file);
   g_object_unref (button);
}


static void
cb_open_clicked (GtkButton *button, Compare *c)
{
   gint k = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (button), "gimv-which"));
   GtkFileDialog *dialog = gtk_file_dialog_new ();
   GListStore *filters = g_list_store_new (GTK_TYPE_FILE_FILTER);
   GtkFileFilter *filter;
   GimvDuplCompareItem *it = item_of (c, k), *other = item_of (c, 1 - k);
   const gchar *dir = NULL;
   gchar *d = NULL;

   gtk_file_dialog_set_title (dialog, k == 0 ? _("The Image of A") : _("The Image of B"));
   filter = gtk_file_filter_new ();
   gtk_file_filter_set_name (filter, _("Images"));
   gtk_file_filter_add_pixbuf_formats (filter);
   g_list_store_append (filters, filter);
   g_object_unref (filter);
   filter = gtk_file_filter_new ();
   gtk_file_filter_set_name (filter, _("All Files"));
   gtk_file_filter_add_pattern (filter, "*");
   g_list_store_append (filters, filter);
   g_object_unref (filter);
   gtk_file_dialog_set_filters (dialog, G_LIST_MODEL (filters));
   g_object_unref (filters);

   /* in the folder of this side, of the other, or the last one */
   if (it || other) dir = d = g_path_get_dirname ((it ? it : other)->path);
   else dir = c->last_dir;
   if (dir) {
      GFile *f = g_file_new_for_path (dir);
      gtk_file_dialog_set_initial_folder (dialog, f);
      g_object_unref (f);
   }
   g_free (d);

   g_object_set_data (G_OBJECT (button), "gimv-compare", c);
   gtk_file_dialog_open (dialog, GTK_WINDOW (c->window), NULL, cb_open_done,
                         g_object_ref (button));
   g_object_unref (dialog);
}


/* files dropped: two or more, A and B; one, the side it was dropped on */
static gboolean
drop_files (Compare *c, GdkFileList *list, gint which)
{
   GSList *files = list ? gdk_file_list_get_files (list) : NULL;   /* the list ours */
   GSList *node;
   gchar *paths[2] = { NULL, NULL };
   gint n = 0;

   for (node = files; node && n < 2; node = node->next) {
      gchar *path = g_file_get_path (node->data);
      struct stat st;
      if (path && stat (path, &st) == 0 && S_ISREG (st.st_mode))
         paths[n++] = path;
      else
         g_free (path);
   }
   g_slist_free (files);
   if (n == 0) return FALSE;
   if (n == 2) {
      put_in (c, 0, paths[0]);
      put_in (c, 1, paths[1]);
   } else {
      put_in (c, which, paths[0]);
   }
   g_free (paths[0]);
   g_free (paths[1]);
   return TRUE;
}


static gboolean
cb_drop_view (GtkDropTarget *target, const GValue *value, gdouble x, gdouble y, Compare *c)
{
   GtkWidget *w = gtk_event_controller_get_widget (GTK_EVENT_CONTROLLER (target));
   GdkFileList *list = g_value_get_boxed (value);

   return drop_files (c, list, gimv_compare_view_which_at (GIMV_COMPARE_VIEW (w), x, y));
}


static gboolean
cb_drop_column (GtkDropTarget *target, const GValue *value, gdouble x, gdouble y, Compare *c)
{
   GtkWidget *w = gtk_event_controller_get_widget (GTK_EVENT_CONTROLLER (target));
   GdkFileList *list = g_value_get_boxed (value);

   return drop_files (c, list, GPOINTER_TO_INT (g_object_get_data (G_OBJECT (w), "gimv-which")));
}


static void
add_drop (GtkWidget *widget, GCallback cb, Compare *c)
{
   GtkDropTarget *target = gtk_drop_target_new (GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
   g_signal_connect (target, "drop", cb, c);
   gtk_widget_add_controller (widget, GTK_EVENT_CONTROLLER (target));
}


/******************************************************************************
 *   the window
 ******************************************************************************/

static GtkWidget *
bar_button (GtkWidget *button)
{
   gtk_widget_set_focus_on_click (button, FALSE);
   gtk_widget_set_focusable (button, FALSE);
   return button;
}


static GtkWidget *
facts_column (Compare *c, gint k)
{
   GtkWidget *box, *head, *label, *hbox, *grid;
   gint row;

   box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 4);
   gtk_widget_set_hexpand (box, TRUE);

   head = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
   label = gtk_label_new (NULL);
   gtk_label_set_markup (GTK_LABEL (label), k == 0 ? "<b>A</b>" : "<b>B</b>");
   gtk_box_append (GTK_BOX (head), label);

   hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
   gtk_widget_add_css_class (hbox, "linked");
   c->keep[k] = bar_button (gtk_toggle_button_new_with_label (_("Keep")));
   c->del[k] = bar_button (gtk_toggle_button_new_with_label (_("Delete")));
   gtk_toggle_button_set_group (GTK_TOGGLE_BUTTON (c->del[k]), GTK_TOGGLE_BUTTON (c->keep[k]));
   g_object_set_data (G_OBJECT (c->keep[k]), "gimv-which", GINT_TO_POINTER (k));
   g_object_set_data (G_OBJECT (c->del[k]), "gimv-which", GINT_TO_POINTER (k));
   g_signal_connect (c->keep[k], "toggled", G_CALLBACK (cb_mark_toggled), c);
   g_signal_connect (c->del[k], "toggled", G_CALLBACK (cb_mark_toggled), c);
   gtk_box_append (GTK_BOX (hbox), c->keep[k]);
   gtk_box_append (GTK_BOX (hbox), c->del[k]);
   gtk_box_append (GTK_BOX (head), hbox);

   /* on its own: the image of A or B chosen (shown then) */
   c->open[k] = bar_button (gtk_button_new_with_label (k == 0 ? _("Open A...") : _("Open B...")));
   gtk_widget_set_tooltip_text (c->open[k], k == 0 ? _("Choose the image of A (or drop it on the left)")
                                                   : _("Choose the image of B (or drop it on the right)"));
   g_object_set_data (G_OBJECT (c->open[k]), "gimv-which", GINT_TO_POINTER (k));
   g_signal_connect (c->open[k], "clicked", G_CALLBACK (cb_open_clicked), c);
   gtk_widget_set_visible (c->open[k], FALSE);
   gtk_box_append (GTK_BOX (head), c->open[k]);

   if (k == 1) {
      c->prev = bar_button (gtk_button_new_from_icon_name ("go-previous-symbolic"));
      gtk_widget_set_tooltip_text (c->prev, _("The previous image of the group as B (Left)"));
      g_signal_connect (c->prev, "clicked", G_CALLBACK (cb_prev), c);
      c->pos_label = gtk_label_new (NULL);
      gtk_widget_add_css_class (c->pos_label, "dim-label");
      c->next = bar_button (gtk_button_new_from_icon_name ("go-next-symbolic"));
      gtk_widget_set_tooltip_text (c->next, _("The next image of the group as B (Right)"));
      g_signal_connect (c->next, "clicked", G_CALLBACK (cb_next), c);
      gtk_box_append (GTK_BOX (head), c->prev);
      gtk_box_append (GTK_BOX (head), c->pos_label);
      gtk_box_append (GTK_BOX (head), c->next);
   }
   gtk_box_append (GTK_BOX (box), head);

   grid = gtk_grid_new ();
   gtk_grid_set_column_spacing (GTK_GRID (grid), 10);
   gtk_grid_set_row_spacing (GTK_GRID (grid), 2);
   for (row = 0; row < N_ROWS; row++) {
      static const gchar *names[N_ROWS] = {
         N_("Name"), N_("Pixels"), N_("File"), N_("Date"), N_("Folder"), N_("How"),
      };
      GtkWidget *name = gtk_label_new (_(names[row]));
      gtk_label_set_xalign (GTK_LABEL (name), 0.0);
      gtk_widget_add_css_class (name, "dim-label");
      gtk_grid_attach (GTK_GRID (grid), name, 0, row, 1, 1);
      c->fact_name[k][row] = name;
      label = gtk_label_new (NULL);
      gtk_label_set_xalign (GTK_LABEL (label), 0.0);
      gtk_label_set_ellipsize (GTK_LABEL (label), PANGO_ELLIPSIZE_MIDDLE);
      gtk_label_set_width_chars (GTK_LABEL (label), 10);
      gtk_label_set_max_width_chars (GTK_LABEL (label), 10);
      gtk_label_set_selectable (GTK_LABEL (label), FALSE);
      gtk_widget_set_hexpand (label, TRUE);
      gtk_grid_attach (GTK_GRID (grid), label, 1, row, 1, 1);
      c->facts[k][row] = label;
   }
   gtk_box_append (GTK_BOX (box), grid);
   return box;
}


static GtkWidget *
mode_button (Compare *c, GtkWidget *group, GimvCompareMode mode,
             const gchar *label, const gchar *tip)
{
   GtkWidget *button = bar_button (gtk_toggle_button_new_with_mnemonic (label));

   if (group) gtk_toggle_button_set_group (GTK_TOGGLE_BUTTON (button), GTK_TOGGLE_BUTTON (group));
   gtk_widget_set_tooltip_text (button, tip);
   g_object_set_data (G_OBJECT (button), "gimv-mode", GINT_TO_POINTER (mode));
   g_signal_connect (button, "toggled", G_CALLBACK (cb_mode_toggled), c);
   c->mode_button[mode] = button;
   return button;
}


static void
compare_free (gpointer p)
{
   Compare *c = p;
   if (c->items) g_ptr_array_unref (c->items);
   g_free (c->last_dir);
   g_free (c);
}


GtkWidget *
gimv_dupl_compare_new (GtkWindow *parent, const GimvDuplCompareHost *host, gpointer data)
{
   Compare *c = g_new0 (Compare, 1);
   GtkWidget *window, *vbox, *bar, *box, *w, *facts, *sep;
   GtkSizeGroup *size_group;
   GtkEventController *sc;

   c->host = *host;
   c->data = data;

   window = gtk_window_new ();
   c->window = window;
   g_object_set_data_full (G_OBJECT (window), COMPARE_KEY, c, compare_free);
   gtk_window_set_title (GTK_WINDOW (window), _("Compare"));
   gtk_window_set_default_size (GTK_WINDOW (window), 1100, 800);
   if (parent) {
      gtk_window_set_transient_for (GTK_WINDOW (window), parent);
      gtk_window_set_destroy_with_parent (GTK_WINDOW (window), TRUE);
   }

   vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
   gtk_window_set_child (GTK_WINDOW (window), vbox);

   /* the bar: how, the zoom, ... */
   bar = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
   gtk_widget_set_margin_start (bar, 6);
   gtk_widget_set_margin_end (bar, 6);
   gtk_widget_set_margin_top (bar, 6);
   gtk_widget_set_margin_bottom (bar, 6);
   gtk_box_append (GTK_BOX (vbox), bar);

   box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
   gtk_widget_add_css_class (box, "linked");
   w = mode_button (c, NULL, GIMV_COMPARE_SIDE, _("_Side by Side"),
                    _("A and B side by side; zooming and moving one moves the other (1)"));
   gtk_box_append (GTK_BOX (box), w);
   gtk_box_append (GTK_BOX (box),
                   mode_button (c, w, GIMV_COMPARE_BLINK, _("_Blink"),
                                _("A and B at the same place, one after the other: "
                                  "Space or a click (2)")));
   gtk_box_append (GTK_BOX (box),
                   mode_button (c, w, GIMV_COMPARE_SWIPE, _("S_wipe"),
                                _("A left of the divider, B right of it: drag the divider (3)")));
   gtk_box_append (GTK_BOX (box),
                   mode_button (c, w, GIMV_COMPARE_DIFF, _("_Differences"),
                                _("Where B differs from A (4)")));
   gtk_box_append (GTK_BOX (bar), box);

   c->actual = bar_button (gtk_toggle_button_new_with_mnemonic (_("_Actual Pixels")));
   gtk_widget_set_tooltip_text (c->actual, _("Each at its own pixels (otherwise B as large as A)"));
   g_signal_connect (c->actual, "toggled", G_CALLBACK (cb_actual_toggled), c);
   gtk_box_append (GTK_BOX (bar), c->actual);

   c->blink_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
   c->blink_auto = gtk_check_button_new_with_mnemonic (_("_Automatically"));
   gtk_widget_set_focusable (c->blink_auto, FALSE);
   gtk_widget_set_tooltip_text (c->blink_auto, _("A and B by turns, by themselves"));
   g_signal_connect (c->blink_auto, "toggled", G_CALLBACK (cb_blink_auto), c);
   gtk_box_append (GTK_BOX (c->blink_box), c->blink_auto);
   gtk_box_append (GTK_BOX (bar), c->blink_box);

   c->diff_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
   box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
   gtk_widget_add_css_class (box, "linked");
   c->diff_over = bar_button (gtk_toggle_button_new_with_mnemonic (_("_Over A")));
   gtk_widget_set_tooltip_text (c->diff_over, _("The differences in red over A"));
   c->diff_only = bar_button (gtk_toggle_button_new_with_mnemonic (_("Differences _Only")));
   gtk_widget_set_tooltip_text (c->diff_only, _("Only the differences: the larger, the brighter"));
   gtk_toggle_button_set_group (GTK_TOGGLE_BUTTON (c->diff_only), GTK_TOGGLE_BUTTON (c->diff_over));
   gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (c->diff_over), TRUE);
   g_signal_connect (c->diff_over, "toggled", G_CALLBACK (cb_diff_over), c);
   g_signal_connect (c->diff_only, "toggled", G_CALLBACK (cb_diff_over), c);
   gtk_box_append (GTK_BOX (box), c->diff_over);
   gtk_box_append (GTK_BOX (box), c->diff_only);
   gtk_box_append (GTK_BOX (c->diff_box), box);
   w = gtk_label_new (_("Strength"));
   gtk_box_append (GTK_BOX (c->diff_box), w);
   c->gain = gtk_scale_new_with_range (GTK_ORIENTATION_HORIZONTAL, 0.0, 5.0, 0.5);
   gtk_range_set_value (GTK_RANGE (c->gain), 2.0);
   gtk_scale_set_draw_value (GTK_SCALE (c->gain), FALSE);
   gtk_widget_set_size_request (c->gain, 120, -1);
   gtk_widget_set_focusable (c->gain, FALSE);
   gtk_widget_set_tooltip_text (c->gain, _("Small differences shown more strongly"));
   g_signal_connect (c->gain, "value-changed", G_CALLBACK (cb_gain), c);
   gtk_box_append (GTK_BOX (c->diff_box), c->gain);
   gtk_box_append (GTK_BOX (bar), c->diff_box);

   w = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 0);
   gtk_widget_set_hexpand (w, TRUE);
   gtk_box_append (GTK_BOX (bar), w);

   w = bar_button (gtk_button_new_with_mnemonic (_("_Fit")));
   gtk_widget_set_tooltip_text (w, _("The whole pictures (0)"));
   g_signal_connect (w, "clicked", G_CALLBACK (cb_fit), c);
   gtk_box_append (GTK_BOX (bar), w);
   w = bar_button (gtk_button_new_with_label ("100%"));
   gtk_widget_set_tooltip_text (w, _("A at its actual size (1:1)"));
   g_signal_connect (w, "clicked", G_CALLBACK (cb_100), c);
   gtk_box_append (GTK_BOX (bar), w);
   c->zoom_label = gtk_label_new (NULL);
   gtk_label_set_width_chars (GTK_LABEL (c->zoom_label), 6);
   gtk_label_set_xalign (GTK_LABEL (c->zoom_label), 1.0);
   gtk_widget_add_css_class (c->zoom_label, "dim-label");
   gtk_box_append (GTK_BOX (bar), c->zoom_label);

   /* the pictures */
   c->view = gimv_compare_view_new ();
   g_signal_connect (c->view, "changed", G_CALLBACK (cb_view_changed), c);
   gtk_box_append (GTK_BOX (vbox), c->view);

   /* the facts of A and B */
   facts = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
   gtk_widget_set_margin_start (facts, 10);
   gtk_widget_set_margin_end (facts, 10);
   gtk_widget_set_margin_top (facts, 8);
   gtk_widget_set_margin_bottom (facts, 8);
   /* A and B as wide (the buttons in between stay in place) */
   size_group = gtk_size_group_new (GTK_SIZE_GROUP_HORIZONTAL);
   w = facts_column (c, 0);
   gtk_size_group_add_widget (size_group, w);
   g_object_set_data (G_OBJECT (w), "gimv-which", GINT_TO_POINTER (0));
   g_object_set_data (G_OBJECT (window), "gimv-compare-column-a", w);
   gtk_box_append (GTK_BOX (facts), w);
   sep = bar_button (gtk_button_new_with_label ("⇄"));
   gtk_widget_set_valign (sep, GTK_ALIGN_START);
   gtk_widget_set_tooltip_text (sep, _("Swap A and B: A becomes B and B becomes A (X)"));
   g_signal_connect (sep, "clicked", G_CALLBACK (cb_swap), c);
   gtk_box_append (GTK_BOX (facts), sep);
   w = facts_column (c, 1);
   gtk_size_group_add_widget (size_group, w);
   g_object_unref (size_group);
   g_object_set_data (G_OBJECT (w), "gimv-which", GINT_TO_POINTER (1));
   g_object_set_data (G_OBJECT (window), "gimv-compare-column-b", w);
   gtk_box_append (GTK_BOX (facts), w);
   /* done comparing */
   w = bar_button (gtk_button_new_with_mnemonic (_("_Close")));
   gtk_widget_set_valign (w, GTK_ALIGN_END);
   gtk_widget_set_tooltip_text (w, _("Close this window (Esc)"));
   g_signal_connect_swapped (w, "clicked", G_CALLBACK (gtk_window_close), window);
   gtk_box_append (GTK_BOX (facts), w);
   gtk_box_append (GTK_BOX (vbox), gtk_separator_new (GTK_ORIENTATION_HORIZONTAL));
   gtk_box_append (GTK_BOX (vbox), facts);

   /* the keys, wherever the focus is */
   sc = gtk_shortcut_controller_new ();
   gtk_event_controller_set_propagation_phase (sc, GTK_PHASE_CAPTURE);
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "1|KP_1", "side");
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "2|KP_2", "blink");
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "3|KP_3", "swipe");
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "4|KP_4", "diff");
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "space", "space");
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "Left|Page_Up", "prev");
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "Right|Page_Down", "next");
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "x", "swap");
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "0|KP_0", "fit");
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "plus|equal|KP_Add", "in");
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "minus|KP_Subtract", "out");
   add_key (GTK_SHORTCUT_CONTROLLER (sc), "Escape", "close");
   gtk_widget_add_controller (window, sc);

   gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (c->mode_button[GIMV_COMPARE_SIDE]), TRUE);
   update_bar (c);
   return window;
}


void
gimv_dupl_compare_set_items (GtkWidget *window, GPtrArray *items, guint a, guint b)
{
   Compare *c = g_object_get_data (G_OBJECT (window), COMPARE_KEY);

   g_return_if_fail (c && items && a < items->len && b < items->len);

   if (c->items) g_ptr_array_unref (c->items);
   c->items = items;
   c->a = a;
   c->b = b;
   show_item (c, 0);
   show_item (c, 1);
   gimv_compare_view_fit (GIMV_COMPARE_VIEW (c->view));
   update_facts (c);
   update_marks (c);
   gtk_widget_grab_focus (c->view);
}


void
gimv_dupl_compare_marks_changed (GtkWidget *window)
{
   Compare *c = g_object_get_data (G_OBJECT (window), COMPARE_KEY);

   if (c) update_marks (c);
}


GtkWidget *
gimv_dupl_compare_open_files (GtkWindow *parent, GList *paths)
{
   static const GimvDuplCompareHost none = { NULL, NULL, NULL };
   GtkWidget *window = gimv_dupl_compare_new (parent, &none, NULL);
   Compare *c = g_object_get_data (G_OBJECT (window), COMPARE_KEY);
   GList *node;
   gint k, n;

   c->free_mode = TRUE;
   c->items = g_ptr_array_new_with_free_func (gimv_dupl_compare_item_free);
   g_ptr_array_add (c->items, NULL);
   g_ptr_array_add (c->items, NULL);
   c->a = 0;
   c->b = 1;
   if (parent) gtk_window_set_destroy_with_parent (GTK_WINDOW (window), FALSE);

   /* no group, no marks, nothing "how" */
   for (k = 0; k < 2; k++) {
      gtk_widget_set_visible (gtk_widget_get_parent (c->keep[k]), FALSE);
      gtk_widget_set_visible (c->open[k], TRUE);
      gtk_widget_set_visible (c->fact_name[k][ROW_NOTE], FALSE);
      gtk_widget_set_visible (c->facts[k][ROW_NOTE], FALSE);
   }
   gtk_widget_set_visible (c->prev, FALSE);
   gtk_widget_set_visible (c->next, FALSE);
   gtk_widget_set_visible (c->pos_label, FALSE);

   add_drop (c->view, G_CALLBACK (cb_drop_view), c);
   gimv_compare_view_set_empty_text (GIMV_COMPARE_VIEW (c->view), 0,
                                     _("Drop the image of A here, or [Open A...]"));
   gimv_compare_view_set_empty_text (GIMV_COMPARE_VIEW (c->view), 1,
                                     _("Drop the image of B here, or [Open B...]"));
   add_drop (g_object_get_data (G_OBJECT (window), "gimv-compare-column-a"),
             G_CALLBACK (cb_drop_column), c);
   add_drop (g_object_get_data (G_OBJECT (window), "gimv-compare-column-b"),
             G_CALLBACK (cb_drop_column), c);

   for (node = paths, n = 0; node && n < 2; node = node->next)
      if (node->data) put_in (c, n++, node->data);
   update_facts (c);
   gtk_window_present (GTK_WINDOW (window));
   return window;
}
