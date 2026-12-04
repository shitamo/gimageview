/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView
 * Copyright (C) 2026 shitamo
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

/*
 * The pages of a TIFF file, without libtiff: a TIFF file of several pages
 * is opened as an archive (plugins/archiver/tiff-pages.c reads them with
 * libtiff), and which ones those are is asked for every file of a folder.
 * Only the chain of the image headers (IFDs) is read: a few small reads
 * for a file.
 */

#ifdef HAVE_CONFIG_H
#  include "config.h"
#endif

#include "gimv_tiff_pages.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <glib/gstdio.h>

/* a file damaged or made to loop: not gone over for ever */
#define MAX_IFDS     4096
#define MAX_ENTRIES  4096


gboolean
gimv_tiff_pages_ext (const gchar *path)
{
   const gchar *dot = path ? strrchr (path, '.') : NULL;

   return dot && (!g_ascii_strcasecmp (dot, ".tif") || !g_ascii_strcasecmp (dot, ".tiff"));
}


typedef struct {
   FILE     *f;
   gboolean  big_endian;
   gboolean  big_tiff;
} Reader;


static gboolean
read_at (Reader *r, guint64 offset, guchar *buf, gsize len)
{
   if (offset > G_MAXINT64) return FALSE;
   if (fseeko (r->f, (off_t) offset, SEEK_SET) != 0) return FALSE;
   return fread (buf, 1, len, r->f) == len;
}


static guint64
value (Reader *r, const guchar *p, gint bytes)
{
   guint64 v = 0;
   gint i;

   for (i = 0; i < bytes; i++) {
      if (r->big_endian)
         v = (v << 8) | p[i];
      else
         v |= (guint64) p[i] << (8 * i);
   }
   return v;
}


/* a reduced image (a thumbnail of the page before): NewSubfileType bit 0,
 * or the old SubfileType 2 */
static gboolean
entries_reduced (Reader *r, const guchar *e, guint64 n)
{
   gsize size = r->big_tiff ? 20 : 12, vsize = r->big_tiff ? 8 : 4;
   guint64 i;

   for (i = 0; i < n; i++, e += size) {
      guint tag = value (r, e, 2), type = value (r, e + 2, 2);
      const guchar *v = e + 4 + vsize;   /* after the count */
      guint64 x;

      if (tag != 254 && tag != 255) continue;
      x = type == 3 ? value (r, v, 2) : value (r, v, 4);   /* SHORT, LONG */
      if (tag == 254 && (x & 1)) return TRUE;
      if (tag == 255 && x == 2) return TRUE;
   }
   return FALSE;
}


guint
gimv_tiff_pages_count (const gchar *path, guint max)
{
   Reader r = { NULL, FALSE, FALSE };
   guchar head[16];
   guint64 offset;
   guint pages = 0, ifds = 0;
   GHashTable *seen = NULL;   /* the offsets of the IFDs: no loop */

   g_return_val_if_fail (path, 0);

   r.f = g_fopen (path, "rb");
   if (!r.f) return 0;
   if (fread (head, 1, 8, r.f) != 8) goto DONE;
   if (head[0] == 'I' && head[1] == 'I')
      r.big_endian = FALSE;
   else if (head[0] == 'M' && head[1] == 'M')
      r.big_endian = TRUE;
   else
      goto DONE;

   switch (value (&r, head + 2, 2)) {
   case 42:
      offset = value (&r, head + 4, 4);
      break;
   case 43:   /* BigTIFF: 8 byte offsets */
      if (value (&r, head + 4, 2) != 8 || !read_at (&r, 8, head + 8, 8)) goto DONE;
      r.big_tiff = TRUE;
      offset = value (&r, head + 8, 8);
      break;
   default:
      goto DONE;
   }

   seen = g_hash_table_new_full (g_int64_hash, g_int64_equal, g_free, NULL);
   while (offset && ifds++ < MAX_IFDS) {
      gsize csize = r.big_tiff ? 8 : 2, esize = r.big_tiff ? 20 : 12, osize = r.big_tiff ? 8 : 4;
      guchar c[8], *entries;
      guint64 n;
      gboolean ok;

      if (g_hash_table_contains (seen, &offset)) break;
      g_hash_table_add (seen, g_memdup2 (&offset, sizeof (offset)));
      if (!read_at (&r, offset, c, csize)) break;
      n = value (&r, c, csize);
      if (n == 0 || n > MAX_ENTRIES) break;
      entries = g_malloc (n * esize + osize);
      ok = read_at (&r, offset + csize, entries, n * esize + osize);
      if (ok) {
         if (!entries_reduced (&r, entries, n)) pages++;
         offset = value (&r, entries + n * esize, osize);
      }
      g_free (entries);
      if (!ok || (max && pages >= max)) break;
   }

DONE:
   if (seen) g_hash_table_destroy (seen);
   fclose (r.f);
   return pages;
}


typedef struct {
   off_t    size;
   time_t   mtime;
   guint    pages;   /* counted up to 2, or all of them */
   gboolean all;
} Known;


G_LOCK_DEFINE_STATIC (known);
static GHashTable *known = NULL;   /* path -> Known */


/* the pages, remembered by the path, the size and the time of the file;
   all: all of them counted, or only up to 2 */
static guint
known_pages (const gchar *path, gboolean all)
{
   GStatBuf st;
   Known *k;
   guint pages;

   if (!gimv_tiff_pages_ext (path)) return 0;
   if (g_stat (path, &st) != 0 || !S_ISREG (st.st_mode)) return 0;

   G_LOCK (known);
   k = known ? g_hash_table_lookup (known, path) : NULL;
   if (k && k->size == st.st_size && k->mtime == st.st_mtime
       && (k->all || !all || k->pages < 2))
   {
      pages = k->pages;
      G_UNLOCK (known);
      return pages;
   }
   G_UNLOCK (known);

   pages = gimv_tiff_pages_count (path, all ? 0 : 2);

   G_LOCK (known);
   if (!known)
      known = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_free);
   k = g_new (Known, 1);
   k->size = st.st_size;
   k->mtime = st.st_mtime;
   k->pages = pages;
   k->all = all;
   g_hash_table_replace (known, g_strdup (path), k);
   G_UNLOCK (known);

   return pages;
}


gboolean
gimv_tiff_pages_many (const gchar *path)
{
   return known_pages (path, FALSE) >= 2;
}


guint
gimv_tiff_pages_number (const gchar *path)
{
   guint pages = known_pages (path, TRUE);

   return pages >= 2 ? pages : 0;
}
