/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView
 * Copyright (C) 2001 Takuro Ashie
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 * $Id: thumbnail_view_album.c,v 1.16 2004/09/21 08:44:32 makeinu Exp $
 */

#include <string.h>

#include "gimv_bookmark.h"
#include "gimageview.h"
#include "charset.h"

#include "dnd.h"
#include "fileutil.h"
#include "gimv_comment.h"
#include "gimv_find_popover.h"
#include "gimv_thumb.h"
#include "gimv_thumb_view.h"
#include "gimv_thumb_win.h"
#include "gimv_zalbum.h"
#include "gtk2-compat.h"
#include "gtkutils.h"
#include "prefs.h"


#define THUMBALBUM_LABEL  "Album"
#define THUMBALBUM2_LABEL "Album 2"
#define THUMBALBUM3_LABEL "Album 3"


static void       thumbalbum_freeze                   (GimvThumbView  *tv);
static void       thumbalbum_thaw                     (GimvThumbView  *tv);
static void       thumbalbum_append_thumb_frame       (GimvThumbView  *tv,
                                                       GimvThumb      *thumb,
                                                       const gchar    *dest_mode);
static void       thumbalbum_update_thumbnail         (GimvThumbView  *tv,
                                                       GimvThumb      *thumb,
                                                       const gchar    *dest_mode);
static GList     *thumbalbum_get_load_list            (GimvThumbView  *tv);
static void       thumbalbum_remove_thumbnail         (GimvThumbView  *tv,
                                                       GimvThumb      *thumb);
static void       thumbalbum_adjust                   (GimvThumbView  *tv,
                                                       GimvThumb      *thumb);
static GtkWidget *thumbalbum_create                   (GimvThumbView  *tv,
                                                       const gchar    *dest_mode);
static gboolean   thumbalbum_set_selection            (GimvThumbView  *tv,
                                                       GimvThumb      *thumb,
                                                       gboolean        select);
static void       thumbalbum_set_focus                (GimvThumbView  *tv,
                                                       GimvThumb      *thumb);
static GimvThumb *thumbalbum_get_focus                (GimvThumbView  *tv);
static gboolean   thumbalbum_thumbnail_is_whole_in_viewport (GimvThumbView *tv,
                                                           GimvThumb     *thumb);
static gboolean   thumbalbum_thumbnail_is_in_viewport (GimvThumbView  *tv,
                                                       GimvThumb      *thumb);

GimvThumbViewPlugin thumbalbum_modes[] =
{
   {GIMV_THUMBNAIL_VIEW_IF_VERSION,
    N_("Album"),
    0,
    thumbalbum_create,
    thumbalbum_freeze,
    thumbalbum_thaw,
    thumbalbum_append_thumb_frame,
    thumbalbum_update_thumbnail,
    thumbalbum_remove_thumbnail,
    thumbalbum_get_load_list,
    thumbalbum_adjust,
    thumbalbum_set_selection,
    thumbalbum_set_focus,
    thumbalbum_get_focus,
    thumbalbum_thumbnail_is_in_viewport,
    thumbalbum_thumbnail_is_whole_in_viewport},

   {GIMV_THUMBNAIL_VIEW_IF_VERSION,
    N_("Album 2"),
    10,
    thumbalbum_create,
    thumbalbum_freeze,
    thumbalbum_thaw,
    thumbalbum_append_thumb_frame,
    thumbalbum_update_thumbnail,
    thumbalbum_remove_thumbnail,
    thumbalbum_get_load_list,
    thumbalbum_adjust,
    thumbalbum_set_selection,
    thumbalbum_set_focus,
    thumbalbum_get_focus,
    thumbalbum_thumbnail_is_in_viewport,
    thumbalbum_thumbnail_is_whole_in_viewport},

   {GIMV_THUMBNAIL_VIEW_IF_VERSION,
    N_("Album 3"),
    20,
    thumbalbum_create,
    thumbalbum_freeze,
    thumbalbum_thaw,
    thumbalbum_append_thumb_frame,
    thumbalbum_update_thumbnail,
    thumbalbum_remove_thumbnail,
    thumbalbum_get_load_list,
    thumbalbum_adjust,
    thumbalbum_set_selection,
    thumbalbum_set_focus,
    thumbalbum_get_focus,
    thumbalbum_thumbnail_is_in_viewport,
    thumbalbum_thumbnail_is_whole_in_viewport},
};
gint thumbalbum_modes_num
   = sizeof (thumbalbum_modes) / sizeof (GimvThumbViewPlugin);


typedef struct ThumbViewData_Tag
{
   GtkWidget *album;
} ThumbViewData;


/* defined in thumbview_list.c */
void   album_create_title_idx_list  (void);
gchar *album_create_label_str       (GimvThumb *thumb);


/******************************************************************************
 *
 *   Callback functions.
 *
 ******************************************************************************/
static gboolean
cb_album_button_press (GtkWidget *widget, GimvEventButton *event, gpointer data)
{
   GimvThumbView *tv = data;
   gint row;
   GimvThumb *thumb;
   gboolean retval = event->button == 3 ? TRUE : FALSE;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), retval);

   row = gimv_zlist_cell_index_from_xy (GIMV_ZLIST (widget), event->x, event->y);
   if (row < 0) {
      gimv_drag_source_unset (widget);
      g_object_set_data (G_OBJECT (widget), "drag-unset", GINT_TO_POINTER (1));
      gimv_thumb_win_notebook_drag_src_unset (tv->tw);   /* FIXME!! */
      return retval;
   }

   thumb = gimv_zalbum_get_cell_data (GIMV_ZALBUM (widget), row);
   if (!thumb) return retval;

   retval = gimv_thumb_view_thumb_button_press_cb (widget, event, thumb);

   return retval;
}


/* GTK4: GTK2 converted wheel events into button 4-7 presses
 * (SIGNAL_CONNECT_TRANSRATE_SCROLL) so that the mouse button preferences
 * apply to the wheel too.  Do the same here. */
static gboolean
cb_album_scroll (GtkWidget *widget, GimvEventScroll *event, gpointer data)
{
   GimvEventButton be;

   memset (&be, 0, sizeof (be));
   switch (event->direction) {
   case GDK_SCROLL_UP:
      be.button = 4;
      break;
   case GDK_SCROLL_DOWN:
      be.button = 5;
      break;
   case GDK_SCROLL_LEFT:
      be.button = 6;
      break;
   case GDK_SCROLL_RIGHT:
      be.button = 7;
      break;
   case GDK_SCROLL_SMOOTH:
   default:
      if (event->delta_y < 0)
         be.button = 4;
      else if (event->delta_y > 0)
         be.button = 5;
      else if (event->delta_x < 0)
         be.button = 6;
      else if (event->delta_x > 0)
         be.button = 7;
      else
         return FALSE;
      break;
   }

   be.type       = GIMV_BUTTON_PRESS;
   be.time       = event->time;
   be.x          = event->x;
   be.y          = event->y;
   be.x_root     = event->x;
   be.y_root     = event->y;
   be.state      = event->state;
   be.event      = event->event;
   be.controller = event->controller;

   return cb_album_button_press (widget, &be, data);
}


static gboolean
cb_album_button_release (GtkWidget *widget, GimvEventButton *event, gpointer data)
{
   GimvThumbView *tv = data;
   GimvThumb *thumb;
   gint row;
   gpointer dnd_unset;
   gboolean retval;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);

   dnd_unset = g_object_get_data (G_OBJECT (widget), "drag-unset");
   if (dnd_unset)
      dnd_src_set  (widget, dnd_types_uri, dnd_types_uri_num);
   dnd_unset = FALSE;

   row = gimv_zlist_cell_index_from_xy (GIMV_ZLIST (widget), event->x, event->y);
   if (row < 0) {
      gimv_thumb_win_notebook_drag_src_reset (tv->tw);   /* FIXME!! */
      return FALSE;
   }

   thumb = gimv_zalbum_get_cell_data (GIMV_ZALBUM (widget), row);
   if (!thumb) return FALSE;

   retval = gimv_thumb_view_thumb_button_release_cb (widget, event, thumb);

   gtk_widget_grab_focus (widget);
   thumbalbum_set_focus (tv, thumb);

   return retval;
}


static void
cb_select_cell (GimvZAlbum *album, gint idx, GimvThumbView *tv)
{
   GimvThumb *thumb;

   g_return_if_fail (GIMV_IS_ZALBUM (album));
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   thumb = gimv_zalbum_get_cell_data (GIMV_ZALBUM (album), idx);
   g_return_if_fail (GIMV_IS_THUMB (thumb));

   thumb->selected = TRUE;
   gimv_thumb_view_focus_changed (tv);
}

static void
cb_unselect_cell (GimvZAlbum *album, gint idx, GimvThumbView *tv)
{
   GimvThumb *thumb;

   g_return_if_fail (GIMV_IS_ZALBUM (album));
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   thumb = gimv_zalbum_get_cell_data (GIMV_ZALBUM (album), idx);
   g_return_if_fail (GIMV_IS_THUMB (thumb));

   thumb->selected = FALSE;
}


static gboolean
cb_album_key_press (GtkWidget *widget,
                    GimvEventKey *event,
                    GimvThumbView *tv)
{
   GimvThumb *thumb = NULL;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);

   if (GIMV_ZLIST (widget)->focus >= 0)
      thumb = gimv_zalbum_get_cell_data (GIMV_ZALBUM (widget),
                                         GIMV_ZLIST (widget)->focus);

   if (gimv_thumb_view_thumb_key_press_cb(widget, event, thumb))
      return FALSE;

   {
      switch (event->keyval) {
      case GDK_KEY_Left:
      case GDK_KEY_Right:
      case GDK_KEY_Up:
      case GDK_KEY_Down:
         if (event->state & GDK_SHIFT_MASK) {
            gimv_thumb_view_set_selection_all (tv, FALSE);
            gimv_thumb_view_set_selection (thumb, TRUE);
            gimv_thumb_view_open_image (tv, thumb,
                                        GIMV_THUMB_VIEW_OPEN_IMAGE_PREVIEW);
         }
         return TRUE;
      case GDK_KEY_Return:
         if (!thumb) break;
         if (event->state & GDK_SHIFT_MASK || event->state & GDK_CONTROL_MASK) {
            /* is there somteing to do? */
         } else {
            gimv_thumb_view_set_selection_all (tv, FALSE);
         }
         gimv_thumb_view_set_selection (thumb, TRUE);
         gimv_thumb_view_open_image (tv, thumb,
                                     GIMV_THUMB_VIEW_OPEN_IMAGE_AUTO);
         break;
      case GDK_KEY_space:
         if (!thumb) break;
         gimv_thumb_view_set_selection (thumb, !thumb->selected);
         break;
      case GDK_KEY_Delete:
         gimv_thumb_view_delete_files (tv);
         break;
      default:
         break;
      }
   }

   return FALSE;
}


/*
 *  Ctrl+F: a file by its name (as the detail view)
 */
static guint
find_count (gpointer data)
{
   GimvThumbView *tv = data;
   return GIMV_IS_THUMB_VIEW (tv) ? g_list_length (tv->thumblist) : 0;
}


static gchar *
find_text (guint pos, gpointer data)
{
   GimvThumbView *tv = data;
   GimvThumb *thumb = gimv_thumb_view_get_nth_thumb (tv, pos);
   const gchar *path;

   if (!GIMV_IS_THUMB (thumb) || !thumb->info
       || !(path = gimv_image_info_get_path (thumb->info)))
      return NULL;
   return charset_to_internal (fileutil_basename (path), conf.charset_filename,
                               conf.charset_auto_detect_fn, conf.charset_filename_mode);
}


/* the file found: chosen alone and focused, as a click does; in view */
static void
find_select (guint pos, gpointer data)
{
   GimvThumbView *tv = data;
   GimvThumb *thumb = gimv_thumb_view_get_nth_thumb (tv, pos);

   if (!GIMV_IS_THUMB (thumb)) return;
   gimv_thumb_view_set_selection_all (tv, FALSE);
   gimv_thumb_view_set_selection (thumb, TRUE);
   gimv_thumb_view_set_focus (tv, thumb);
   if (!thumbalbum_thumbnail_is_whole_in_viewport (tv, thumb))
      thumbalbum_adjust (tv, thumb);
}


/* Enter: opened as Enter on it does */
static void
find_activate (guint pos, gpointer data)
{
   GimvThumbView *tv = data;
   GimvThumb *thumb = gimv_thumb_view_get_nth_thumb (tv, pos);

   if (!GIMV_IS_THUMB (thumb)) return;
   gimv_thumb_view_open_image (tv, thumb, GIMV_THUMB_VIEW_OPEN_IMAGE_AUTO);
}


static guint
find_current (gpointer data)
{
   GimvThumbView *tv = data;
   ThumbViewData *tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   gint pos = tv_data && tv_data->album ? GIMV_ZLIST (tv_data->album)->focus : -1;

   return pos >= 0 ? (guint) pos : GIMV_FIND_NONE;
}


static const GimvFindFuncs album_find_funcs = {
   find_count, find_text, find_select, find_activate, find_current,
};


/******************************************************************************
 *
 *   private functions.
 *
 ******************************************************************************/
static ThumbViewData *
thumbalbum_new (GimvThumbView *tv)
{
   ThumbViewData *tv_data;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   if (!tv_data) {
      tv_data = g_new0 (ThumbViewData, 1);
      tv_data->album = NULL;
      g_object_set_data_full (G_OBJECT (tv), THUMBALBUM_LABEL, tv_data,
                                (GDestroyNotify) g_free);
   }

   return tv_data;
}



/******************************************************************************
 *
 *   public functions.
 *
 ******************************************************************************/
static void
thumbalbum_freeze (GimvThumbView *tv)
{
   ThumbViewData *tv_data;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   g_return_if_fail (tv_data && GIMV_IS_ZALBUM (tv_data->album));

   gimv_zalbum_freeze (tv_data->album);
}


static void
thumbalbum_thaw (GimvThumbView *tv)
{
   ThumbViewData *tv_data;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   g_return_if_fail (tv_data && GIMV_IS_ZALBUM (tv_data->album));

   gimv_zalbum_thawn (tv_data->album);
}


static void
thumbalbum_append_thumb_frame (GimvThumbView *tv, GimvThumb *thumb,
                               const gchar *dest_mode)
{
   ThumbViewData *tv_data;
   const gchar *filename;
   gchar *label;
   GdkTexture *pixmap = NULL;
   GdkTexture *mask = NULL;
   gint pos;
   guint idx;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   g_return_if_fail (GIMV_IS_THUMB (thumb));

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   g_return_if_fail (tv_data);

   pos = gimv_thumb_view_get_thumb_index (tv, thumb);

   filename = fileutil_basename(gimv_image_info_get_path (thumb->info));

   if (!strcmp (dest_mode, THUMBALBUM3_LABEL)) {
      label = album_create_label_str (thumb);
   } else {
      label = gimv_image_info_get_display_name (thumb->info, filename);
   }

   idx = gimv_zalbum_insert (GIMV_ZALBUM (tv_data->album), pos, label);
   g_free (label);

   gimv_zalbum_set_cell_data (GIMV_ZALBUM (tv_data->album), idx, thumb);
   /* a name read in a charset guessed (the tooltip tells) */
   if (gimv_image_info_get_name_note (thumb->info, NULL))
      gimv_zalbum_set_italic (GIMV_ZALBUM (tv_data->album), idx, TRUE);
   gimv_zalbum_set_marked (GIMV_ZALBUM (tv_data->album), idx, thumb->bookmarked);

   thumbalbum_set_selection (tv, thumb, thumb->selected);

   if (!strcmp (THUMBALBUM2_LABEL, dest_mode)) {
      gimv_thumb_get_icon (thumb, &pixmap, &mask);
   } else {
      gimv_thumb_get_thumb (thumb, &pixmap, &mask);
   }

   if (pixmap)
      gimv_zalbum_set_pixmap (GIMV_ZALBUM (tv_data->album), idx, pixmap, mask);
}


static void
thumbalbum_update_thumbnail (GimvThumbView *tv, GimvThumb *thumb,
                             const gchar *dest_mode)
{
   ThumbViewData *tv_data;
   GdkTexture *pixmap = NULL;
   GdkTexture *mask = NULL;
   gint pos;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   g_return_if_fail (GIMV_IS_THUMB (thumb));

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   g_return_if_fail (tv_data && tv_data->album);

   pos = gimv_thumb_view_get_thumb_index (tv, thumb);
   if (pos >= 0)
      gimv_zalbum_set_marked (GIMV_ZALBUM (tv_data->album), pos, thumb->bookmarked);

   /* set thumbnail */
   if (!strcmp (THUMBALBUM2_LABEL, dest_mode)) {
      gimv_thumb_get_icon (thumb, &pixmap, &mask);
   } else {
      gimv_thumb_get_thumb (thumb, &pixmap, &mask);
   }
   if (pixmap) {
      gimv_zalbum_set_pixmap (GIMV_ZALBUM (tv_data->album), pos, pixmap, mask);
   } else if (pos >= 0) {
      /* the thumbnail was dropped (far from the visible part of a large
       * collection): drop the cell's reference too */
      gimv_zalbum_set_pixmap (GIMV_ZALBUM (tv_data->album), pos, NULL, NULL);
      gimv_zlist_draw_cell (GIMV_ZLIST (tv_data->album), pos);
   }
}


static GList *
thumbalbum_get_load_list (GimvThumbView *tv)
{
   GList *loadlist = NULL, *node;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);

   for (node = tv->thumblist; node; node = g_list_next (node)) {
      GimvThumb *thumb = node->data;
      GdkTexture *pixmap = NULL;
      GdkTexture *mask = NULL;

      if (!strcmp (THUMBALBUM2_LABEL, tv->summary_mode)) {
         gimv_thumb_get_icon (thumb, &pixmap, &mask);
      } else {
         gimv_thumb_get_thumb (thumb, &pixmap, &mask);
      }
      if (!pixmap)
         loadlist = g_list_prepend (loadlist, thumb);
   }

   return g_list_reverse (loadlist);
}


static void
thumbalbum_remove_thumbnail (GimvThumbView *tv, GimvThumb *thumb)
{
   ThumbViewData *tv_data;
   gint pos;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   g_return_if_fail (GIMV_IS_THUMB (thumb));

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   g_return_if_fail (tv_data && tv_data->album);

   /* all of them: at once (one by one, each cell is looked for from the
    * first one) */
   if (gimv_thumb_view_is_clearing (tv)) {
      if (GIMV_ZLIST (tv_data->album)->cell_count > 0)
         gimv_zlist_clear (GIMV_ZLIST (tv_data->album));
      return;
   }

   pos = gimv_thumb_view_get_thumb_index (tv, thumb);
   g_return_if_fail (pos >= 0);

   gimv_zalbum_remove (GIMV_ZALBUM (tv_data->album), pos);
}


static gboolean
thumbalbum_set_selection (GimvThumbView *tv, GimvThumb *thumb, gboolean select)
{
   ThumbViewData *tv_data;
   gint pos;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), FALSE);

   if (!tv->thumblist) return FALSE;

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   g_return_val_if_fail (tv_data && tv_data->album, FALSE);

   pos = gimv_thumb_view_get_thumb_index (tv, thumb);

   if (pos >= 0) {
      thumb->selected = select;
      if (thumb->selected)
         gimv_zlist_cell_select (GIMV_ZLIST (tv_data->album), pos);
      else
         gimv_zlist_cell_unselect (GIMV_ZLIST (tv_data->album), pos);
   }

   return TRUE;
}


static void
thumbalbum_set_focus (GimvThumbView *tv, GimvThumb *thumb)
{
   ThumbViewData *tv_data;
   gint pos;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   g_return_if_fail (tv_data && tv_data->album);

   pos = gimv_thumb_view_get_thumb_index (tv, thumb);

   if (pos < 0)
      gimv_zlist_cell_unset_focus (GIMV_ZLIST (tv_data->album));
   else
      gimv_zlist_cell_set_focus (GIMV_ZLIST (tv_data->album), pos);
}


static GimvThumb *
thumbalbum_get_focus (GimvThumbView *tv)
{
   ThumbViewData *tv_data;
   gint pos;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   g_return_val_if_fail (tv_data && tv_data->album, NULL);

   pos = GIMV_ZLIST (tv_data->album)->focus;
   if (pos < 0) return NULL;

   return gimv_thumb_view_get_nth_thumb (tv, pos);
}


static gboolean
thumbalbum_thumbnail_is_whole_in_viewport (GimvThumbView *tv, GimvThumb *thumb)
{
   ThumbViewData *tv_data;
   gint index;
   GdkRectangle area, cell_area, inter;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), FALSE);

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   g_return_val_if_fail (tv_data, FALSE);

   index = gimv_thumb_view_get_thumb_index (tv, thumb);
   gtkutil_get_widget_area (tv_data->album, &area);
   if (!gimv_zlist_get_cell_area (GIMV_ZLIST (tv_data->album), index, &cell_area))
      return FALSE;
   return gdk_rectangle_intersect (&area, &cell_area, &inter)
      && inter.width == cell_area.width && inter.height == cell_area.height;
}


static gboolean
thumbalbum_thumbnail_is_in_viewport (GimvThumbView *tv, GimvThumb *thumb)
{
   ThumbViewData *tv_data;
   gint index;
   gboolean success;
   GdkRectangle area, cell_area, intersect_area;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), FALSE);

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   g_return_val_if_fail (tv_data, FALSE);

   index = gimv_thumb_view_get_thumb_index (tv, thumb);

   /* widget area */
   gtkutil_get_widget_area (tv_data->album, &area);

   /* cell area */
   success = gimv_zlist_get_cell_area (GIMV_ZLIST (tv_data->album), index, &cell_area);
   g_return_val_if_fail (success, FALSE);

   /* intersect? */
   if (gdk_rectangle_intersect (&area, &cell_area, &intersect_area))
      return TRUE;
   else
      return FALSE;
}


static void
thumbalbum_adjust (GimvThumbView *tv, GimvThumb *thumb)
{
   ThumbViewData *tv_data;
   GList *node;
   gint pos;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   node = g_list_find (gimv_thumb_view_get_list(), tv);
   if (!node) return;

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   g_return_if_fail (tv_data);

   pos = gimv_thumb_view_get_thumb_index (tv, thumb);

   gimv_zlist_moveto (GIMV_ZLIST (tv_data->album), pos);

   return;
}



/* GTK4 port: subject and comment of the thumbnail under the pointer */
static gboolean
cb_album_query_tooltip (GtkWidget *widget, gint x, gint y, gboolean keyboard,
                        GtkTooltip *tooltip, GimvThumbView *tv)
{
   GimvThumb *thumb;
   gchar *subject = NULL, *note = NULL;
   GString *text;
   gint idx;

   if (keyboard || !GIMV_IS_THUMB_VIEW (tv)) return FALSE;

   idx = gimv_zlist_cell_index_from_xy (GIMV_ZLIST (widget), x, y);
   if (idx < 0) return FALSE;
   thumb = gimv_thumb_view_get_nth_thumb (tv, idx);
   if (!GIMV_IS_THUMB (thumb) || !thumb->info) return FALSE;

   text = g_string_new (NULL);

   /* the bookmark (the note) first */
   {
      gchar *bookmark = gimv_bookmark_tooltip (gimv_image_info_get_path (thumb->info));
      if (bookmark) {
         g_string_append (text, bookmark);
         g_free (bookmark);
      }
   }

   /* a name not in UTF-8: how it was read */
   {
      gchar *note = NULL;
      gimv_image_info_get_name_note (thumb->info, &note);
      if (note) {
         if (text->len) g_string_append (text, "\n\n");
         g_string_append (text, note);
         g_free (note);
      }
   }

   /* a collection has files from many folders: the full path first */
   if (tv->mode == GIMV_THUMB_VIEW_MODE_COLLECTION) {
      const gchar *file = gimv_image_info_get_path (thumb->info);
      if (file) {
         gchar *internal;
         if (text->len) g_string_append_c (text, '\n');
         internal = charset_to_internal (file, conf.charset_filename,
                                                conf.charset_auto_detect_fn,
                                                conf.charset_filename_mode);
         g_string_append (text, internal);
         g_free (internal);
      }
   }

   if (!gimv_comment_get_summary (thumb->info, &subject, &note)
       || (!subject && !note))
   {
      gboolean any = text->len > 0;
      if (any) gtk_tooltip_set_text (tooltip, text->str);
      g_string_free (text, TRUE);
      return any;
   }

   if (text->len) g_string_append (text, "\n\n");
   if (subject)
      g_string_append (text, subject);
   if (note) {
      gchar *body = g_strstrip (note);
      if (g_utf8_strlen (body, -1) > 1000)
         *g_utf8_offset_to_pointer (body, 1000) = '\0';
      if (subject) g_string_append (text, "\n\n");
      g_string_append (text, body);
   }
   gtk_tooltip_set_text (tooltip, text->str);

   g_string_free (text, TRUE);
   g_free (subject);
   g_free (note);

   return TRUE;
}


static GtkWidget *
thumbalbum_create (GimvThumbView *tv, const gchar *dest_mode)
{
   ThumbViewData *tv_data;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);

   tv_data = g_object_get_data (G_OBJECT (tv), THUMBALBUM_LABEL);
   if (!tv_data) {
      tv_data = thumbalbum_new (tv);
      g_return_val_if_fail (tv_data, NULL);
   }

   /* create zalbum widget */
   tv_data->album = gimv_zalbum_new ();

   /* GTK4 port: the comment of a thumbnail as its tooltip */
   gtk_widget_set_has_tooltip (tv_data->album, TRUE);
   g_signal_connect (tv_data->album, "query-tooltip",
                     G_CALLBACK (cb_album_query_tooltip), tv);

   if (!strcmp (THUMBALBUM2_LABEL, dest_mode)) {
      gtk_widget_set_name (tv_data->album, "List2IconMode");
      gimv_zlist_set_to_horizontal (GIMV_ZLIST (tv_data->album));
      gimv_zalbum_set_label_position (GIMV_ZALBUM (tv_data->album),
                                      GIMV_ZALBUM_CELL_LABEL_RIGHT);
      gimv_zalbum_set_min_pixmap_size (GIMV_ZALBUM (tv_data->album),
                                       ICON_SIZE, ICON_SIZE);
   } else if (!strcmp (THUMBALBUM3_LABEL, dest_mode)) {
      gtk_widget_set_name (tv_data->album, "List2ThumbMode");
      album_create_title_idx_list  ();
      gimv_zlist_set_to_horizontal (GIMV_ZLIST (tv_data->album));
      gimv_zalbum_set_label_position (GIMV_ZALBUM (tv_data->album),
                                      GIMV_ZALBUM_CELL_LABEL_RIGHT);
      gimv_zalbum_set_min_pixmap_size (GIMV_ZALBUM (tv_data->album),
                                       tv->thumb_size,
                                       tv->thumb_size);
   } else {
      gtk_widget_set_name (tv_data->album, "Thumbnail2Mode");
      gimv_zalbum_set_min_pixmap_size (GIMV_ZALBUM (tv_data->album),
                                       tv->thumb_size,
                                       tv->thumb_size);
   }

   gimv_scrolled_set_auto_scroll (GIMV_SCROLLED (tv_data->album),
                                  GIMV_SCROLLED_AUTO_SCROLL_BOTH
                                  | GIMV_SCROLLED_AUTO_SCROLL_DND
                                  | GIMV_SCROLLED_AUTO_SCROLL_MOTION);

   gimv_scrolled_set_h_auto_scroll_resolution (GIMV_SCROLLED (tv_data->album),
                                               20, 10);
   gimv_scrolled_set_v_auto_scroll_resolution (GIMV_SCROLLED (tv_data->album),
                                               20, 10);

   gimv_zlist_set_selection_mode (GIMV_ZLIST (tv_data->album),
                                  GTK_SELECTION_MULTIPLE);   /* was GTK_SELECTION_EXTENDED */

   if (!strcmp (THUMBALBUM_LABEL, dest_mode)) {
      gimv_zlist_set_cell_padding (GIMV_ZLIST (tv_data->album),
                                   conf.thumbalbum_col_space,
                                   conf.thumbalbum_row_space);
   } else {
      gimv_zlist_set_cell_padding (GIMV_ZLIST (tv_data->album), 5, 5);
   }

   gtk_widget_set_visible (tv_data->album, TRUE);

   gimv_event_connect_after (GTK_WIDGET (tv_data->album), GIMV_EVENT_BUTTON_PRESS, G_CALLBACK (cb_album_button_press), tv);
   gimv_event_connect_after (GTK_WIDGET (tv_data->album), GIMV_EVENT_BUTTON_RELEASE, G_CALLBACK (cb_album_button_release), tv);
   gimv_event_connect (GTK_WIDGET (tv_data->album), GIMV_EVENT_SCROLL, G_CALLBACK (cb_album_scroll), tv);
   gimv_event_connect_after (GTK_WIDGET (tv_data->album), GIMV_EVENT_KEY_PRESS, G_CALLBACK (cb_album_key_press), tv);

   /* Ctrl+F: a file by its name (before the window's [File | Open...]) */
   gimv_find_popover_attach (tv_data->album, NULL, &album_find_funcs, tv);

   g_signal_connect_after (G_OBJECT (tv_data->album), "cell_select",
                             G_CALLBACK (cb_select_cell), tv);
   g_signal_connect_after (G_OBJECT (tv_data->album), "cell_unselect",
                             G_CALLBACK (cb_unselect_cell), tv);

   /* Drag and Drop */
   dnd_src_set  (tv_data->album, dnd_types_uri, dnd_types_uri_num);
   dnd_dest_set (tv_data->album, dnd_types_uri, dnd_types_uri_num);
   g_object_set_data (G_OBJECT (tv_data->album), "gimv-tab", tv);

   gimv_dnd_connect (GTK_WIDGET (tv_data->album), GIMV_DND_DRAG_BEGIN, G_CALLBACK (gimv_thumb_view_drag_begin_cb), tv);
   gimv_dnd_connect (GTK_WIDGET (tv_data->album), GIMV_DND_DRAG_DATA_GET, G_CALLBACK (gimv_thumb_view_drag_data_get_cb), tv);
   gimv_dnd_connect (GTK_WIDGET (tv_data->album), GIMV_DND_DRAG_DATA_RECEIVED, G_CALLBACK (gimv_thumb_view_drag_data_received_cb), tv);
   gimv_dnd_connect (GTK_WIDGET (tv_data->album), GIMV_DND_DRAG_DATA_DELETE, G_CALLBACK (gimv_thumb_view_drag_data_delete_cb), tv);
   gimv_dnd_connect (GTK_WIDGET (tv_data->album), GIMV_DND_DRAG_END, G_CALLBACK (gimv_thumb_view_drag_end_cb), tv);

   /* append thumbnail frames */
   if (tv->thumblist) {
      GList *node;

      for (node = tv->thumblist; node; node = g_list_next (node))
         thumbalbum_append_thumb_frame (tv, node->data, dest_mode);

      gimv_zlist_cell_set_focus (GIMV_ZLIST (tv_data->album), 0);
   }

   return tv_data->album;
}





#define DEFAULT_DATA_ORDER "Name,Size,Time"
static gboolean show_data_title = FALSE;
static const gchar *data_order = DEFAULT_DATA_ORDER;
static gchar *
label_filename (GimvThumb *thumb)
{
   const gchar *filename;
   gchar *tmpstr;
   gchar buf[BUF_SIZE];

   g_return_val_if_fail (GIMV_IS_THUMB (thumb), NULL);

   filename = fileutil_basename(gimv_image_info_get_path (thumb->info));

   tmpstr = gimv_image_info_get_display_name (thumb->info, filename);

   if (show_data_title)
      g_snprintf (buf, BUF_SIZE, _("Name: %s"), tmpstr);
   else
      return tmpstr;

   g_free (tmpstr);

   return g_strdup (buf);
}


static gchar *
label_size (GimvThumb *thumb)
{
   gchar *size_str, buf[BUF_SIZE];

   g_return_val_if_fail (GIMV_IS_THUMB (thumb), NULL);
   /* not read yet (a folder listed in a thread) */
   if (GIMV_IMAGE_INFO_STAT_LATER (thumb->info)) return g_strdup ("");

   size_str = fileutil_size2str (thumb->info->st.st_size, FALSE);
   if (show_data_title)
      g_snprintf (buf, BUF_SIZE, _("Size: %s bytes"), size_str);
   else
      g_snprintf (buf, BUF_SIZE, _("%s bytes"), size_str);
   g_free (size_str);

   return g_strdup (buf);
}


static gchar *
label_mtime (GimvThumb *thumb)
{
   gchar *time_str, *str;

   g_return_val_if_fail (GIMV_IS_THUMB (thumb), NULL);
   /* not read yet (a folder listed in a thread) */
   if (GIMV_IMAGE_INFO_STAT_LATER (thumb->info)) return g_strdup ("");

   time_str = fileutil_time2str (thumb->info->st.st_mtime);
   if (show_data_title)
      str = g_strconcat (_("Time: "), time_str, NULL);
   else
      return time_str;
   g_free (time_str);

   return str;
}


static gchar *
label_image_type (GimvThumb *thumb)
{
   gchar buf[BUF_SIZE];
   const gchar *filename;

   g_return_val_if_fail (GIMV_IS_THUMB (thumb), NULL);

   filename = gimv_image_info_get_path (thumb->info);
   if (show_data_title)
      g_snprintf (buf, BUF_SIZE, _("Type: %s"),
                  gimv_image_detect_type_by_ext (filename));
   else
      return g_strdup (gimv_image_detect_type_by_ext (filename));

   return g_strdup (buf);
}
typedef gchar *(*AlbumDataStr) (GimvThumb *thumb);
typedef struct _AlbumDisplayData
{
   gchar             *title;
   AlbumDataStr    func;
} AlbumDisplayData;
static const gchar *config_order_string = NULL;
static GList *album_title_idx_list      = NULL;
static gint   album_title_idx_list_num  = 0;
static AlbumDisplayData album_display_data [] =
{
   {N_("Name"),  label_filename},
   {N_("Size"),  label_size},
   {N_("Time"),  label_mtime},
   {N_("Type"),  label_image_type},
};
static gint album_display_data_num
= sizeof (album_display_data) / sizeof (AlbumDisplayData);
gchar *
album_create_label_str (GimvThumb *thumb)
{
   GList *node;
   gchar *label;

   g_return_val_if_fail (GIMV_IS_THUMB (thumb), NULL);

   /* create icon label string */
   node = album_title_idx_list;
   label = NULL;
   while (node) {
      gchar *tmpstr, *oldstr;
      gint idx = GPOINTER_TO_INT (node->data);

      if (!label) {
         label = album_display_data[idx].func (thumb);
      } else {
         tmpstr = album_display_data[idx].func (thumb);
         oldstr = label;
         label = g_strconcat (label, "\n", tmpstr, NULL);
         g_free (tmpstr);
         g_free (oldstr);
      }

      node = g_list_next (node);
   }

   return label;
}
static gint
album_get_title_idx (const gchar *title)
{
   gint i;

   g_return_val_if_fail (title, -1);

   for (i = 0; i < album_display_data_num; i++) {
      if (!album_display_data[i].title) continue;
      if (!strcmp (album_display_data[i].title, title))
         return i;
   }

   return -1;
}
void
album_create_title_idx_list (void)
{
   gchar **titles;
   gint i = 0;

   if (!data_order) {
      config_order_string = NULL;
      if (album_title_idx_list)
         g_list_free (album_title_idx_list);
      album_title_idx_list_num = 0;
      return;
   }

   if (data_order == config_order_string) return;

   if (album_title_idx_list) g_list_free (album_title_idx_list);
   album_title_idx_list = NULL;

   titles = g_strsplit (data_order, ",", -1);

   g_return_if_fail (titles);

   album_title_idx_list_num = 0;
   config_order_string = data_order;

   while (titles[i]) {
      gint idx;
      idx = album_get_title_idx (titles[i]);
      if (idx >= 0) {
         album_title_idx_list = g_list_append (album_title_idx_list,
                                               GINT_TO_POINTER (idx));
         album_title_idx_list_num++;
      }
      i++;
   }

   g_strfreev (titles);
}
