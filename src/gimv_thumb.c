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
 * $Id: gimv_thumb.c,v 1.7 2004/04/08 14:11:28 makeinu Exp $
 */

#include <stdlib.h>
#include <string.h>

#include "gimageview.h"
#include "gimv_bookmark.h"
#include "gimv_bookmark_edit.h"
#include "fileload.h"
#include "fileutil.h"
#include "fr-archive.h"
#include "gfileutil.h"
#include "gimv_comment.h"
#include "gimv_icon_stock.h"
#include "gimv_image.h"
#include "gimv_image_info.h"
#include "gimv_image_loader.h"
#include "gimv_thumb_async.h"
#include "prefs.h"
#include "gimv_thumb.h"
#include "gimv_orient.h"
#include "gimv_thumb_cache.h"
#include "gimv_thumb_view.h"
#include "gimv_tiff_pages.h"
#ifdef ENABLE_EXIF
#  include "gimv_exif.h"
#endif

#include <pango/pangocairo.h>


static void gimv_thumb_destroy    (GimvObject *obj);


static GimvObjectClass *parent_class = NULL;
static GHashTable *loader_table = NULL;


/* private functions */
static void       store_thumbnail                (GimvImage      *image,
                                                  gint            thumbsize,
                                                  GdkTexture     **pixmap,
                                                  GdkTexture     **mask,
                                                  gint           *width,
                                                  gint           *height);
static void       create_thumbnail               (GimvThumb      *thumb,
                                                  gint            thumbsize,
                                                  gchar          *cache_type,
                                                  gboolean        save_cache);
static void       load_thumbnail_cache           (GimvThumb      *thumb,
                                                  gint            thumbsize);


static GHashTable *cache_type_labels;
static gchar *config_cache_read_string = NULL;
static GList *cache_read_list = NULL;


G_DEFINE_TYPE (GimvThumb, gimv_thumb, GIMV_TYPE_OBJECT)


static void
gimv_thumb_class_init (GimvThumbClass *klass)
{
   GimvObjectClass *object_class;

   object_class = (GimvObjectClass *) klass;
   parent_class = gimv_thumb_parent_class;

   object_class->destroy  = gimv_thumb_destroy;
}


static void
gimv_thumb_init (GimvThumb *thumb)
{
   thumb->info           = NULL;

   thumb->thumbnail      = NULL;
   thumb->thumbnail_mask = NULL;
   thumb->icon           = NULL;
   thumb->icon_mask      = NULL;
   thumb->thumb_width    = -1;
   thumb->thumb_height   = -1;
   thumb->cache_type     = NULL;

   /* will be removed! */
   thumb->selected   = FALSE;

   /* like gtk_object_ref () + gtk_object_sink () of GTK2 */
   g_object_ref_sink (G_OBJECT (thumb));
}


static void
gimv_thumb_destroy (GimvObject *object)
{
   GimvThumb *thumb;

   g_return_if_fail (GIMV_IS_THUMB(object));

   thumb = GIMV_THUMB(object);

   /* free thumbnail */
   if (thumb->thumbnail) {
      g_object_unref (thumb->thumbnail);
      thumb->thumbnail = NULL;
   }
   if (thumb->thumbnail_mask) {
      g_object_unref (thumb->thumbnail_mask);
      thumb->thumbnail_mask = NULL;
   }
   if (thumb->icon) {
      g_object_unref (thumb->icon);
      thumb->icon = NULL;
   }
   if (thumb->icon_mask) {
      g_object_unref (thumb->icon_mask);
      thumb->icon_mask = NULL;
   }

   if (thumb->info) {
      gimv_image_info_unref (thumb->info);
      thumb->info = NULL;
   }

   if (GIMV_OBJECT_CLASS (parent_class)->destroy)
      (*GIMV_OBJECT_CLASS (parent_class)->destroy) (object);
}


/******************************************************************************
 *
 *   Private Functions.
 *
 ******************************************************************************/
static void
store_thumbnail (GimvImage *image, gint thumbsize,
                 GdkTexture **pixmap, GdkTexture **mask,
                 gint *width_ret, gint *height_ret)
{
   gfloat scale;
   gint width = 0, height = 0;

   if (!image || !thumbsize) return;
   g_return_if_fail (pixmap && mask);

   if (width_ret)  *width_ret = -1;
   if (height_ret) *height_ret = -1;

   if (gimv_image_width (image) >= gimv_image_height (image)) {
      scale = (gfloat) thumbsize / (gfloat) gimv_image_width (image);
      width = thumbsize;
      height = gimv_image_height (image) * scale;
   } else {
      scale = (gfloat) thumbsize / (gfloat) gimv_image_height (image);
      width = gimv_image_width (image) * scale;
      height = thumbsize;
   }

   if (width > 0 && height > 0) {
      gimv_image_scale_get_pixmap (image, width, height, pixmap, mask);
      if (width_ret)  *width_ret = width;
      if (height_ret) *height_ret = height;
   }
}


static void
thumbnail_apply_cache_read_prefs (void)
{
   gchar **labels;
   gint i;

   if (cache_read_list) {
      g_list_foreach (cache_read_list, (GFunc)g_free, NULL);
      g_list_free (cache_read_list);
      cache_read_list = NULL;
   }

   config_cache_read_string = conf.cache_read_list;
   if (!conf.cache_read_list) return;

   labels = g_strsplit (conf.cache_read_list, ",", -1);

   for (i = 0; labels[i]; i++) {
      cache_read_list = g_list_append (cache_read_list, g_strdup (labels[i]));
   }

   g_strfreev (labels);
}


static void
cb_loader_progress_update (GimvImageLoader *loader, GimvThumb *thumb)
{
   GimvThumbView *tv;

   gimv_flush_events ();

   /* FIXME!! */
   if (!GIMV_IS_THUMB(thumb)) return;
   tv = gimv_thumb_get_parent_thumbview (thumb);
   if (tv && tv->progress && tv->progress->status >= CANCEL)
   {
      gimv_thumb_load_stop (thumb);
   }
}



/******************************************************************************
 *
 *   the mark of an archive (its cover is an image of it: told from an image)
 *
 ******************************************************************************/
/* two sheets, one over the other, at x, y (the size of a sheet w x h) */
static void
draw_sheets (cairo_t *cr, gdouble x, gdouble y, gdouble w, gdouble h, gdouble line)
{
   gint i;

   cairo_set_line_width (cr, line);
   for (i = 1; i >= 0; i--) {
      gdouble d = i * w * 0.3;
      cairo_rectangle (cr, x + d + line / 2, y + line / 2 + w * 0.3 - d,
                       w - line, h - line);
      cairo_set_source_rgb (cr, 1, 1, 1);
      cairo_fill_preserve (cr);
      cairo_set_source_rgb (cr, 0.2, 0.2, 0.2);
      cairo_stroke (cr);
   }
}


/* the texture with the mark drawn on it; text: the pages, or NULL */
static GdkTexture *
texture_marked (GdkTexture *texture, const gchar *text, gboolean small)
{
   gint w = gdk_texture_get_width (texture), h = gdk_texture_get_height (texture);
   cairo_surface_t *surface;
   cairo_t *cr;
   GBytes *bytes;
   GdkTexture *marked;
   gsize stride;

   if (w < 8 || h < 8) return NULL;
   surface = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, w, h);
   gdk_texture_download (texture, cairo_image_surface_get_data (surface),
                         cairo_image_surface_get_stride (surface));
   cairo_surface_mark_dirty (surface);
   cr = cairo_create (surface);

   if (small) {
      /* the icon of a list: the sheets only, in its corner */
      gdouble s = MIN (w, h) * 0.5;
      draw_sheets (cr, w - s * 1.3, h - s * 1.3, s, s, 1);
   } else {
      gdouble pad = MAX (2, MIN (w, h) / 32.0);
      gdouble sheet = MAX (8, MIN (w, h) / 7.0);
      gdouble tw = 0, th = sheet * 1.3, bw, bh, bx, by;
      PangoLayout *layout = NULL;

      if (text) {
         PangoFontDescription *font = pango_font_description_from_string ("Sans Bold");
         PangoRectangle ink, logical;

         pango_font_description_set_absolute_size (font, sheet * 1.1 * PANGO_SCALE);
         layout = pango_cairo_create_layout (cr);
         pango_layout_set_font_description (layout, font);
         pango_layout_set_text (layout, text, -1);
         pango_layout_get_pixel_extents (layout, &ink, &logical);
         tw = logical.width + pad;
         th = MAX (th, logical.height);
         pango_font_description_free (font);
      }
      bw = pad * 2 + sheet * 1.3 + tw;
      bh = pad * 2 + th;
      if (bw > w) bw = w;
      bx = w - bw - pad;
      by = h - bh - pad;
      if (bx < 0) bx = 0;
      if (by < 0) by = 0;

      /* a dark plate, rounded */
      cairo_new_sub_path (cr);
      cairo_arc (cr, bx + bw - pad, by + pad, pad, -G_PI / 2, 0);
      cairo_arc (cr, bx + bw - pad, by + bh - pad, pad, 0, G_PI / 2);
      cairo_arc (cr, bx + pad, by + bh - pad, pad, G_PI / 2, G_PI);
      cairo_arc (cr, bx + pad, by + pad, pad, G_PI, G_PI * 1.5);
      cairo_close_path (cr);
      cairo_set_source_rgba (cr, 0, 0, 0, 0.7);
      cairo_fill (cr);

      draw_sheets (cr, bx + pad, by + (bh - sheet * 1.3) / 2, sheet, sheet, 1);
      if (layout) {
         PangoRectangle logical;
         pango_layout_get_pixel_extents (layout, NULL, &logical);
         cairo_set_source_rgb (cr, 1, 1, 1);
         cairo_move_to (cr, bx + pad * 2 + sheet * 1.3, by + (bh - logical.height) / 2);
         pango_cairo_show_layout (cr, layout);
         g_object_unref (layout);
      }
   }

   cairo_destroy (cr);
   cairo_surface_flush (surface);
   stride = cairo_image_surface_get_stride (surface);
   bytes = g_bytes_new (cairo_image_surface_get_data (surface), stride * h);
   marked = gdk_memory_texture_new (w, h, GDK_MEMORY_DEFAULT, bytes, stride);
   g_bytes_unref (bytes);
   cairo_surface_destroy (surface);
   return marked;
}


/* the cover of an archive marked so (a TIFF file of pages: their number) */
static void
mark_archive (GimvThumb *thumb)
{
   const gchar *path = gimv_image_info_get_path (thumb->info);
   guint pages = gimv_tiff_pages_number (path);
   gchar *text = NULL;
   GdkTexture *marked;

   if (pages)
      /* TRANSLATORS: the pages of a TIFF file, on its thumbnail (small) */
      text = g_strdup_printf (_("%up"), pages);

   if (thumb->thumbnail && (marked = texture_marked (thumb->thumbnail, text, FALSE))) {
      g_object_unref (thumb->thumbnail);
      thumb->thumbnail = marked;
   }
   if (thumb->icon && (marked = texture_marked (thumb->icon, NULL, TRUE))) {
      g_object_unref (thumb->icon);
      thumb->icon = marked;
   }
   g_free (text);
}


static GimvImage *image_for_display (GimvImage *image, GimvImageInfo *info);

static void
create_thumbnail (GimvThumb *thumb, gint thumbsize,
                  gchar *cache_type, gboolean save_cache)
{
   GimvImageInfo *info;
   GimvImage *imdisp = NULL;
   gboolean has_cache = FALSE;
   gchar *filename;

   g_return_if_fail (GIMV_IS_THUMB (thumb));
   g_return_if_fail (thumb->info);

   info = thumb->info;

   /* get filename */
   filename = gimv_image_info_get_path_with_archive (info);

   /* load cache if cache type is specified */
   if (cache_type && !save_cache) {
      GimvImage *imcache = NULL;
      gchar *cache_path;
      struct stat cache_st;

      cache_path = gimv_thumb_cache_get_path (filename, cache_type);
      if (!cache_path) goto ERROR;
      if (stat (cache_path, &cache_st)
          || (info->st.st_mtime > cache_st.st_mtime))
      {
         g_free (cache_path);
         goto ERROR;
      }
      g_free (cache_path);

      imcache = gimv_thumb_cache_load (filename, cache_type, info);
      if (imcache) {
         has_cache = TRUE;
         imdisp = imcache;
      }

   /* load original image */
   } else {
      GimvImageLoader *loader;
      GimvImage *image = NULL, *imcache = NULL;

      if (!loader_table)
         loader_table = g_hash_table_new (g_direct_hash, g_direct_equal);

      /* load image */
      loader = gimv_image_loader_new_with_image_info (info);
      if (loader) {
         g_hash_table_insert (loader_table, thumb, loader);

         g_signal_connect (G_OBJECT (loader), "progress_update",
                             G_CALLBACK (cb_loader_progress_update),
                             thumb);
         gimv_image_loader_set_load_type (loader,
                                          GIMV_IMAGE_LOADER_LOAD_THUMBNAIL);
         gimv_image_loader_set_size_request (loader, thumbsize, thumbsize,
                                             TRUE);
         gimv_image_loader_set_as_animation (loader, FALSE);
         gimv_image_loader_load (loader);
         image = gimv_image_loader_get_image (loader);
         if (image)
            gimv_image_ref (image);
         gimv_image_loader_unref (loader);

         g_hash_table_remove (loader_table, thumb);
      }
      /* turned as it is meant to be seen (EXIF) */
      if (image && !gimv_image_info_is_in_archive (info))
         gimv_thumb_image_orient (image, filename);

      /* write cache to disk */
      if (image && save_cache && cache_type
          && (!gimv_image_info_is_in_archive (info)
              || !strcmp (cache_type, "GImageView")))
      {
         imcache = gimv_thumb_cache_save (filename, cache_type,
                                          image, info);
      }

      if (imcache) {
         has_cache = TRUE;
         imdisp = imcache;
         gimv_image_unref (image);
         image = NULL;
      } else {
         imdisp = image;
      }
   }

   /* get GdkPixbuf from GimvImage (turned as the user turned the image) */
   if (imdisp) {
      GimvImage *shown = image_for_display (imdisp, info);
      gimv_image_unref (imdisp);
      imdisp = shown;
      /* resize to display thumbnail size */
      store_thumbnail (imdisp, thumbsize,
                       &thumb->thumbnail,
                       &thumb->thumbnail_mask,
                       &thumb->thumb_width,
                       &thumb->thumb_height);
      store_thumbnail (imdisp, ICON_SIZE,
                       &thumb->icon,
                       &thumb->icon_mask,
                       NULL,
                       NULL);
      if (gimv_image_info_is_archive (info))
         mark_archive (thumb);

      gimv_image_unref  (imdisp);
      imdisp = NULL;
   }

   /* store cache type label */
   if (thumb->thumbnail && has_cache && cache_type) {
      gchar *label;

      if (!cache_type_labels)
         cache_type_labels = g_hash_table_new (g_str_hash, g_str_equal);
      label = g_hash_table_lookup (cache_type_labels, cache_type);
      if (!label) {
         label = g_strdup (cache_type);
         g_hash_table_insert (cache_type_labels, label, label);
      }
      thumb->cache_type = label;
   }

ERROR:
   g_free (filename);
}


static void
load_thumbnail_cache (GimvThumb *thumb, gint thumbsize)
{
   GList *node;

   g_return_if_fail (GIMV_IS_THUMB (thumb));

   if (!cache_read_list || config_cache_read_string != conf.cache_read_list)
      thumbnail_apply_cache_read_prefs ();

   for (node = cache_read_list; node; node = g_list_next (node)) {
      gchar *cache_type = node->data;
      create_thumbnail (thumb, thumbsize, cache_type, FALSE);
      if (thumb->thumbnail) return;
   }
}


/******************************************************************************
 *
 *   The orientation of the image (EXIF): thumbnails are made turned as the
 *   image is meant to be seen, and kept so (as the other programs keep them
 *   in ~/.cache/thumbnails).
 *
 ******************************************************************************/
gint
gimv_thumb_file_orientation (const gchar *filename)
{
#ifdef ENABLE_EXIF
   return gimv_exif_orientation (filename);
#else
   return 1;
#endif
}


GdkPixbuf *
gimv_thumb_pixbuf_orient (GdkPixbuf *pixbuf, gint orientation)
{
   GdkPixbuf *turned;
   const gchar *opt;

   g_return_val_if_fail (GDK_IS_PIXBUF (pixbuf), NULL);

   /* set by the loader of gdk-pixbuf: that one */
   if ((opt = gdk_pixbuf_get_option (pixbuf, "orientation")))
      orientation = atoi (opt);
   if (orientation <= 1 || orientation > 8)
      return g_object_ref (pixbuf);
   turned = gimv_orient_pixbuf_turn (pixbuf, orientation);
   return turned ? turned : g_object_ref (pixbuf);
}


/* the turning the user gave the image in the image window (remembered in
 * the comment file) after the EXIF one the thumbnails have: 1 for none */
static gint
user_turn (GimvImageInfo *info)
{
   gint rotate = 0, exif;
   gboolean flip;
   gchar *path;

   if (!conf.imgview_remember_rotation || !info || gimv_image_info_is_in_archive (info)
       || gimv_image_info_is_movie (info) || gimv_image_info_is_audio (info))
      return 1;
   if (gimv_comment_get_rotation (info, &rotate)) {
      flip = gimv_comment_get_flip (info);
   } else if (gimv_comment_get_flip (info)) {
      rotate = 0;
      flip = TRUE;
   } else {
      return 1;
   }
   path = gimv_image_info_get_path (info) ? g_strdup (gimv_image_info_get_path (info)) : NULL;
   exif = gimv_thumb_file_orientation (path);
   g_free (path);
   /* undo the EXIF one, then the user's */
   return gimv_orient_user_turn (exif, rotate, flip);
}


/* the image of the thumbnail as shown: turned by the user's turning */
static GimvImage *
image_for_display (GimvImage *image, GimvImageInfo *info)
{
   GimvImage *shown;
   GdkPixbuf *turned;
   gint o;

   if (!image || !GDK_IS_PIXBUF (image->image) || (o = user_turn (info)) == 1)
      return image ? gimv_image_ref (image) : NULL;
   turned = gimv_orient_pixbuf_turn (image->image, o);
   if (!turned) return gimv_image_ref (image);
   shown = gimv_image_new ();
   shown->image = turned;
   return shown;
}


void
gimv_thumb_image_orient (GimvImage *image, const gchar *filename)
{
   GdkPixbuf *pixbuf, *turned;

   if (!image || !GDK_IS_PIXBUF (image->image)) return;
   pixbuf = image->image;
   turned = gimv_thumb_pixbuf_orient (pixbuf,
                                      gdk_pixbuf_get_option (pixbuf, "orientation")
                                      ? 1 : gimv_thumb_file_orientation (filename));
   if (turned && turned != pixbuf) {
      image->image = turned;
      g_object_unref (pixbuf);
   } else if (turned) {
      g_object_unref (turned);
   }
}


/******************************************************************************
 *
 *   Public Functions.
 *
 ******************************************************************************/
GimvThumb *
gimv_thumb_new (GimvImageInfo *info)
{
   GimvThumb *thumb
      = GIMV_THUMB (g_object_new (GIMV_TYPE_THUMB, NULL));

   thumb->info = gimv_image_info_ref (info);
   thumb->bookmarked = gimv_bookmark_has_info (info);

   return thumb;
}


/* drop the thumbnail and the icon (they are made again by gimv_thumb_load) */
void
gimv_thumb_unload (GimvThumb *thumb)
{
   g_return_if_fail (GIMV_IS_THUMB (thumb));

   g_clear_object (&thumb->thumbnail);
   g_clear_object (&thumb->thumbnail_mask);
   g_clear_object (&thumb->icon);
   g_clear_object (&thumb->icon_mask);
}


gboolean
gimv_thumb_is_loaded (GimvThumb *thumb)
{
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), FALSE);
   return thumb->thumbnail || thumb->icon;
}


gboolean
gimv_thumb_set_image (GimvThumb *thumb, gint thumb_size, GimvImage *image,
                      gint orig_width, gint orig_height)
{
   GimvImageInfo *info;
   GimvImage *imcache = NULL, *imdisp;
   gchar *filename;

   g_return_val_if_fail (GIMV_IS_THUMB (thumb) && thumb->info && image, FALSE);
   info = thumb->info;

   /* the size the loader would have set */
   if (orig_width > 0 && orig_height > 0 && !GIMV_IMAGE_INFO_IS_SYNCED (info)) {
      gimv_image_info_set_size (info, orig_width, orig_height);
      gimv_image_info_set_flags (info, GIMV_IMAGE_INFO_SYNCED_FLAG);
   }

   filename = gimv_image_info_get_path_with_archive (info);
   if (!gimv_thumb_cache_write_disabled () && conf.cache_write_type)
      imcache = gimv_thumb_cache_save (filename, conf.cache_write_type, image, info);
   g_free (filename);
   /* turned as the user turned the image */
   imdisp = image_for_display (imcache ? imcache : image, info);

   g_clear_object (&thumb->thumbnail);
   g_clear_object (&thumb->thumbnail_mask);
   g_clear_object (&thumb->icon);
   g_clear_object (&thumb->icon_mask);
   store_thumbnail (imdisp, thumb_size, &thumb->thumbnail, &thumb->thumbnail_mask,
                    &thumb->thumb_width, &thumb->thumb_height);
   store_thumbnail (imdisp, ICON_SIZE, &thumb->icon, &thumb->icon_mask, NULL, NULL);
   if (gimv_image_info_is_archive (info))
      mark_archive (thumb);

   if (thumb->thumbnail && imcache) {
      gchar *label;
      if (!cache_type_labels)
         cache_type_labels = g_hash_table_new (g_str_hash, g_str_equal);
      label = g_hash_table_lookup (cache_type_labels, conf.cache_write_type);
      if (!label) {
         label = g_strdup (conf.cache_write_type);
         g_hash_table_insert (cache_type_labels, label, label);
      }
      thumb->cache_type = label;
   }
   if (imcache) gimv_image_unref (imcache);
   gimv_image_unref (imdisp);
   return thumb->thumbnail != NULL;
}


/******************************************************************************
 *   the icons of a folder, an archive: the icon theme's, drawn at the size
 *   shown (the XPM icons of old only when the theme has none)
 ******************************************************************************/

static GdkTexture *
theme_icon_load (const gchar *name, gint size)
{
   static GHashTable *loaded = NULL;
   GdkDisplay *display = gdk_display_get_default ();
   GtkIconTheme *theme;
   GtkIconPaintable *paintable;
   GFile *file;
   GdkPixbuf *pixbuf = NULL;
   GdkTexture *texture = NULL;
   gchar *key;

   if (!display || size < 1) return NULL;
   theme = gtk_icon_theme_get_for_display (display);
   if (!gtk_icon_theme_has_icon (theme, name)) return NULL;

   if (!loaded)
      loaded = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_object_unref);
   key = g_strdup_printf ("%s@%d", name, size);
   texture = g_hash_table_lookup (loaded, key);
   if (texture) {
      g_free (key);
      return g_object_ref (texture);
   }

   paintable = gtk_icon_theme_lookup_icon (theme, name, NULL, size, 1,
                                           GTK_TEXT_DIR_NONE, 0);
   file = paintable ? gtk_icon_paintable_get_file (paintable) : NULL;
   if (file) {
      /* a file of the theme, or a resource: read as a stream either way */
      GInputStream *in = G_INPUT_STREAM (g_file_read (file, NULL, NULL));
      if (in) {
         pixbuf = gdk_pixbuf_new_from_stream_at_scale (in, size, size, TRUE,
                                                       NULL, NULL);
         g_object_unref (in);
      }
      g_object_unref (file);
   }
   if (paintable) g_object_unref (paintable);

   if (pixbuf) {
      texture = gdk_texture_new_for_pixbuf (pixbuf);
      g_object_unref (pixbuf);
      g_hash_table_insert (loaded, key, g_object_ref (texture));
   } else {
      g_free (key);
   }
   return texture;
}


/* the icon of the file's type (application-x-lha, ...), else of an archive */
static GdkTexture *
theme_icon_archive (const gchar *path, gint size)
{
   gchar *type = g_content_type_guess (path, NULL, 0, NULL);
   GIcon *gicon = type ? g_content_type_get_icon (type) : NULL;
   GdkTexture *texture = NULL;

   if (gicon && G_IS_THEMED_ICON (gicon)) {
      const gchar *const *names = g_themed_icon_get_names (G_THEMED_ICON (gicon));
      gint i;
      for (i = 0; names && names[i] && !texture; i++)
         texture = theme_icon_load (names[i], size);
   }
   if (!texture)
      texture = theme_icon_load ("package-x-generic", size);

   if (gicon) g_object_unref (gicon);
   g_free (type);
   return texture;
}


static void
set_icon (GdkTexture **dest, GdkTexture *texture, const gchar *stock)
{
   if (!texture) {
      GimvIcon *icon = gimv_icon_stock_get_icon (stock);
      texture = icon->pixmap ? g_object_ref (icon->pixmap) : NULL;
   }
   *dest = texture;
}


/* the icons of a folder, of an archive (no cover) */
static void
load_type_icons (GimvThumb *thumb, gint thumb_size)
{
   const gchar *path = gimv_image_info_get_path (thumb->info);

   if (gimv_image_info_is_dir (thumb->info)) {
      set_icon (&thumb->thumbnail, theme_icon_load ("folder", thumb_size), "folder48");
      set_icon (&thumb->icon, theme_icon_load ("folder", 16), "folder");
   } else if (!thumb->thumbnail && gimv_image_info_is_archive (thumb->info)) {
      set_icon (&thumb->thumbnail, theme_icon_archive (path, thumb_size), "archive");
      set_icon (&thumb->icon, theme_icon_archive (path, 16), "small_archive");
   }
}


gboolean
gimv_thumb_load_quick (GimvThumb *thumb, gint thumb_size, ThumbLoadType type)
{
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), FALSE);

   gimv_thumb_unload (thumb);

   /* a folder, an archive: its cover made before, or made in a thread
      (gimv_thumb_async.c); its icon if it has none */
   if (gimv_image_info_is_dir (thumb->info) || gimv_image_info_is_archive (thumb->info)) {
      if (type != CREATE_THUMB && gimv_thumb_async_cover_can (thumb)) {
         load_thumbnail_cache (thumb, thumb_size);
         if (thumb->thumbnail) return TRUE;
      }
      if (gimv_thumb_async_cover_can (thumb)) return FALSE;
   }

   /* a folder, an archive: the icon of its type */
   load_type_icons (thumb, thumb_size);
   if (!thumb->thumbnail && type != CREATE_THUMB)
      load_thumbnail_cache (thumb, thumb_size);
   return thumb->thumbnail != NULL;
}


gboolean
gimv_thumb_load (GimvThumb    *thumb,
                gint          thumb_size,
                ThumbLoadType type)
{
   /* free old thumbnail */
   if (thumb->thumbnail) {
      g_object_unref (thumb->thumbnail);
      thumb->thumbnail = NULL;
   }
   if (thumb->thumbnail_mask) {
      g_object_unref (thumb->thumbnail_mask);
      thumb->thumbnail_mask = NULL;
   }
   if (thumb->icon) {
      g_object_unref (thumb->icon);
      thumb->icon = NULL;
   }
   if (thumb->icon_mask) {
      g_object_unref (thumb->icon_mask);
      thumb->icon_mask = NULL;
   }

   /* a folder, an archive: its cover made before */
   if ((gimv_image_info_is_dir (thumb->info) || gimv_image_info_is_archive (thumb->info))
       && type != CREATE_THUMB && gimv_thumb_async_cover_can (thumb))
   {
      load_thumbnail_cache (thumb, thumb_size);
      if (thumb->thumbnail) return TRUE;
   }

   /* a folder, an archive: the icon of its type */
   load_type_icons (thumb, thumb_size);

   /* load chache  */
   if (!thumb->thumbnail && type != CREATE_THUMB) {
      load_thumbnail_cache (thumb, thumb_size);
   }

#if 0
   if (!thumb->thumbnail  /* && conf.detect_filetype_by_ext */
       && gimv_image_info_is_movie (thumb->info))
   {
      return FALSE;
   }
#endif
   /* a song: its album art (the GStreamer plugin), or its icon */
   /* create cache if not exist */
   if (!thumb->thumbnail && !gimv_thumb_cache_write_disabled ())
   {
      create_thumbnail (thumb, thumb_size,
                        conf.cache_write_type, TRUE);
   }

   /* create thumbnail from original image */
   if (!thumb->thumbnail) {
      create_thumbnail (thumb, thumb_size, NULL, FALSE);
   }

   if (!thumb->thumbnail)
      return FALSE;
   else
      return TRUE;
}


gboolean
gimv_thumb_is_loading (GimvThumb *thumb)
{
   if (!loader_table) return FALSE;

   if (g_hash_table_lookup (loader_table, thumb))
      return TRUE;

   return FALSE;
}


void
gimv_thumb_load_stop (GimvThumb *thumb)
{
   GimvImageLoader *loader;

   if (!loader_table) return;

   loader = g_hash_table_lookup (loader_table, thumb);

   if (loader)
      gimv_image_loader_load_stop (loader);
}


void
gimv_thumb_get_thumb (GimvThumb *thumb, GdkTexture **pixmap, GdkTexture **mask)
{
   g_return_if_fail (GIMV_IS_THUMB (thumb));
   g_return_if_fail (pixmap && mask);

   *pixmap = thumb->thumbnail;
   *mask   = thumb->thumbnail_mask;
}


GtkWidget *
gimv_thumb_get_thumb_by_widget (GimvThumb *thumb)
{
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), NULL);
   if (!thumb->thumbnail) return NULL;

   return gtk_image_new_from_paintable (GDK_PAINTABLE (thumb->thumbnail));
}


void
gimv_thumb_get_icon (GimvThumb *thumb, GdkTexture **pixmap, GdkTexture **mask)
{
   g_return_if_fail (GIMV_IS_THUMB (thumb));
   g_return_if_fail (pixmap && mask);

   *pixmap = thumb->icon;
   *mask   = thumb->icon_mask;
}


GtkWidget *
gimv_thumb_get_icon_by_widget (GimvThumb *thumb)
{
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), NULL);
   if (!thumb->icon) return NULL;

   return gtk_image_new_from_paintable (GDK_PAINTABLE (thumb->icon));
}


const gchar *
gimv_thumb_get_cache_type (GimvThumb *thumb)
{
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), NULL);

   return thumb->cache_type;
}


gboolean
gimv_thumb_has_thumbnail (GimvThumb *thumb)
{
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), FALSE);

   if (gimv_image_info_is_dir (thumb->info))
      return FALSE;

   if (fr_archive_utils_get_file_name_ext (gimv_image_info_get_path (thumb->info)))
      return FALSE;

   if (thumb->thumbnail)
      return TRUE;
   else
      return FALSE;
}


gchar *
gimv_thumb_find_thumbcache (const gchar *filename, gchar **type)
{
   gchar *thumb_file = NULL;
   gchar *cache_type;
   GList *node;

   if (!cache_read_list || config_cache_read_string != conf.cache_read_list)
      thumbnail_apply_cache_read_prefs ();

   for (node = cache_read_list; node; node = g_list_next (node)) {
      cache_type = node->data;
      thumb_file = gimv_thumb_cache_get_path (filename, cache_type);
      if (file_exists (thumb_file)) {
         if (type)
            *type = cache_type;
         return thumb_file;
      }
      g_free (thumb_file);
      thumb_file = NULL;
   }

   if (type)
      *type = NULL;

   return NULL;
}
