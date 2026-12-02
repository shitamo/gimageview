/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView
 * Copyright (C) 2026 shitamo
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
 */

/*
 * A TIFF file of several pages (scanned books, faxes) opened as an
 * archive: its pages are listed as 001.png, 002.png ... and a page is
 * "extracted" as a PNG file (gdk-pixbuf reads only the first page of a
 * TIFF file).  A TIFF file of one page stays an image: fr-archive.c asks
 * gimv_tiff_pages_many () before it takes a .tif for an archive.
 *
 * The reduced images (thumbnails of the page before) are not pages.
 * Work is done right away and "true" is queued, as libarchive-ext.c does.
 */

#include "config.h"

#include <string.h>
#include <sys/stat.h>

#include <glib/gstdio.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <tiffio.h>

#include "gimageview.h"

#include "fr-archive.h"
#include "fr-command.h"
#include "gimv_image_info.h"
#include "gimv_plugin.h"


#define FR_COMMAND_TIFF_TYPE  fr_command_tiff_get_type ()

/* a page larger than this (in pixels) is not drawn */
#define MAX_PIXELS  (256u * 1024 * 1024)

typedef struct {
   FRCommand __parent;
} FRCommandTiff;

typedef struct {
   FRCommandClass __parent_class;
} FRCommandTiffClass;

GType             fr_command_tiff_get_type (void);
static FRCommand *fr_command_tiff_new      (FRProcess  *process,
                                            const char *filename,
                                            FRArchive  *archive);


static ExtArchiverPlugin plugin_impl[] =
{
   {GIMV_ARCHIVER_IF_VERSION, ".tif",  fr_command_tiff_new, FALSE},
   {GIMV_ARCHIVER_IF_VERSION, ".tiff", fr_command_tiff_new, FALSE},
};

GIMV_PLUGIN_GET_IMPL(plugin_impl, GIMV_PLUGIN_EXT_ARCHIVER)

GimvPluginInfo gimv_plugin_info =
{
   if_version:    GIMV_PLUGIN_IF_VERSION,
   name:          N_("TIFF pages"),
   version:       "0.1.0",
   author:        N_("shitamo"),
   description:   N_("Opens a TIFF file of several pages as an archive of its pages"),
   get_implement: gimv_plugin_get_impl,
   get_mime_type: NULL,
   get_prefs_ui:  NULL,
};


gchar *
g_module_check_init (GModule *module)
{
   g_module_make_resident (module);
   return NULL;
}


static TIFF *
open_tiff (const gchar *filename)
{
   /* the warnings of libtiff (unknown tags ...) are not ours to show */
   TIFFErrorHandler old = TIFFSetWarningHandler (NULL);
   TIFF *tif = TIFFOpen (filename, "r");

   TIFFSetWarningHandler (old);
   if (!tif) g_warning ("tiff: %s: cannot be read", filename);
   return tif;
}


/* the directories (images) of the file that are pages, in their order */
static GArray *
page_dirs (TIFF *tif)
{
   GArray *dirs = g_array_new (FALSE, FALSE, sizeof (tdir_t));
   TIFFErrorHandler old = TIFFSetWarningHandler (NULL);
   tdir_t d = 0;

   do {
      uint32_t type = 0;
      uint16_t old_type = 0;

      TIFFGetField (tif, TIFFTAG_SUBFILETYPE, &type);
      TIFFGetField (tif, TIFFTAG_OSUBFILETYPE, &old_type);
      if (!(type & FILETYPE_REDUCEDIMAGE) && old_type != OFILETYPE_REDUCEDIMAGE)
         g_array_append_val (dirs, d);
      d++;
   } while (d < 65535 && TIFFReadDirectory (tif));
   TIFFSetWarningHandler (old);

   return dirs;
}


/* the bytes of the page in the file (its strips or tiles) */
static guint64
page_bytes (TIFF *tif)
{
   uint64_t *counts = NULL;
   guint64 sum = 0;
   uint32_t i, n;

   if (TIFFIsTiled (tif)) {
      n = TIFFNumberOfTiles (tif);
      TIFFGetField (tif, TIFFTAG_TILEBYTECOUNTS, &counts);
   } else {
      n = TIFFNumberOfStrips (tif);
      TIFFGetField (tif, TIFFTAG_STRIPBYTECOUNTS, &counts);
   }
   for (i = 0; counts && i < n; i++) sum += counts[i];
   return sum;
}


/* 001.png ...: as many digits as the last page needs (3 at least) */
static gchar *
page_name (guint page, guint pages)
{
   gint digits = 1;
   for (; pages >= 10; pages /= 10) digits++;
   digits = MAX (3, digits);
   return g_strdup_printf ("%0*u.png", digits, page);
}


/* the page number (from 1) of a name, 0 if not one */
static guint
page_of_name (const gchar *name)
{
   gchar *end;
   guint64 n;

   if (!name) return 0;
   n = g_ascii_strtoull (name, &end, 10);
   if (end == name || strcmp (end, ".png") || n == 0 || n > G_MAXUINT) return 0;
   return (guint) n;
}


static void
queue_result (FRCommand *comm, gboolean success)
{
   fr_process_begin_command (comm->process, success ? "true" : "false");
   fr_process_end_command (comm->process);
}


static void
fr_command_tiff_list (FRCommand *comm)
{
   TIFF *tif;
   GArray *dirs;
   GStatBuf fst;
   guint i;

   fr_process_clear (comm->process);

   tif = open_tiff (comm->filename);
   if (!tif) {
      queue_result (comm, FALSE);
      fr_process_start (comm->process, FALSE);
      return;
   }
   dirs = page_dirs (tif);
   if (g_stat (comm->filename, &fst) != 0) memset (&fst, 0, sizeof (fst));

   for (i = 0; i < dirs->len; i++) {
      gchar *name = page_name (i + 1, dirs->len);
      GimvImageInfo *info;
      struct stat st;
      uint32_t w = 0, h = 0;

      TIFFSetDirectory (tif, g_array_index (dirs, tdir_t, i));
      TIFFGetField (tif, TIFFTAG_IMAGEWIDTH, &w);
      TIFFGetField (tif, TIFFTAG_IMAGELENGTH, &h);

      memset (&st, 0, sizeof (st));
      st.st_mode  = S_IFREG | S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH;
      st.st_size  = (off_t) page_bytes (tif);   /* as it is in the TIFF file */
      st.st_mtime = fst.st_mtime;
      info = gimv_image_info_get_with_archive (name, FR_ARCHIVE (comm->archive), &st);
      if (info) {
         if (w > 0 && h > 0) gimv_image_info_set_size (info, w, h);
         comm->file_list = g_list_prepend (comm->file_list, info);
      }
      g_free (name);
   }
   g_array_unref (dirs);
   TIFFClose (tif);

   queue_result (comm, TRUE);
   fr_process_start (comm->process, FALSE);
}


/* the page drawn (turned as the file says) and written to path as PNG */
static gboolean
write_page (TIFF *tif, const gchar *path)
{
   uint32_t w = 0, h = 0, *raster, *p;
   GdkPixbuf *px;
   gboolean alpha = FALSE, ok;
   guchar *pixels;
   gint stride, ch;
   gchar *tmp, *dir;
   guint x, y;

   TIFFGetField (tif, TIFFTAG_IMAGEWIDTH, &w);
   TIFFGetField (tif, TIFFTAG_IMAGELENGTH, &h);
   if (w == 0 || h == 0 || (guint64) w * h > MAX_PIXELS) {
      g_warning ("tiff: %s: the page is too large (%ux%u)", path, w, h);
      return FALSE;
   }
   raster = g_try_malloc ((gsize) w * h * sizeof (uint32_t));
   if (!raster) return FALSE;
   if (!TIFFReadRGBAImageOriented (tif, w, h, raster, ORIENTATION_TOPLEFT, 0)) {
      g_free (raster);
      return FALSE;
   }

   for (p = raster, y = 0; y < h && !alpha; y++)
      for (x = 0; x < w; x++, p++)
         if (TIFFGetA (*p) != 255) {
            alpha = TRUE;
            break;
         }

   px = gdk_pixbuf_new (GDK_COLORSPACE_RGB, alpha, 8, w, h);
   if (!px) {
      g_free (raster);
      return FALSE;
   }
   pixels = gdk_pixbuf_get_pixels (px);
   stride = gdk_pixbuf_get_rowstride (px);
   ch = alpha ? 4 : 3;
   for (y = 0; y < h; y++) {
      guchar *row = pixels + (gsize) y * stride;
      p = raster + (gsize) y * w;
      for (x = 0; x < w; x++, p++, row += ch) {
         row[0] = TIFFGetR (*p);
         row[1] = TIFFGetG (*p);
         row[2] = TIFFGetB (*p);
         if (alpha) row[3] = TIFFGetA (*p);
      }
   }
   g_free (raster);

   /* to a temporary name: a half written file must not look done */
   dir = g_path_get_dirname (path);
   g_mkdir_with_parents (dir, 0755);
   g_free (dir);
   tmp = g_strconcat (path, ".part", NULL);
   ok = gdk_pixbuf_save (px, tmp, "png", NULL, "compression", "1", NULL)
        && g_rename (tmp, path) == 0;
   if (!ok) g_unlink (tmp);
   g_free (tmp);
   g_object_unref (px);
   return ok;
}


static void
fr_command_tiff_extract (FRCommand *comm,
                         GList     *file_list,
                         char      *dest_dir,
                         gboolean   overwrite,
                         gboolean   skip_older,
                         gboolean   junk_paths)
{
   TIFF *tif = open_tiff (comm->filename);
   GArray *dirs;
   gboolean success = TRUE;
   guint i;

   if (!tif) {
      queue_result (comm, FALSE);
      return;
   }
   dirs = page_dirs (tif);

   for (i = 0; i < dirs->len; i++) {
      gchar *name = page_name (i + 1, dirs->len), *path;
      GStatBuf st;

      if (file_list) {
         GList *node;
         for (node = file_list; node; node = g_list_next (node))
            if (page_of_name (node->data) == i + 1) break;
         if (!node) {
            g_free (name);
            continue;
         }
      }
      path = g_build_filename (dest_dir ? dest_dir : ".", name, NULL);
      if (g_stat (path, &st) == 0 && !overwrite) {
         /* keep the existing file */
      } else if (!TIFFSetDirectory (tif, g_array_index (dirs, tdir_t, i))
                 || !write_page (tif, path)) {
         g_warning ("tiff: %s: page %u cannot be read", comm->filename, i + 1);
         success = FALSE;
      }
      g_free (path);
      g_free (name);
   }
   g_array_unref (dirs);
   TIFFClose (tif);

   /* fr_archive_extract () starts the process */
   queue_result (comm, success);
}


/* gimv doesn't write archives */
static void
fr_command_tiff_add (FRCommand *comm, GList *file_list, gchar *base_dir, gboolean update)
{
   queue_result (comm, FALSE);
}


static void
fr_command_tiff_delete (FRCommand *comm, GList *file_list)
{
   queue_result (comm, FALSE);
}


static void
fr_command_tiff_class_init (FRCommandTiffClass *class)
{
   FRCommandClass *afc = (FRCommandClass *) class;

   afc->list    = fr_command_tiff_list;
   afc->add     = fr_command_tiff_add;
   afc->delete  = fr_command_tiff_delete;
   afc->extract = fr_command_tiff_extract;
}


static void
fr_command_tiff_init (FRCommandTiff *self)
{
   FRCommand *comm = FR_COMMAND (self);

   comm->propAddCanUpdate             = FALSE;
   comm->propExtractCanAvoidOverwrite = TRUE;
   comm->propExtractCanSkipOlder      = FALSE;
   comm->propExtractCanJunkPaths      = TRUE;
   comm->propHasRatio                 = FALSE;
}


G_DEFINE_TYPE (FRCommandTiff, fr_command_tiff, FR_COMMAND_TYPE)


static FRCommand *
fr_command_tiff_new (FRProcess  *process,
                     const char *filename,
                     FRArchive  *archive)
{
   FRCommand *comm;

   comm = FR_COMMAND (g_object_new (FR_COMMAND_TIFF_TYPE, NULL));
   fr_command_construct (comm, process, filename);
   comm->archive = archive;

   return comm;
}
