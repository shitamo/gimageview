/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: the information of the image shown in the image window.
 *
 * The panel is the view of the data and notes of the thumbnail window
 * (GimvCommentView) with a page of the EXIF data: every tag of each IFD,
 * as the window of [Edit | Show EXIF Data...] shows them, read when the
 * page is shown.  The summary (the name; the camera, the lens, the focal
 * length, the f-number, the exposure, the ISO speed and the date taken)
 * is shown over the image in full screen.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "gimv_info_panel.h"

#include <string.h>

#include "gimv_comment_view.h"
#include "gimv_image_info.h"

#ifdef ENABLE_EXIF
#  include <libexif/exif-data.h>
#  include "gimv_exif.h"
#endif

typedef struct {
   GtkWidget       *widget;       /* cv->main_vbox */
   GimvCommentView *cv;
   GtkWidget       *exif_scroll;  /* the EXIF page */
   gint             exif_page;
   GimvImageInfo   *info;         /* referenced */
   gboolean         exif_done;    /* the page is of info */
} InfoPanel;

#define PANEL_KEY "gimv-info-panel"


/* a readable file of the image (not a stream, not gone) */
static const gchar *
info_file (GimvImageInfo *info)
{
   const gchar *path;

   if (!info) return NULL;
   path = gimv_image_info_get_path (info);
   if (!path || !g_file_test (path, G_FILE_TEST_IS_REGULAR)) return NULL;
   return path;
}


#ifdef ENABLE_EXIF

static gchar *
entry_value (ExifData *ed, ExifTag tag)
{
   ExifEntry *e = exif_data_get_entry (ed, tag);
   gchar buf[256];

   if (!e) return NULL;
   buf[0] = '\0';
   exif_entry_get_value (e, buf, sizeof (buf));
   g_strstrip (buf);
   if (!*buf) return NULL;
   return g_strdup (buf);
}


static void
fill_exif (InfoPanel *ip)
{
   GtkWidget *box;
   const gchar *path = info_file (ip->info);
   ExifData *ed = path ? gimv_exif_data_new_from_file (path) : NULL;
   gint i, n = 0;

   box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
   gtk_widget_set_margin_start (box, 6);
   gtk_widget_set_margin_end (box, 6);
   gtk_widget_set_margin_top (box, 6);
   gtk_widget_set_margin_bottom (box, 6);

   for (i = 0; ed && i < EXIF_IFD_COUNT; i++) {
      ExifContent *c = ed->ifd[i];
      GtkWidget *grid, *head;
      guint j;
      gint row = 0;

      if (!c || !c->count) continue;
      head = gtk_label_new (_(exif_ifd_get_name (i)));
      gtk_widget_add_css_class (head, "heading");
      gtk_label_set_xalign (GTK_LABEL (head), 0.0);
      gtk_box_append (GTK_BOX (box), head);

      grid = gtk_grid_new ();
      gtk_grid_set_column_spacing (GTK_GRID (grid), 8);
      gtk_grid_set_row_spacing (GTK_GRID (grid), 2);
      for (j = 0; j < c->count; j++) {
         ExifEntry *e = c->entries[j];
         const gchar *title;
         gchar buf[512];
         GtkWidget *l;

         if (!e || e->tag == EXIF_TAG_MAKER_NOTE) continue;
         title = exif_tag_get_title_in_ifd (e->tag, i);
         if (!title) continue;
         buf[0] = '\0';
         exif_entry_get_value (e, buf, sizeof (buf));
         g_strstrip (buf);

         l = gtk_label_new (_(title));
         gtk_label_set_xalign (GTK_LABEL (l), 0.0);
         gtk_label_set_yalign (GTK_LABEL (l), 0.0);
         gtk_widget_add_css_class (l, "dim-label");
         gtk_grid_attach (GTK_GRID (grid), l, 0, row, 1, 1);

         l = gtk_label_new (buf);
         gtk_label_set_xalign (GTK_LABEL (l), 0.0);
         gtk_label_set_wrap (GTK_LABEL (l), TRUE);
         gtk_label_set_wrap_mode (GTK_LABEL (l), PANGO_WRAP_WORD_CHAR);
         gtk_label_set_max_width_chars (GTK_LABEL (l), 30);
         gtk_widget_set_hexpand (l, TRUE);
         gtk_grid_attach (GTK_GRID (grid), l, 1, row, 1, 1);
         row++;
         n++;
      }
      gtk_box_append (GTK_BOX (box), grid);
   }
   if (ed) exif_data_unref (ed);

   if (!n) {
      GtkWidget *l = gtk_label_new (ip->info ? _("EXIF data not found.") : NULL);
      gtk_widget_add_css_class (l, "dim-label");
      gtk_box_append (GTK_BOX (box), l);
   }
   gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (ip->exif_scroll), box);
   ip->exif_done = TRUE;
}


static void
cb_switch_page (GtkNotebook *nb, GtkWidget *page, guint num, InfoPanel *ip)
{
   if ((gint) num == ip->exif_page && !ip->exif_done)
      fill_exif (ip);
}

#endif /* ENABLE_EXIF */


gchar *
gimv_info_panel_summary (GimvImageInfo *info)
{
   GString *s;
   const gchar *path;

   if (!info) return NULL;
   path = gimv_image_info_get_path (info);
   s = g_string_new (NULL);
   if (path) {
      gchar *name = g_path_get_basename (path);
      gchar *utf8 = g_filename_display_name (name);
      g_string_append (s, utf8);
      g_free (utf8);
      g_free (name);
   }

#ifdef ENABLE_EXIF
   path = info_file (info);
   if (path) {
      ExifData *ed = gimv_exif_data_new_from_file (path);

      if (ed) {
         static const ExifTag shot[] = {
            EXIF_TAG_FOCAL_LENGTH, EXIF_TAG_FNUMBER, EXIF_TAG_EXPOSURE_TIME,
            EXIF_TAG_ISO_SPEED_RATINGS, EXIF_TAG_DATE_TIME_ORIGINAL,
         };
         gchar *make = entry_value (ed, EXIF_TAG_MAKE);
         gchar *model = entry_value (ed, EXIF_TAG_MODEL);
         gchar *lens = entry_value (ed, (ExifTag) 0xa434);   /* LensModel */
         GString *line = g_string_new (NULL);
         guint k;

         /* "Canon Canon EOS ...": the maker once */
         if (model && make && !g_str_has_prefix (model, make))
            g_string_append_printf (line, "%s %s", make, model);
         else if (model)
            g_string_append (line, model);
         if (lens)
            g_string_append_printf (line, "%s%s", line->len ? "  ·  " : "", lens);
         for (k = 0; k < G_N_ELEMENTS (shot); k++) {
            gchar *v = entry_value (ed, shot[k]);
            if (!v) continue;
            if (shot[k] == EXIF_TAG_ISO_SPEED_RATINGS)
               g_string_append_printf (line, "%sISO %s", line->len ? "  " : "", v);
            else
               g_string_append_printf (line, "%s%s", line->len ? "  " : "", v);
            g_free (v);
         }
         if (line->len)
            g_string_append_printf (s, "%s%s", s->len ? "\n" : "", line->str);
         g_string_free (line, TRUE);
         g_free (make);
         g_free (model);
         g_free (lens);
         exif_data_unref (ed);
      }
   }
#endif

   if (!s->len) {
      g_string_free (s, TRUE);
      return NULL;
   }
   return g_string_free (s, FALSE);
}


void
gimv_info_panel_set_info (GtkWidget *panel, GimvImageInfo *info)
{
   InfoPanel *ip = g_object_get_data (G_OBJECT (panel), PANEL_KEY);

   if (!ip) return;
   if (ip->info == info) return;
   if (ip->info) gimv_image_info_unref (ip->info);
   ip->info = info ? gimv_image_info_ref (info) : NULL;

   if (info)
      gimv_comment_view_change_file (ip->cv, info);
   else
      gimv_comment_view_release (ip->cv);

#ifdef ENABLE_EXIF
   ip->exif_done = FALSE;
   if (ip->cv->notebook
       && gtk_notebook_get_current_page (GTK_NOTEBOOK (ip->cv->notebook)) == ip->exif_page)
      fill_exif (ip);
#endif
}


void
gimv_info_panel_shutdown (GtkWidget *panel)
{
   InfoPanel *ip = g_object_get_data (G_OBJECT (panel), PANEL_KEY);

   if (!ip || !ip->cv || !ip->cv->notebook) return;
   g_object_set_data (G_OBJECT (ip->cv->notebook), "gimv-cv-gone", GINT_TO_POINTER (1));
   g_signal_handlers_disconnect_by_data (ip->cv->notebook, ip);
}


static void
info_panel_free (InfoPanel *ip)
{
   if (ip->info) gimv_image_info_unref (ip->info);
   g_free (ip);
}


GtkWidget *
gimv_info_panel_new (void)
{
   InfoPanel *ip = g_new0 (InfoPanel, 1);

   ip->cv = gimv_comment_view_create ();
   ip->widget = ip->cv->main_vbox;
   ip->exif_page = -1;

#ifdef ENABLE_EXIF
   ip->exif_scroll = gtk_scrolled_window_new ();
   gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (ip->exif_scroll),
                                   GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
   ip->exif_page = gtk_notebook_append_page (GTK_NOTEBOOK (ip->cv->notebook),
                                             ip->exif_scroll,
                                             gtk_label_new (_("EXIF")));
   g_signal_connect (ip->cv->notebook, "switch-page", G_CALLBACK (cb_switch_page), ip);
#endif

   g_object_set_data_full (G_OBJECT (ip->widget), PANEL_KEY, ip,
                           (GDestroyNotify) info_panel_free);
   return ip->widget;
}
