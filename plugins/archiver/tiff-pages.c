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
 * archive: its pages are listed as 001.tif, 002.tif ... and a page is
 * "extracted" as a TIFF file of that page alone, its tags and its
 * compressed data copied as they are, as tiffsplit does (gdk-pixbuf reads
 * only the first page of a TIFF file).  A page that cannot be copied (old
 * JPEG) is drawn into an 8 bits RGB TIFF file.  A TIFF file of one page
 * stays an image: fr-archive.c asks gimv_tiff_pages_many () before it
 * takes a .tif for an archive.
 *
 * The reduced images (thumbnails of the page before) are not pages.
 * Work is done right away and "true" is queued, as libarchive-ext.c does.
 */

#include "config.h"

#include <string.h>
#include <sys/stat.h>

#include <glib/gstdio.h>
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


/* 001.tif ...: as many digits as the last page needs (3 at least) */
static gchar *
page_name (guint page, guint pages)
{
   gint digits = 1;
   for (; pages >= 10; pages /= 10) digits++;
   digits = MAX (3, digits);
   return g_strdup_printf ("%0*u.tif", digits, page);
}


/* the page number (from 1) of a name, 0 if not one */
static guint
page_of_name (const gchar *name)
{
   gchar *end;
   guint64 n;

   if (!name) return 0;
   n = g_ascii_strtoull (name, &end, 10);
   if (end == name || strcmp (end, ".tif") || n == 0 || n > G_MAXUINT) return 0;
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


/* the tags of a page copied as they are (as tiffsplit does); the strips
 * or tiles are copied after them without decoding */
static gboolean
copy_tags (TIFF *in, TIFF *out)
{
   uint16_t s1, s2, *a1, *a2, *a3, cmp = COMPRESSION_NONE, spp = 1, bps = 1;
   uint32_t l;
   float f, *fa;
   const char *str;
   void *data;

#define COPY_U32(tag)  if (TIFFGetField (in, tag, &l))  TIFFSetField (out, tag, l)
#define COPY_U16(tag)  if (TIFFGetField (in, tag, &s1)) TIFFSetField (out, tag, s1)
#define COPY_F(tag)    if (TIFFGetField (in, tag, &f))  TIFFSetField (out, tag, f)
#define COPY_STR(tag)  if (TIFFGetField (in, tag, &str)) TIFFSetField (out, tag, str)
#define COPY_BLOB(tag) if (TIFFGetField (in, tag, &l, &data)) TIFFSetField (out, tag, l, data)

   TIFFGetField (in, TIFFTAG_COMPRESSION, &cmp);
   /* old JPEG cannot be written again; a codec not built in cannot have
    * its tags set */
   if (cmp == COMPRESSION_OJPEG || !TIFFIsCODECConfigured (cmp)) return FALSE;

   COPY_U32 (TIFFTAG_IMAGEWIDTH);
   COPY_U32 (TIFFTAG_IMAGELENGTH);
   TIFFGetFieldDefaulted (in, TIFFTAG_BITSPERSAMPLE, &bps);
   TIFFSetField (out, TIFFTAG_BITSPERSAMPLE, bps);
   TIFFGetFieldDefaulted (in, TIFFTAG_SAMPLESPERPIXEL, &spp);
   TIFFSetField (out, TIFFTAG_SAMPLESPERPIXEL, spp);
   TIFFSetField (out, TIFFTAG_COMPRESSION, cmp);
   COPY_U16 (TIFFTAG_PHOTOMETRIC);
   COPY_U16 (TIFFTAG_PLANARCONFIG);
   COPY_U16 (TIFFTAG_FILLORDER);
   COPY_U16 (TIFFTAG_ORIENTATION);
   COPY_U16 (TIFFTAG_SAMPLEFORMAT);
   COPY_U16 (TIFFTAG_PREDICTOR);
   COPY_U16 (TIFFTAG_THRESHHOLDING);
   COPY_U16 (TIFFTAG_MINSAMPLEVALUE);
   COPY_U16 (TIFFTAG_MAXSAMPLEVALUE);
   COPY_U16 (TIFFTAG_RESOLUTIONUNIT);
   COPY_U16 (TIFFTAG_INKSET);
   COPY_U16 (TIFFTAG_YCBCRPOSITIONING);
   COPY_U32 (TIFFTAG_GROUP3OPTIONS);
   COPY_U32 (TIFFTAG_GROUP4OPTIONS);
   COPY_F (TIFFTAG_XRESOLUTION);
   COPY_F (TIFFTAG_YRESOLUTION);
   COPY_F (TIFFTAG_XPOSITION);
   COPY_F (TIFFTAG_YPOSITION);
   if (TIFFIsTiled (in)) {
      COPY_U32 (TIFFTAG_TILEWIDTH);
      COPY_U32 (TIFFTAG_TILELENGTH);
   } else {
      if (TIFFGetFieldDefaulted (in, TIFFTAG_ROWSPERSTRIP, &l))
         TIFFSetField (out, TIFFTAG_ROWSPERSTRIP, l);
   }
   if (TIFFGetField (in, TIFFTAG_EXTRASAMPLES, &s1, &a1))
      TIFFSetField (out, TIFFTAG_EXTRASAMPLES, s1, a1);
   if (TIFFGetField (in, TIFFTAG_YCBCRSUBSAMPLING, &s1, &s2))
      TIFFSetField (out, TIFFTAG_YCBCRSUBSAMPLING, s1, s2);
   if (TIFFGetField (in, TIFFTAG_COLORMAP, &a1, &a2, &a3))
      TIFFSetField (out, TIFFTAG_COLORMAP, a1, a2, a3);
   if (TIFFGetField (in, TIFFTAG_YCBCRCOEFFICIENTS, &fa))
      TIFFSetField (out, TIFFTAG_YCBCRCOEFFICIENTS, fa);
   if (TIFFGetField (in, TIFFTAG_REFERENCEBLACKWHITE, &fa))
      TIFFSetField (out, TIFFTAG_REFERENCEBLACKWHITE, fa);
   if (TIFFGetField (in, TIFFTAG_WHITEPOINT, &fa))
      TIFFSetField (out, TIFFTAG_WHITEPOINT, fa);
   if (TIFFGetField (in, TIFFTAG_PRIMARYCHROMATICITIES, &fa))
      TIFFSetField (out, TIFFTAG_PRIMARYCHROMATICITIES, fa);
   if (cmp == COMPRESSION_JPEG)
      COPY_BLOB (TIFFTAG_JPEGTABLES);
   COPY_BLOB (TIFFTAG_ICCPROFILE);
   COPY_BLOB (TIFFTAG_XMLPACKET);
   COPY_BLOB (TIFFTAG_PHOTOSHOP);
   if (TIFFGetField (in, TIFFTAG_RICHTIFFIPTC, &l, &data))
      TIFFSetField (out, TIFFTAG_RICHTIFFIPTC, l, data);
   COPY_STR (TIFFTAG_DOCUMENTNAME);
   COPY_STR (TIFFTAG_PAGENAME);
   COPY_STR (TIFFTAG_IMAGEDESCRIPTION);
   COPY_STR (TIFFTAG_MAKE);
   COPY_STR (TIFFTAG_MODEL);
   COPY_STR (TIFFTAG_SOFTWARE);
   COPY_STR (TIFFTAG_DATETIME);
   COPY_STR (TIFFTAG_ARTIST);
   COPY_STR (TIFFTAG_HOSTCOMPUTER);
   COPY_STR (TIFFTAG_COPYRIGHT);

#undef COPY_U32
#undef COPY_U16
#undef COPY_F
#undef COPY_STR
#undef COPY_BLOB
   return TRUE;
}


/* the strips (tiles) of the page, compressed as they are */
static gboolean
copy_data (TIFF *in, TIFF *out)
{
   gboolean tiled = TIFFIsTiled (in);
   uint32_t i, n = tiled ? TIFFNumberOfTiles (in) : TIFFNumberOfStrips (in);
   uint64_t *counts = NULL, max = 0;
   guchar *buf;

   if (!TIFFGetField (in, tiled ? TIFFTAG_TILEBYTECOUNTS : TIFFTAG_STRIPBYTECOUNTS, &counts)
       || !counts)
      return FALSE;
   for (i = 0; i < n; i++) max = MAX (max, counts[i]);
   if (max > G_MAXINT32) return FALSE;
   buf = g_try_malloc (MAX (max, 1));
   if (!buf) return FALSE;

   for (i = 0; i < n; i++) {
      tmsize_t got;

      if (counts[i] == 0) continue;   /* a strip not written (sparse) */
      got = tiled ? TIFFReadRawTile (in, i, buf, counts[i])
                  : TIFFReadRawStrip (in, i, buf, counts[i]);
      if (got < 0
          || (tiled ? TIFFWriteRawTile (out, i, buf, got)
                    : TIFFWriteRawStrip (out, i, buf, got)) < 0) {
         g_free (buf);
         return FALSE;
      }
   }
   g_free (buf);
   return TRUE;
}


/* the page drawn (8 bits RGB(A), turned as the file says): for a page
 * that cannot be copied (old JPEG) */
static gboolean
draw_page (TIFF *in, TIFF *out)
{
   uint32_t w = 0, h = 0, *raster, *p, x, y;
   gboolean alpha = FALSE, ok = TRUE;
   guint16 ch;
   guchar *row;
   float f;
   uint16_t unit;

   TIFFGetField (in, TIFFTAG_IMAGEWIDTH, &w);
   TIFFGetField (in, TIFFTAG_IMAGELENGTH, &h);
   if (w == 0 || h == 0 || (guint64) w * h > MAX_PIXELS) {
      g_warning ("tiff: the page is too large (%ux%u)", w, h);
      return FALSE;
   }
   raster = g_try_malloc ((gsize) w * h * sizeof (uint32_t));
   if (!raster) return FALSE;
   if (!TIFFReadRGBAImageOriented (in, w, h, raster, ORIENTATION_TOPLEFT, 0)) {
      g_free (raster);
      return FALSE;
   }
   for (p = raster, y = 0; y < h && !alpha; y++)
      for (x = 0; x < w; x++, p++)
         if (TIFFGetA (*p) != 255) {
            alpha = TRUE;
            break;
         }
   ch = alpha ? 4 : 3;

   TIFFSetField (out, TIFFTAG_IMAGEWIDTH, w);
   TIFFSetField (out, TIFFTAG_IMAGELENGTH, h);
   TIFFSetField (out, TIFFTAG_BITSPERSAMPLE, 8);
   TIFFSetField (out, TIFFTAG_SAMPLESPERPIXEL, ch);
   TIFFSetField (out, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_RGB);
   TIFFSetField (out, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
   TIFFSetField (out, TIFFTAG_COMPRESSION, COMPRESSION_ADOBE_DEFLATE);
   TIFFSetField (out, TIFFTAG_ROWSPERSTRIP, TIFFDefaultStripSize (out, 0));
   if (alpha) {
      /* libtiff gives the colors multiplied by the alpha */
      uint16_t extra = EXTRASAMPLE_ASSOCALPHA;
      TIFFSetField (out, TIFFTAG_EXTRASAMPLES, 1, &extra);
   }
   if (TIFFGetField (in, TIFFTAG_XRESOLUTION, &f)) TIFFSetField (out, TIFFTAG_XRESOLUTION, f);
   if (TIFFGetField (in, TIFFTAG_YRESOLUTION, &f)) TIFFSetField (out, TIFFTAG_YRESOLUTION, f);
   if (TIFFGetField (in, TIFFTAG_RESOLUTIONUNIT, &unit))
      TIFFSetField (out, TIFFTAG_RESOLUTIONUNIT, unit);

   row = g_malloc ((gsize) w * ch);
   for (y = 0; y < h && ok; y++) {
      guchar *q = row;
      for (p = raster + (gsize) y * w, x = 0; x < w; x++, p++) {
         *q++ = TIFFGetR (*p);
         *q++ = TIFFGetG (*p);
         *q++ = TIFFGetB (*p);
         if (alpha) *q++ = TIFFGetA (*p);
      }
      ok = TIFFWriteScanline (out, row, y, 0) >= 0;
   }
   g_free (row);
   g_free (raster);
   return ok;
}


/* one tag of a custom directory (EXIF, GPS) copied, whatever its type */
static void
copy_custom_tag (TIFF *in, TIFF *out, uint32_t tag)
{
   const TIFFField *fi = TIFFFieldWithTag (in, tag);
   TIFFDataType type;
   gboolean real;

   /* a tag libtiff does not know cannot be set in the other file */
   if (!fi || TIFFFieldIsAnonymous (fi) || !TIFFFieldWithTag (out, tag)) return;
   type = TIFFFieldDataType (fi);
   real = type == TIFF_RATIONAL || type == TIFF_SRATIONAL
          || type == TIFF_FLOAT || type == TIFF_DOUBLE;

   if (TIFFFieldPassCount (fi)) {
      void *data = NULL;
      if (TIFFFieldSetGetCountSize (fi) == 4) {
         uint32_t n = 0;
         if (TIFFGetField (in, tag, &n, &data) && data) TIFFSetField (out, tag, n, data);
      } else {
         uint16_t n = 0;
         if (TIFFGetField (in, tag, &n, &data) && data) TIFFSetField (out, tag, (int) n, data);
      }
   } else if (type == TIFF_ASCII) {
      const char *str = NULL;
      if (TIFFGetField (in, tag, &str) && str) TIFFSetField (out, tag, str);
   } else if (TIFFFieldReadCount (fi) == 1) {
      /* one value: given to TIFFSetField () as int, uint32, double */
      switch (TIFFFieldSetGetSize (fi)) {
      case 1: { uint8_t v;  if (TIFFGetField (in, tag, &v)) TIFFSetField (out, tag, (int) v); break; }
      case 2: { uint16_t v; if (TIFFGetField (in, tag, &v)) TIFFSetField (out, tag, (int) v); break; }
      case 4:
         if (real) {
            float v;
            if (TIFFGetField (in, tag, &v)) TIFFSetField (out, tag, (double) v);
         } else {
            uint32_t v;
            if (TIFFGetField (in, tag, &v)) TIFFSetField (out, tag, v);
         }
         break;
      case 8:
         if (real) {
            double v;
            if (TIFFGetField (in, tag, &v)) TIFFSetField (out, tag, v);
         } else {
            uint64_t v;
            if (TIFFGetField (in, tag, &v)) TIFFSetField (out, tag, v);
         }
         break;
      default:
         break;
      }
   } else {
      /* a fixed number of values (ExifVersion ...): an array */
      void *data = NULL;
      if (TIFFGetField (in, tag, &data) && data) TIFFSetField (out, tag, data);
   }
}


/* the EXIF and GPS data of the page (the current directory dir of in)
 * copied to out, whose page is written: each is a directory of its own,
 * and the page points to it */
static void
copy_exif (TIFF *in, TIFF *out, tdir_t dir)
{
   static const struct {
      ttag_t tag;
      int  (*read)   (TIFF *, toff_t);
      int  (*create) (TIFF *);
   } kinds[] = {
      {TIFFTAG_EXIFIFD, TIFFReadEXIFDirectory, TIFFCreateEXIFDirectory},
      {TIFFTAG_GPSIFD,  TIFFReadGPSDirectory,  TIFFCreateGPSDirectory},
   };
   uint64_t from[2] = {0, 0}, to[2] = {0, 0};
   guint k;
   gboolean any = FALSE;

   for (k = 0; k < G_N_ELEMENTS (kinds); k++)
      TIFFGetField (in, kinds[k].tag, &from[k]);
   if (!from[0] && !from[1]) return;

   for (k = 0; k < G_N_ELEMENTS (kinds); k++) {
      gint i, n;

      /* TIFFCreate*Directory () gives 0 when done */
      if (!from[k] || !kinds[k].read (in, from[k]) || kinds[k].create (out) != 0)
         continue;
      n = TIFFGetTagListCount (in);
      for (i = 0; i < n; i++)
         copy_custom_tag (in, out, TIFFGetTagListEntry (in, i));
      if (TIFFWriteCustomDirectory (out, &to[k]))
         any = TRUE;
      else
         to[k] = 0;
   }
   TIFFSetDirectory (in, dir);

   /* the page again, pointing to them (written again at the close) */
   if (any && TIFFSetDirectory (out, 0)) {
      for (k = 0; k < G_N_ELEMENTS (kinds); k++)
         if (to[k]) TIFFSetField (out, kinds[k].tag, to[k]);
   }
}


/* the page (the current directory of in) written to path as a TIFF file of
 * that page alone: its data copied as it is (the bits, the colors, the
 * compression, the resolution, ICC, XMP ...), or drawn when it cannot be
 * copied; its EXIF and GPS data too.  gdk-pixbuf reads it as the first
 * page. */
static gboolean
write_page (TIFF *in, const gchar *path)
{
   TIFFErrorHandler old_warn;
   gchar *tmp, *dir;
   TIFF *out;
   gboolean ok, copied;
   uint64_t size = 0;
   uint64_t *counts = NULL;
   uint32_t i, n;
   gchar mode[8];

   /* the same byte order (the samples of more than 8 bits are copied as
    * they are); BigTIFF when the page is near 4 GB */
   n = TIFFIsTiled (in) ? TIFFNumberOfTiles (in) : TIFFNumberOfStrips (in);
   if (TIFFGetField (in, TIFFIsTiled (in) ? TIFFTAG_TILEBYTECOUNTS : TIFFTAG_STRIPBYTECOUNTS,
                     &counts) && counts)
      for (i = 0; i < n; i++) size += counts[i];
   g_snprintf (mode, sizeof (mode), "w%s%s", TIFFIsBigEndian (in) ? "b" : "l",
               size > G_GUINT64_CONSTANT (0xE0000000) ? "8" : "");

   /* to a temporary name: a half written file must not look done */
   dir = g_path_get_dirname (path);
   g_mkdir_with_parents (dir, 0755);
   g_free (dir);
   tmp = g_strconcat (path, ".part", NULL);

   old_warn = TIFFSetWarningHandler (NULL);
   out = TIFFOpen (tmp, mode);
   ok = out != NULL;
   if (ok) {
      copied = copy_tags (in, out) && copy_data (in, out) && TIFFWriteDirectory (out);
      if (!copied) {
         /* begin again, drawn */
         TIFFClose (out);
         out = TIFFOpen (tmp, "w");
         ok = out && draw_page (in, out) && TIFFWriteDirectory (out);
      }
      if (ok) copy_exif (in, out, TIFFCurrentDirectory (in));
      if (out) TIFFClose (out);
   }
   TIFFSetWarningHandler (old_warn);

   ok = ok && g_rename (tmp, path) == 0;
   if (!ok) g_unlink (tmp);
   g_free (tmp);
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
