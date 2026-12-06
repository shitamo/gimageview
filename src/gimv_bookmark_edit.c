/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: bookmarking images (the popover with the note).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "intl.h"
#include <gtk/gtk.h>

#include "gimv_bookmark.h"
#include "gimv_bookmark_edit.h"
#include "gimv_image_info.h"
#include "fr-archive.h"

typedef struct {
   GtkWidget *popover;
   GtkWidget *entry;
   GPtrArray *paths;
   gchar     *note;       /* the note when it opened */
   gboolean   editing;    /* all of them bookmarked already */
} Edit;


static void
edit_free (Edit *e)
{
   g_ptr_array_unref (e->paths);
   g_free (e->note);
   g_free (e);
}


static gboolean
idle_unparent (gpointer data)
{
   GtkWidget *popover = data;

   gtk_widget_unparent (popover);
   g_object_unref (popover);
   return G_SOURCE_REMOVE;
}


/* closed with Esc or a click elsewhere: nothing changes (Cancel) */
static void
cb_closed (GtkPopover *popover, Edit *e)
{
   /* not in its own signal */
   g_idle_add (idle_unparent, g_object_ref (popover));
}


/* Save (Enter): the ones not bookmarked yet are added; the note is set
 * on all of them only when it was changed (several with different notes
 * keep theirs) */
static void
cb_save (GtkWidget *widget, Edit *e)
{
   const gchar *text = gtk_editable_get_text (GTK_EDITABLE (e->entry));
   gboolean set_note = g_strcmp0 (text, e->note);
   guint i;

   for (i = 0; i < e->paths->len; i++) {
      const gchar *path = g_ptr_array_index (e->paths, i);
      gimv_bookmark_add (path);
      if (set_note) gimv_bookmark_set_note (path, text);
   }
   gtk_popover_popdown (GTK_POPOVER (e->popover));
}


static void
cb_cancel (GtkButton *button, Edit *e)
{
   gtk_popover_popdown (GTK_POPOVER (e->popover));
}


static void
cb_remove (GtkButton *button, Edit *e)
{
   guint i;

   for (i = 0; i < e->paths->len; i++)
      gimv_bookmark_remove (g_ptr_array_index (e->paths, i));
   gtk_popover_popdown (GTK_POPOVER (e->popover));
}


/* like the bookmark popup of a web browser: nothing is changed until
 * Save; a bookmark there already can be removed instead */
void
gimv_bookmark_edit (GtkWidget *parent, const GdkRectangle *rect, GList *paths)
{
   GtkWidget *box, *label, *hbox, *button;
   Edit *e;
   GList *node;
   gboolean images = TRUE;   /* no folder or archive among them */
   gchar *title;
   guint i;

   g_return_if_fail (GTK_IS_WIDGET (parent));
   if (!paths) return;

   e = g_new0 (Edit, 1);
   e->paths = g_ptr_array_new_with_free_func (g_free);
   for (node = paths; node; node = g_list_next (node)) {
      const gchar *path = node->data;
      if (!path || !*path) continue;
      /* the full path (an image given on the command line) */
      g_ptr_array_add (e->paths, g_canonicalize_filename (path, NULL));
   }
   if (!e->paths->len) {
      edit_free (e);
      return;
   }

   /* editing when all are bookmarked; their note when they share one */
   e->editing = TRUE;
   for (i = 0; i < e->paths->len; i++) {
      GimvBookmark *bm = gimv_bookmark_get (g_ptr_array_index (e->paths, i));
      const gchar *note = bm && bm->note ? bm->note : "";

      if (!bm) e->editing = FALSE;
      if (i == 0)
         e->note = g_strdup (note);
      else if (g_strcmp0 (e->note, note))
         g_clear_pointer (&e->note, g_free);
      gimv_bookmark_free (bm);
   }
   if (!e->editing || !e->note) {
      g_free (e->note);
      e->note = g_strdup ("");
   }

   for (i = 0; i < e->paths->len; i++)
      if (!g_file_test (g_ptr_array_index (e->paths, i), G_FILE_TEST_IS_REGULAR)
          || fr_archive_utils_get_file_name_ext (g_ptr_array_index (e->paths, i)))
         images = FALSE;
   if (e->paths->len == 1)
      title = g_strdup (e->editing ? _("Edit Bookmark") : _("Add Bookmark"));
   else if (e->editing)
      title = g_strdup_printf (ngettext ("Edit %'u Bookmark", "Edit %'u Bookmarks",
                                         e->paths->len), e->paths->len);
   else if (images)
      title = g_strdup_printf (ngettext ("Bookmark %'u Image", "Bookmark %'u Images",
                                         e->paths->len), e->paths->len);
   else
      /* TRANSLATORS: images, folders and archives */
      title = g_strdup_printf (ngettext ("Bookmark %'u Item", "Bookmark %'u Items",
                                         e->paths->len), e->paths->len);

   e->popover = gtk_popover_new ();
   gtk_widget_set_parent (e->popover, parent);
   if (rect) gtk_popover_set_pointing_to (GTK_POPOVER (e->popover), rect);
   g_object_set_data_full (G_OBJECT (e->popover), "gimv-bookmark-edit", e,
                           (GDestroyNotify) edit_free);

   box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
   gtk_widget_set_margin_start (box, 6);
   gtk_widget_set_margin_end (box, 6);
   gtk_widget_set_margin_top (box, 6);
   gtk_widget_set_margin_bottom (box, 6);
   label = gtk_label_new (title);
   gtk_widget_add_css_class (label, "heading");
   gtk_box_append (GTK_BOX (box), label);
   gtk_box_append (GTK_BOX (box), gtk_separator_new (GTK_ORIENTATION_HORIZONTAL));
   g_free (title);

   e->entry = gtk_entry_new ();
   label = gtk_label_new_with_mnemonic (_("_Note:"));
   gtk_label_set_xalign (GTK_LABEL (label), 0.0);
   gtk_label_set_mnemonic_widget (GTK_LABEL (label), e->entry);
   gtk_widget_set_margin_top (label, 6);
   gtk_box_append (GTK_BOX (box), label);
   gtk_entry_set_placeholder_text (GTK_ENTRY (e->entry), _("Note (may be left empty)"));
   gtk_editable_set_text (GTK_EDITABLE (e->entry), e->note);
   gtk_editable_set_width_chars (GTK_EDITABLE (e->entry), 32);
   g_signal_connect (e->entry, "activate", G_CALLBACK (cb_save), e);
   gtk_box_append (GTK_BOX (box), e->entry);

   hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
   gtk_widget_set_halign (hbox, GTK_ALIGN_END);
   gtk_widget_set_margin_top (hbox, 6);
   if (e->editing) {
      button = gtk_button_new_with_mnemonic (
         e->paths->len == 1 ? _("_Remove Bookmark") : _("_Remove Bookmarks"));
      g_signal_connect (button, "clicked", G_CALLBACK (cb_remove), e);
   } else {
      button = gtk_button_new_with_mnemonic (_("_Cancel"));
      g_signal_connect (button, "clicked", G_CALLBACK (cb_cancel), e);
   }
   gtk_box_append (GTK_BOX (hbox), button);
   button = gtk_button_new_with_mnemonic (_("_Save"));
   gtk_widget_add_css_class (button, "suggested-action");
   g_signal_connect (button, "clicked", G_CALLBACK (cb_save), e);
   gtk_box_append (GTK_BOX (hbox), button);
   gtk_box_append (GTK_BOX (box), hbox);

   gtk_popover_set_child (GTK_POPOVER (e->popover), box);
   g_signal_connect (e->popover, "closed", G_CALLBACK (cb_closed), e);
   gtk_popover_popup (GTK_POPOVER (e->popover));
   gtk_widget_grab_focus (e->entry);
}


/* the paths to bookmark of a list of GimvImageInfo: images, folders and
 * archives (not files inside an archive, not streams) */
static gboolean
can_bookmark (GimvImageInfo *info)
{
   return info && !(info->flags & GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG)
          && !(info->flags & GIMV_IMAGE_INFO_MRL_FLAG);
}


gboolean
gimv_bookmark_has_info (GimvImageInfo *info)
{
   const gchar *path;

   if (!can_bookmark (info)) return FALSE;
   path = gimv_image_info_get_path (info);
   if (!path) return FALSE;
   /* "../" of the thumbnail view is the folder above */
   {
      g_autofree gchar *full = g_canonicalize_filename (path, NULL);
      return gimv_bookmark_has (full);
   }
}


GList *
gimv_bookmark_paths_of_infos (GList *infos)
{
   GList *paths = NULL, *node;

   for (node = infos; node; node = g_list_next (node)) {
      GimvImageInfo *info = node->data;
      if (!can_bookmark (info)) continue;
      paths = g_list_prepend (paths, g_strdup (gimv_image_info_get_path (info)));
   }
   return g_list_reverse (paths);
}
