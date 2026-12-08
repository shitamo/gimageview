/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: the window cleaning up the thumbnail caches.
 *
 * Looks through the caches gimv writes, ~/.cache/thumbnails (freedesktop.org:
 * normal, large, x-large, xx-large and fail/<program>) and ~/.gimv/thumbnail
 * (GImageView), in a thread, and sorts out the thumbnails not wanted any
 * more:
 *
 *   - the image is not there any more;
 *   - the image was changed after the thumbnail (old: freedesktop.org
 *     Thumb::MTime is not the mtime of the image, or a GImageView thumbnail
 *     older than the image or its archive);
 *   - the image is in a place whose thumbnails are not kept now (the trash,
 *     /tmp, a thumbnail cache, and for freedesktop.org an archive member,
 *     whose URI names a file that is not there);
 *   - the image is on a disk or a network share not connected now (an fstab
 *     mount point not mounted, /media, /run/media, /mnt, gvfs, ...; a URI not
 *     file://): not there for now only, so not checked at first.
 *
 * The user checks the kinds to delete and deletes them after a question.
 * Each thumbnail is looked at again just before it is deleted, and kept if
 * it is not of the same kind any more (made again in the meantime, the disk
 * connected, ...).  Folders of ~/.gimv/thumbnail left empty are removed.
 * Nothing but the thumbnail files is touched; they are made again when
 * needed.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "gimageview.h"

#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <glib/gstdio.h>

#include "gimv_list_view.h"
#include "gimv_thumb_cache.h"
#include "gimv_thumb_clean.h"

#define GIMV_CACHE_DIR ".gimv/thumbnail"   /* as the GImageView plugin */

enum {
   CAT_MISSING,
   CAT_STALE,
   CAT_PLACE,
   CAT_UNMOUNTED,
   N_CATS
};

/* why, shown in the list */
enum {
   WHY_GONE,
   WHY_CHANGED,
   WHY_ARCHIVE_CHANGED,
   WHY_TRASH,
   WHY_TEMP,
   WHY_CACHE,
   WHY_IN_ARCHIVE,
   WHY_UNMOUNTED,
   WHY_REMOTE
};

enum {
   COL_SOURCE,
   COL_WHY,
   COL_TYPE,
   COL_SIZE,
   COL_CACHE,
   COL_BYTES,
   N_COLS
};

typedef struct {
   gint     cat;
   gint     why;
   gboolean fd;        /* freedesktop.org, or GImageView */
   gchar   *source;    /* path, or the URI when it is not a local file */
   gchar   *cache;     /* the thumbnail file */
   gint64   bytes;
} Found;

/* the work of a thread, shared with the window (refcounted) */
typedef struct {
   gint       ref;
   gint       cancel;          /* atomic */
   GMutex     lock;
   GPtrArray *found;           /* Found *, taken by the window */
   guint64    checked;         /* thumbnails looked at */
   gint64     checked_bytes;
   gboolean   done;

   /* for deleting */
   GPtrArray *to_delete;       /* Found * */
   GPtrArray *deleted;         /* gchar *: the cache paths */
   GPtrArray *kept_paths;      /* gchar *: not of the same kind any more */
   guint      failed;
   gint64     deleted_bytes;

   /* where to look */
   gchar     *fd_dir;
   gchar     *gimv_dir;
   GPtrArray *unmounted;       /* fstab mount points not mounted */
} Work;

typedef struct {
   GtkWidget  *window;
   GtkWidget  *checks[N_CATS];
   GtkWidget  *counts[N_CATS];
   GtkWidget  *rows;            /* GtkListBox */
   GtkWidget  *stack;
   GListStore *stores[N_CATS];
   GtkWidget  *status;
   GtkWidget  *btn_delete, *btn_again;
   gint        n[N_CATS];
   gint64      bytes[N_CATS];
   Work       *scan;
   Work       *del;
   guint       timer;
} CleanWin;

static CleanWin *the_win = NULL;

static void update_counts  (CleanWin *cw);
static void update_buttons (CleanWin *cw);
static void start_scan     (CleanWin *cw);


/******************************************************************************
 *  work
 ******************************************************************************/

static void
found_free (Found *f)
{
   if (!f) return;
   g_free (f->source);
   g_free (f->cache);
   g_free (f);
}


static Work *
work_new (void)
{
   Work *w = g_new0 (Work, 1);
   w->ref = 1;
   g_mutex_init (&w->lock);
   w->found = g_ptr_array_new_with_free_func ((GDestroyNotify) found_free);
   w->fd_dir = g_build_filename (g_get_user_cache_dir (), "thumbnails", NULL);
   w->gimv_dir = g_build_filename (g_getenv ("HOME") ? g_getenv ("HOME")
                                   : g_get_home_dir (), GIMV_CACHE_DIR, NULL);
   return w;
}


static Work *
work_ref (Work *w)
{
   g_atomic_int_inc (&w->ref);
   return w;
}


static void
work_unref (Work *w)
{
   if (!w || !g_atomic_int_dec_and_test (&w->ref)) return;
   g_mutex_clear (&w->lock);
   g_ptr_array_unref (w->found);
   if (w->to_delete) g_ptr_array_unref (w->to_delete);
   if (w->deleted) g_ptr_array_unref (w->deleted);
   if (w->kept_paths) g_ptr_array_unref (w->kept_paths);
   if (w->unmounted) g_ptr_array_unref (w->unmounted);
   g_free (w->fd_dir);
   g_free (w->gimv_dir);
   g_free (w);
}


static gboolean
path_is_under (const gchar *path, const gchar *dir)
{
   gsize len;

   if (!path || !dir || !*dir) return FALSE;
   len = strlen (dir);
   while (len > 1 && dir[len - 1] == '/') len--;
   if (len == 1 && dir[0] == '/') return path[0] == '/';
   return !strncmp (path, dir, len) && (path[len] == '/' || !path[len]);
}


/* the second field of fstab or /proc/self/mounts, \040 and the like undone */
static gchar *
mount_field (const gchar *line)
{
   gchar **f = g_strsplit_set (line, " \t", -1);
   gchar *dir = NULL;
   gint i, n = 0;

   for (i = 0; f[i]; i++) {
      if (!*f[i]) continue;
      if (n++ == 1) {
         dir = g_strcompress (f[i]);
         break;
      }
   }
   g_strfreev (f);
   return dir;
}


static GPtrArray *
read_mount_dirs (const gchar *file)
{
   GPtrArray *dirs = g_ptr_array_new_with_free_func (g_free);
   gchar *text = NULL, **lines;
   gint i;

   if (!g_file_get_contents (file, &text, NULL, NULL)) return dirs;
   lines = g_strsplit (text, "\n", -1);
   for (i = 0; lines[i]; i++) {
      const gchar *l = lines[i];
      gchar *dir;
      while (*l == ' ' || *l == '\t') l++;
      if (!*l || *l == '#') continue;
      dir = mount_field (l);
      if (dir && *dir == '/') g_ptr_array_add (dirs, dir);
      else g_free (dir);
   }
   g_strfreev (lines);
   g_free (text);
   return dirs;
}


/* the mount points in fstab that are not mounted now (not "/") */
static GPtrArray *
unmounted_points (void)
{
   GPtrArray *fstab = read_mount_dirs ("/etc/fstab");
   GPtrArray *mounts = read_mount_dirs ("/proc/self/mounts");
   GPtrArray *res = g_ptr_array_new_with_free_func (g_free);
   guint i, j;

   for (i = 0; i < fstab->len; i++) {
      const gchar *dir = g_ptr_array_index (fstab, i);
      gboolean mounted = FALSE;
      if (!strcmp (dir, "/")) continue;
      for (j = 0; j < mounts->len && !mounted; j++)
         mounted = !strcmp (dir, g_ptr_array_index (mounts, j));
      if (!mounted) g_ptr_array_add (res, g_strdup (dir));
   }
   g_ptr_array_unref (fstab);
   g_ptr_array_unref (mounts);
   return res;
}


/* the nearest folder (or file) above path that is there, NULL if none */
static gchar *
nearest_existing (const gchar *path, GStatBuf *st)
{
   gchar *p = g_path_get_dirname (path);

   while (TRUE) {
      gchar *up;
      if (g_stat (p, st) == 0) return p;
      if (!strcmp (p, "/") || !strcmp (p, ".")) break;
      up = g_path_get_dirname (p);
      g_free (p);
      p = up;
   }
   g_free (p);
   return NULL;
}


/* whether a path that is not there may be on a disk not connected now */
static gboolean
looks_unmounted (Work *w, const gchar *path)
{
   const gchar *roots[] = { "/media", "/run/media", "/mnt", "/net", "/afs", NULL };
   gchar *gvfs1 = g_build_filename (g_get_user_runtime_dir (), "gvfs", NULL);
   gchar *gvfs2 = g_build_filename (g_get_home_dir (), ".gvfs", NULL);
   const gchar *root = NULL;
   gboolean res = FALSE;
   guint i;

   for (i = 0; w->unmounted && i < w->unmounted->len && !res; i++)
      res = path_is_under (path, g_ptr_array_index (w->unmounted, i));

   for (i = 0; roots[i] && !res && !root; i++)
      if (path_is_under (path, roots[i])) root = roots[i];
   if (!res && !root && path_is_under (path, gvfs1)) root = gvfs1;
   if (!res && !root && path_is_under (path, gvfs2)) root = gvfs2;

   /* nothing is mounted between the root and the path: the disk is away */
   if (!res && root) {
      GStatBuf rst, ast;
      gchar *near = nearest_existing (path, &ast);
      if (!near) {
         res = TRUE;
      } else {
         res = g_stat (root, &rst) != 0 || rst.st_dev == ast.st_dev;
         g_free (near);
      }
   }

   g_free (gvfs1);
   g_free (gvfs2);
   return res;
}


/* an archive the path is a member of: a file above it (NULL if none) */
static gchar *
archive_of (const gchar *path, GStatBuf *st)
{
   gchar *near = nearest_existing (path, st);
   if (near && S_ISREG (st->st_mode)) return near;
   g_free (near);
   return NULL;
}


static guint32
be32 (const guchar *b)
{
   return ((guint32) b[0] << 24) | ((guint32) b[1] << 16) | ((guint32) b[2] << 8) | b[3];
}


/* Thumb::URI and Thumb::MTime of a freedesktop.org thumbnail (tEXt, or iTXt
 * not compressed); FALSE if it is not a PNG */
static gboolean
read_thumb_text (const gchar *file, gchar **uri, gchar **mtime)
{
   static const guchar sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
   guchar head[8];
   FILE *fp = g_fopen (file, "rb");
   gboolean png = FALSE;

   *uri = *mtime = NULL;
   if (!fp) return FALSE;

   if (fread (head, 1, 8, fp) == 8 && !memcmp (head, sig, 8)) {
      png = TRUE;
      while (fread (head, 1, 8, fp) == 8) {
         guint32 len = be32 (head);
         gboolean text = !memcmp (head + 4, "tEXt", 4);
         gboolean itext = !memcmp (head + 4, "iTXt", 4);

         if (!memcmp (head + 4, "IEND", 4)) break;
         /* the text comes before the image as a rule; past it, only when
            nothing was found yet */
         if (!memcmp (head + 4, "IDAT", 4) && (*uri || *mtime)) break;

         if ((text || itext) && len > 0 && len < 65536) {
            gchar *data = g_malloc (len + 1);
            const gchar *key = data, *val = NULL;
            if (fread (data, 1, len, fp) != len) { g_free (data); break; }
            data[len] = '\0';
            val = memchr (data, '\0', len);
            if (val) {
               val++;
               if (itext) {
                  /* compression flag, method, language\0, translated key\0 */
                  const gchar *end = data + len;
                  if (val + 2 > end || val[0] != 0) val = NULL;
                  else {
                     val += 2;
                     val = memchr (val, '\0', end - val);
                     if (val) val = memchr (val + 1, '\0', end - val - 1);
                     if (val) val++;
                  }
               }
            }
            if (val && !strcmp (key, "Thumb::URI") && !*uri)
               *uri = g_strndup (val, data + len - val);
            else if (val && !strcmp (key, "Thumb::MTime") && !*mtime)
               *mtime = g_strndup (val, data + len - val);
            g_free (data);
            if (fseek (fp, 4, SEEK_CUR)) break;         /* CRC */
         } else {
            if (fseek (fp, (long) len + 4, SEEK_CUR)) break;
         }
         if (*uri && *mtime) break;
      }
   }
   fclose (fp);
   return png;
}


static gint
why_of_place (GimvThumbCachePlace place)
{
   switch (place) {
   case GIMV_THUMB_CACHE_PLACE_TRASH: return WHY_TRASH;
   case GIMV_THUMB_CACHE_PLACE_TEMP:  return WHY_TEMP;
   default:                           return WHY_CACHE;
   }
}


/* the kind of a thumbnail, -1 if it is wanted (or not a thumbnail) */
static gint
classify (Work *w, const gchar *cache, gboolean fd, gint *why, gchar **source)
{
   GStatBuf cst, st;
   GimvThumbCachePlace place;
   gchar *src = NULL, *arc;
   gint cat = -1;

   *why = WHY_GONE;
   *source = NULL;
   if (g_lstat (cache, &cst) != 0 || !S_ISREG (cst.st_mode)) return -1;

   if (fd) {
      gchar *uri, *mtime;
      if (!read_thumb_text (cache, &uri, &mtime) || !uri) {
         g_free (uri);
         g_free (mtime);
         return -1;   /* not ours to judge */
      }
      src = g_str_has_prefix (uri, "file:") ? g_filename_from_uri (uri, NULL, NULL) : NULL;
      if (!src) {
         /* a network place (smb://, sftp://, ...): can not be checked */
         *source = uri;
         *why = WHY_REMOTE;
         g_free (mtime);
         return CAT_UNMOUNTED;
      }
      g_free (uri);

      place = gimv_thumb_cache_unkept_place (src);
      if (place != GIMV_THUMB_CACHE_PLACE_NONE) {
         *why = why_of_place (place);
         cat = CAT_PLACE;
      } else if (g_stat (src, &st) == 0) {
         gchar *now = g_strdup_printf ("%" G_GINT64_FORMAT, (gint64) st.st_mtime);
         if (mtime && strcmp (mtime, now)) {
            *why = WHY_CHANGED;
            cat = CAT_STALE;
         }
         g_free (now);
      } else if ((arc = archive_of (src, &st))) {
         /* a member of an archive: not a file of its own */
         *why = WHY_IN_ARCHIVE;
         cat = CAT_PLACE;
         g_free (arc);
      } else if (looks_unmounted (w, src)) {
         *why = WHY_UNMOUNTED;
         cat = CAT_UNMOUNTED;
      } else {
         *why = WHY_GONE;
         cat = CAT_MISSING;
      }
      g_free (mtime);

   } else {
      gsize rlen = strlen (w->gimv_dir);
      gsize clen = strlen (cache);
      if (clen <= rlen + 4 || strncmp (cache, w->gimv_dir, rlen)
          || cache[rlen] != '/' || strcmp (cache + clen - 4, ".png"))
      {
         return -1;
      }
      src = g_strndup (cache + rlen, clen - rlen - 4);

      place = gimv_thumb_cache_unkept_place (src);
      if (place != GIMV_THUMB_CACHE_PLACE_NONE) {
         *why = why_of_place (place);
         cat = CAT_PLACE;
      } else if (g_stat (src, &st) == 0) {
         if (st.st_mtime > cst.st_mtime) {
            *why = WHY_CHANGED;
            cat = CAT_STALE;
         }
      } else if ((arc = archive_of (src, &st))) {
         /* GImageView keeps the members of archives: old if the archive is
            newer */
         if (st.st_mtime > cst.st_mtime) {
            *why = WHY_ARCHIVE_CHANGED;
            cat = CAT_STALE;
         }
         g_free (arc);
      } else if (looks_unmounted (w, src)) {
         *why = WHY_UNMOUNTED;
         cat = CAT_UNMOUNTED;
      } else {
         *why = WHY_GONE;
         cat = CAT_MISSING;
      }
   }

   if (cat >= 0) *source = src;
   else g_free (src);
   return cat;
}


static void
look_at (Work *w, const gchar *cache, gboolean fd, gint64 size)
{
   gint why;
   gchar *source;
   gint cat = classify (w, cache, fd, &why, &source);

   g_mutex_lock (&w->lock);
   w->checked++;
   w->checked_bytes += size;
   if (cat >= 0) {
      Found *f = g_new0 (Found, 1);
      f->cat = cat;
      f->why = why;
      f->fd = fd;
      f->source = source;
      f->cache = g_strdup (cache);
      f->bytes = size;
      g_ptr_array_add (w->found, f);
   } else {
      g_free (source);
   }
   g_mutex_unlock (&w->lock);
}


/* the .png files in dir (recursive: and below, not following links) */
static void
walk (Work *w, const gchar *dir, gboolean fd, gboolean recursive)
{
   GDir *d = g_dir_open (dir, 0, NULL);
   const gchar *name;

   if (!d) return;
   while ((name = g_dir_read_name (d)) && !g_atomic_int_get (&w->cancel)) {
      gchar *path = g_build_filename (dir, name, NULL);
      GStatBuf st;
      if (g_lstat (path, &st) == 0) {
         if (S_ISDIR (st.st_mode)) {
            if (recursive) walk (w, path, fd, TRUE);
         } else if (S_ISREG (st.st_mode) && g_str_has_suffix (name, ".png")) {
            look_at (w, path, fd, st.st_size);
         }
      }
      g_free (path);
   }
   g_dir_close (d);
}


static gpointer
scan_thread (gpointer data)
{
   Work *w = data;
   static const gchar *sizes[] = { "normal", "large", "x-large", "xx-large", NULL };
   gchar *fail;
   GDir *d;
   gint i;

   w->unmounted = unmounted_points ();

   for (i = 0; sizes[i] && !g_atomic_int_get (&w->cancel); i++) {
      gchar *dir = g_build_filename (w->fd_dir, sizes[i], NULL);
      walk (w, dir, TRUE, FALSE);
      g_free (dir);
   }

   /* fail/<program>: the thumbnails programs could not make */
   fail = g_build_filename (w->fd_dir, "fail", NULL);
   d = g_dir_open (fail, 0, NULL);
   if (d) {
      const gchar *name;
      while ((name = g_dir_read_name (d)) && !g_atomic_int_get (&w->cancel)) {
         gchar *dir = g_build_filename (fail, name, NULL);
         GStatBuf st;
         if (g_lstat (dir, &st) == 0 && S_ISDIR (st.st_mode))
            walk (w, dir, TRUE, FALSE);
         g_free (dir);
      }
      g_dir_close (d);
   }
   g_free (fail);

   if (!g_atomic_int_get (&w->cancel))
      walk (w, w->gimv_dir, FALSE, TRUE);

   g_mutex_lock (&w->lock);
   w->done = TRUE;
   g_mutex_unlock (&w->lock);
   work_unref (w);
   return NULL;
}


/* folders of ~/.gimv/thumbnail left empty, up to it */
static void
remove_empty_dirs (Work *w, const gchar *cache)
{
   gchar *dir = g_path_get_dirname (cache);

   while (path_is_under (dir, w->gimv_dir) && strcmp (dir, w->gimv_dir)) {
      gchar *up;
      if (g_rmdir (dir) != 0) break;   /* not empty */
      up = g_path_get_dirname (dir);
      g_free (dir);
      dir = up;
   }
   g_free (dir);
}


static gpointer
delete_thread (gpointer data)
{
   Work *w = data;
   guint i;

   w->unmounted = unmounted_points ();
   for (i = 0; i < w->to_delete->len; i++) {
      Found *f = g_ptr_array_index (w->to_delete, i);
      gchar *source;
      gint why;
      gint cat = classify (w, f->cache, f->fd, &why, &source);
      g_free (source);

      if (cat != f->cat) {
         /* made again, the image is back, ...: kept */
         g_ptr_array_add (w->kept_paths, g_strdup (f->cache));
      } else if (g_unlink (f->cache) != 0 && errno != ENOENT) {
         w->failed++;
      } else {
         g_ptr_array_add (w->deleted, g_strdup (f->cache));
         w->deleted_bytes += f->bytes;
         if (!f->fd) remove_empty_dirs (w, f->cache);
      }
   }

   g_mutex_lock (&w->lock);
   w->done = TRUE;
   g_mutex_unlock (&w->lock);
   work_unref (w);
   return NULL;
}


/******************************************************************************
 *  window
 ******************************************************************************/

static const gchar *
cat_name (gint cat)
{
   switch (cat) {
   case CAT_MISSING:   return _("The image is not there any more");
   case CAT_STALE:     return _("The image was changed (old thumbnails)");
   case CAT_PLACE:     return _("In places not kept (trash, /tmp, caches, archives)");
   default:            return _("On disks or networks not connected now");
   }
}


static const gchar *
cat_tip (gint cat)
{
   switch (cat) {
   case CAT_MISSING:
      return _("The image was deleted, moved or renamed.");
   case CAT_STALE:
      return _("The image (or its archive) was changed after the thumbnail was made.  "
               "A new thumbnail is made when it is shown.");
   case CAT_PLACE:
      return _("Images in the trash, in /tmp or /var/tmp, in a thumbnail cache, and, "
               "in the freedesktop.org cache, members of archives (named as files "
               "that are not there).  Their thumbnails are not kept any more.");
   default:
      return _("The images seem to be on a disk or a network share that is not "
               "connected now (or a network place, which can not be checked).  "
               "They may be there again when it is connected, so they are not "
               "checked at first.");
   }
}


static const gchar *
why_text (gint why)
{
   switch (why) {
   case WHY_GONE:            return _("Not there");
   case WHY_CHANGED:         return _("Changed");
   case WHY_ARCHIVE_CHANGED: return _("Archive changed");
   case WHY_TRASH:           return _("Trash");
   case WHY_TEMP:            return _("Temporary folder");
   case WHY_CACHE:           return _("Thumbnail cache");
   case WHY_IN_ARCHIVE:      return _("In an archive");
   case WHY_UNMOUNTED:       return _("Not connected");
   default:                  return _("Network");
   }
}


/* by the image, then the cache file */
static gint
compare_rows (gconstpointer a, gconstpointer b, gpointer data)
{
   GimvRow *ra = (GimvRow *) a, *rb = (GimvRow *) b;
   gint r = g_strcmp0 (gimv_row_peek_string (ra, COL_SOURCE),
                       gimv_row_peek_string (rb, COL_SOURCE));
   return r ? r : g_strcmp0 (gimv_row_peek_string (ra, COL_CACHE),
                             gimv_row_peek_string (rb, COL_CACHE));
}


static GimvRow *
row_of_found (Found *f)
{
   gchar *size = g_format_size (f->bytes);
   const gchar *type = f->fd ? "freedesktop.org" : "GImageView";
   gchar *type_fail = NULL;
   GimvRow *row;

   /* fail/<program>: what the program could not make */
   if (f->fd && strstr (f->cache, "/fail/"))
      type = type_fail = g_strdup_printf ("%s (%s)", "freedesktop.org", _("failed"));

   row = gimv_row_new (N_COLS, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                       G_TYPE_STRING, G_TYPE_STRING, G_TYPE_INT64);
   gimv_row_set (row,
                 COL_SOURCE, f->source,
                 COL_WHY,    why_text (f->why),
                 COL_TYPE,   type,
                 COL_SIZE,   size,
                 COL_CACHE,  f->cache,
                 COL_BYTES,  f->bytes,
                 -1);
   g_free (size);
   g_free (type_fail);
   return row;
}


static gint
compare_rows_p (gconstpointer a, gconstpointer b)
{
   return compare_rows (*(GimvRow **) a, *(GimvRow **) b, NULL);
}


/* the found ones into the lists, kept in order: merged and put in at once
   (one change of each list, not one for each row) */
static void
add_found (CleanWin *cw, GPtrArray *found)
{
   GPtrArray *add[N_CATS];
   guint i;
   gint c;

   if (!found->len) return;
   for (c = 0; c < N_CATS; c++) add[c] = g_ptr_array_new_with_free_func (g_object_unref);
   for (i = 0; i < found->len; i++) {
      Found *f = g_ptr_array_index (found, i);
      g_ptr_array_add (add[f->cat], row_of_found (f));
      cw->n[f->cat]++;
      cw->bytes[f->cat] += f->bytes;
   }

   for (c = 0; c < N_CATS; c++) {
      GListModel *m = G_LIST_MODEL (cw->stores[c]);
      guint n_old = g_list_model_get_n_items (m), a = 0, b = 0;
      GPtrArray *merged;

      if (!add[c]->len) {
         g_ptr_array_unref (add[c]);
         continue;
      }
      g_ptr_array_sort (add[c], compare_rows_p);
      merged = g_ptr_array_sized_new (n_old + add[c]->len);
      while (a < n_old || b < add[c]->len) {
         GimvRow *ra = a < n_old ? gimv_row_store_peek (m, a) : NULL;
         GimvRow *rb = b < add[c]->len ? g_ptr_array_index (add[c], b) : NULL;
         if (ra && (!rb || compare_rows (ra, rb, NULL) <= 0)) {
            g_ptr_array_add (merged, ra);
            a++;
         } else {
            g_ptr_array_add (merged, rb);
            b++;
         }
      }
      /* the old rows are referenced by the store until the splice; take
         references for the splice */
      for (i = 0; i < merged->len; i++) g_object_ref (g_ptr_array_index (merged, i));
      g_list_store_splice (cw->stores[c], 0, n_old, merged->pdata, merged->len);
      for (i = 0; i < merged->len; i++) g_object_unref (g_ptr_array_index (merged, i));
      g_ptr_array_unref (merged);
      g_ptr_array_unref (add[c]);
   }
}


static void
update_counts (CleanWin *cw)
{
   gint i;

   for (i = 0; i < N_CATS; i++) {
      gchar *size = g_format_size (cw->bytes[i]);
      gchar *text = g_strdup_printf (_("%d (%s)"), cw->n[i], size);
      gtk_label_set_text (GTK_LABEL (cw->counts[i]), text);
      g_free (text);
      g_free (size);
   }
}


static void
checked_total (CleanWin *cw, gint *n, gint64 *bytes)
{
   gint i;

   *n = 0;
   *bytes = 0;
   for (i = 0; i < N_CATS; i++) {
      if (!gtk_check_button_get_active (GTK_CHECK_BUTTON (cw->checks[i]))) continue;
      *n += cw->n[i];
      *bytes += cw->bytes[i];
   }
}


static void
update_buttons (CleanWin *cw)
{
   gint n;
   gint64 bytes;
   gboolean busy = cw->scan || cw->del;

   checked_total (cw, &n, &bytes);
   gtk_widget_set_sensitive (cw->btn_delete, !busy && n > 0);
   gtk_widget_set_sensitive (cw->btn_again, !busy);
}


static void
set_status (CleanWin *cw, const gchar *text)
{
   gtk_label_set_text (GTK_LABEL (cw->status), text ? text : "");
}


static gchar *
summary_text (CleanWin *cw, guint64 checked, gint64 checked_bytes, gboolean done)
{
   gchar *all = g_format_size (checked_bytes);
   gint i, n = 0;
   gint64 bytes = 0;
   gchar *found, *text, *count;

   for (i = 0; i < N_CATS; i++) {
      n += cw->n[i];
      bytes += cw->bytes[i];
   }
   count = g_strdup_printf ("%" G_GUINT64_FORMAT, checked);

   found = g_format_size (bytes);
   text = g_strdup_printf (done
                           ? _("Looked at %s thumbnails (%s): %d not wanted (%s).")
                           : _("Looking at the thumbnails... %s (%s): %d not wanted (%s)."),
                           count, all, n, found);
   g_free (count);
   g_free (all);
   g_free (found);
   return text;
}


static gboolean
cb_scan_timer (gpointer data)
{
   CleanWin *cw = data;
   Work *w = cw->scan;
   GPtrArray *found;
   guint64 checked;
   gint64 checked_bytes;
   gboolean done;
   gchar *text;

   if (!w) {
      cw->timer = 0;
      return G_SOURCE_REMOVE;
   }

   g_mutex_lock (&w->lock);
   found = w->found;
   w->found = g_ptr_array_new_with_free_func ((GDestroyNotify) found_free);
   checked = w->checked;
   checked_bytes = w->checked_bytes;
   done = w->done;
   g_mutex_unlock (&w->lock);

   add_found (cw, found);
   g_ptr_array_unref (found);
   update_counts (cw);

   text = summary_text (cw, checked, checked_bytes, done);
   set_status (cw, text);
   g_free (text);

   if (!done) return G_SOURCE_CONTINUE;

   work_unref (w);
   cw->scan = NULL;
   cw->timer = 0;
   update_buttons (cw);
   return G_SOURCE_REMOVE;
}


static void
clear_lists (CleanWin *cw)
{
   gint i;

   for (i = 0; i < N_CATS; i++) {
      g_list_store_remove_all (cw->stores[i]);
      cw->n[i] = 0;
      cw->bytes[i] = 0;
   }
   update_counts (cw);
}


static void
start_scan (CleanWin *cw)
{
   GThread *t;

   if (cw->scan || cw->del) return;
   clear_lists (cw);
   cw->scan = work_new ();
   t = g_thread_new ("gimv-thumb-clean", scan_thread, work_ref (cw->scan));
   g_thread_unref (t);
   if (!cw->timer) cw->timer = g_timeout_add (250, cb_scan_timer, cw);
   set_status (cw, _("Looking at the thumbnails..."));
   update_buttons (cw);
}


static gboolean
cb_delete_timer (gpointer data)
{
   CleanWin *cw = data;
   Work *w = cw->del;
   GHashTable *gone;
   gboolean done;
   gchar *size, *text;
   GString *msg;
   gint i;

   if (!w) {
      cw->timer = 0;
      return G_SOURCE_REMOVE;
   }
   g_mutex_lock (&w->lock);
   done = w->done;
   g_mutex_unlock (&w->lock);
   if (!done) return G_SOURCE_CONTINUE;

   /* take the deleted out of the lists, and the kept (of another kind now,
      or wanted: shown as they are by Look Again) */
   gone = g_hash_table_new (g_str_hash, g_str_equal);
   for (i = 0; i < (gint) w->deleted->len; i++)
      g_hash_table_add (gone, g_ptr_array_index (w->deleted, i));
   for (i = 0; i < (gint) w->kept_paths->len; i++)
      g_hash_table_add (gone, g_ptr_array_index (w->kept_paths, i));
   for (i = 0; i < N_CATS; i++) {
      GListModel *m = G_LIST_MODEL (cw->stores[i]);
      guint j, n = g_list_model_get_n_items (m);
      GPtrArray *left = g_ptr_array_new_with_free_func (g_object_unref);
      for (j = 0; j < n; j++) {
         GimvRow *row = gimv_row_store_peek (m, j);
         if (g_hash_table_contains (gone, gimv_row_peek_string (row, COL_CACHE))) {
            cw->n[i]--;
            cw->bytes[i] -= g_value_get_int64 (gimv_row_peek_value (row, COL_BYTES));
         } else {
            g_ptr_array_add (left, g_object_ref (row));
         }
      }
      /* at once (one change of the list) */
      if (left->len != n)
         g_list_store_splice (cw->stores[i], 0, n, left->pdata, left->len);
      g_ptr_array_unref (left);
   }
   g_hash_table_unref (gone);
   update_counts (cw);

   size = g_format_size (w->deleted_bytes);
   msg = g_string_new (NULL);
   g_string_printf (msg, _("Deleted %u thumbnails (%s)."), w->deleted->len, size);
   if (w->kept_paths->len) {
      g_string_append_c (msg, ' ');
      g_string_append_printf (msg, _("%u were kept, as they had changed (made again, "
                                     "the image back, ...); Look Again shows them as "
                                     "they are now."), w->kept_paths->len);
   }
   if (w->failed) {
      g_string_append_c (msg, ' ');
      g_string_append_printf (msg, _("%u could not be deleted."), w->failed);
   }
   text = g_string_free (msg, FALSE);
   set_status (cw, text);
   g_free (text);
   g_free (size);

   work_unref (w);
   cw->del = NULL;
   cw->timer = 0;
   update_buttons (cw);
   return G_SOURCE_REMOVE;
}


static void
start_delete (CleanWin *cw)
{
   GThread *t;
   gint i;

   if (cw->scan || cw->del) return;

   cw->del = work_new ();
   cw->del->to_delete = g_ptr_array_new_with_free_func ((GDestroyNotify) found_free);
   cw->del->deleted = g_ptr_array_new_with_free_func (g_free);
   cw->del->kept_paths = g_ptr_array_new_with_free_func (g_free);

   for (i = 0; i < N_CATS; i++) {
      GListModel *m = G_LIST_MODEL (cw->stores[i]);
      guint j, n = g_list_model_get_n_items (m);
      if (!gtk_check_button_get_active (GTK_CHECK_BUTTON (cw->checks[i]))) continue;
      for (j = 0; j < n; j++) {
         GimvRow *row = gimv_row_store_peek (m, j);
         Found *f = g_new0 (Found, 1);
         f->cat = i;
         f->cache = g_strdup (gimv_row_peek_string (row, COL_CACHE));
         f->fd = !path_is_under (f->cache, cw->del->gimv_dir);
         f->bytes = g_value_get_int64 (gimv_row_peek_value (row, COL_BYTES));
         g_ptr_array_add (cw->del->to_delete, f);
      }
   }

   t = g_thread_new ("gimv-thumb-clean-del", delete_thread, work_ref (cw->del));
   g_thread_unref (t);
   if (!cw->timer) cw->timer = g_timeout_add (200, cb_delete_timer, cw);
   set_status (cw, _("Deleting the thumbnails..."));
   update_buttons (cw);
}


static void
cb_delete_answer (GObject *source, GAsyncResult *res, gpointer data)
{
   gint button = gtk_alert_dialog_choose_finish (GTK_ALERT_DIALOG (source), res, NULL);

   if (button != 1 || !the_win) return;   /* the window may be gone */
   start_delete (the_win);
}


static void
cb_delete (GtkButton *b, CleanWin *cw)
{
   static const gchar *buttons[] = { N_("_Cancel"), N_("_Delete"), NULL };
   const gchar *labels[3];
   GtkAlertDialog *dialog;
   GString *detail;
   gchar *size;
   gint n, i;
   gint64 bytes;

   checked_total (cw, &n, &bytes);
   if (n < 1) return;

   size = g_format_size (bytes);
   detail = g_string_new (NULL);
   for (i = 0; i < N_CATS; i++) {
      gchar *s;
      if (!gtk_check_button_get_active (GTK_CHECK_BUTTON (cw->checks[i])) || !cw->n[i])
         continue;
      s = g_format_size (cw->bytes[i]);
      g_string_append_printf (detail, "%s: %d (%s)\n", cat_name (i), cw->n[i], s);
      g_free (s);
   }
   g_string_append (detail, _("\nThey can not be taken back, but thumbnails are made "
                              "again when they are needed.  Only the thumbnail "
                              "files are deleted, not the images."));

   labels[0] = _(buttons[0]);
   labels[1] = _(buttons[1]);
   labels[2] = NULL;
   dialog = gtk_alert_dialog_new (_("Delete %d thumbnails (%s)?"), n, size);
   gtk_alert_dialog_set_detail (dialog, detail->str);
   gtk_alert_dialog_set_buttons (dialog, labels);
   gtk_alert_dialog_set_cancel_button (dialog, 0);
   gtk_alert_dialog_set_default_button (dialog, 0);
   gtk_alert_dialog_choose (dialog, GTK_WINDOW (cw->window), NULL, cb_delete_answer, NULL);
   g_object_unref (dialog);
   g_string_free (detail, TRUE);
   g_free (size);
}


static void
cb_again (GtkButton *b, CleanWin *cw)
{
   start_scan (cw);
}


static void
cb_check_toggled (GtkCheckButton *check, CleanWin *cw)
{
   update_buttons (cw);
}


static void
cb_row_selected (GtkListBox *box, GtkListBoxRow *row, CleanWin *cw)
{
   gchar name[8];

   if (!row) return;
   g_snprintf (name, sizeof (name), "%d", gtk_list_box_row_get_index (row));
   gtk_stack_set_visible_child_name (GTK_STACK (cw->stack), name);
}


static void
cb_destroy (GtkWidget *window, CleanWin *cw)
{
   gint i;

   if (cw->timer) g_source_remove (cw->timer);
   if (cw->scan) {
      g_atomic_int_set (&cw->scan->cancel, 1);
      work_unref (cw->scan);
   }
   /* a deletion goes on to the end in its thread */
   if (cw->del) work_unref (cw->del);
   for (i = 0; i < N_CATS; i++) g_object_unref (cw->stores[i]);
   g_free (cw);
   if (the_win == cw) the_win = NULL;
}


static GtkWidget *
cell_setup (gpointer data)
{
   GtkWidget *label = gtk_label_new (NULL);
   gint col = GPOINTER_TO_INT (data);
   gtk_label_set_xalign (GTK_LABEL (label), col == COL_SIZE ? 1.0 : 0.0);
   if (col == COL_SOURCE || col == COL_CACHE)
      gtk_label_set_ellipsize (GTK_LABEL (label), PANGO_ELLIPSIZE_MIDDLE);
   return label;
}


static void
cell_bind (GtkWidget *cell, GimvRow *row, GtkListItem *item, gpointer data)
{
   gint col = GPOINTER_TO_INT (data);
   const gchar *text = gimv_row_peek_string (row, col);
   gtk_label_set_text (GTK_LABEL (gimv_cell_get_content (cell)), text ? text : "");
   gtk_widget_set_tooltip_text (cell, (col == COL_SOURCE || col == COL_CACHE) ? text : NULL);
}


static GtkWidget *
list_new (GListStore *store)
{
   static const struct { const gchar *title; gint col, width; } cols[] = {
      { N_("Image"),           COL_SOURCE, 340 },
      { N_("Why"),             COL_WHY,    0   },
      { N_("Cache"),           COL_TYPE,   0   },
      { N_("Size"),            COL_SIZE,   0   },
      { N_("Thumbnail File"),  COL_CACHE,  260 },
   };
   GtkWidget *tree, *scroll;
   guint i;

   tree = gimv_column_view_new (G_LIST_MODEL (g_object_ref (store)), GTK_SELECTION_MULTIPLE);
   for (i = 0; i < G_N_ELEMENTS (cols); i++) {
      GtkColumnViewColumn *c
         = gimv_column_view_append (GTK_COLUMN_VIEW (tree), _(cols[i].title),
                                    gimv_cell_factory_new (cell_setup, cell_bind,
                                                           GINT_TO_POINTER (cols[i].col),
                                                           NULL, FALSE));
      gtk_column_view_column_set_resizable (c, TRUE);
      if (cols[i].width > 0) gtk_column_view_column_set_fixed_width (c, cols[i].width);
   }
   gimv_list_view_enable_search (tree, COL_SOURCE, NULL, NULL);

   scroll = gtk_scrolled_window_new ();
   gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scroll), tree);
   gtk_scrolled_window_set_has_frame (GTK_SCROLLED_WINDOW (scroll), TRUE);
   gtk_widget_set_vexpand (scroll, TRUE);
   gtk_widget_set_hexpand (scroll, TRUE);
   return scroll;
}


void
gimv_thumb_clean_open (GtkWindow *parent)
{
   CleanWin *cw;
   GtkWidget *vbox, *hbox, *label, *b;
   gchar *text, *fd_dir;
   gint i;

   if (the_win) {
      gtk_window_present (GTK_WINDOW (the_win->window));
      return;
   }

   cw = the_win = g_new0 (CleanWin, 1);
   for (i = 0; i < N_CATS; i++) cw->stores[i] = gimv_row_store_new ();

   cw->window = gtk_window_new ();
   gtk_window_set_title (GTK_WINDOW (cw->window), _("Clean Up Thumbnail Caches"));
   gtk_window_set_default_size (GTK_WINDOW (cw->window), 960, 560);
   if (parent) gtk_window_set_transient_for (GTK_WINDOW (cw->window), parent);
   g_signal_connect (cw->window, "destroy", G_CALLBACK (cb_destroy), cw);

   vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
   gtk_widget_set_margin_start (vbox, 8);
   gtk_widget_set_margin_end (vbox, 8);
   gtk_widget_set_margin_top (vbox, 8);
   gtk_widget_set_margin_bottom (vbox, 8);
   gtk_window_set_child (GTK_WINDOW (cw->window), vbox);

   fd_dir = g_build_filename (g_get_user_cache_dir (), "thumbnails", NULL);
   text = g_strdup_printf (_("Thumbnails not wanted any more in the caches gimv writes "
                             "(%s: freedesktop.org, ~/%s: GImageView).  Check the kinds "
                             "to delete; a kind is listed when it is selected."),
                           fd_dir, GIMV_CACHE_DIR);
   label = gtk_label_new (text);
   g_free (text);
   g_free (fd_dir);
   gtk_label_set_wrap (GTK_LABEL (label), TRUE);
   gtk_label_set_xalign (GTK_LABEL (label), 0.0);
   gtk_box_append (GTK_BOX (vbox), label);

   /* the kinds */
   cw->rows = gtk_list_box_new ();
   gtk_list_box_set_selection_mode (GTK_LIST_BOX (cw->rows), GTK_SELECTION_BROWSE);
   cw->stack = gtk_stack_new ();
   for (i = 0; i < N_CATS; i++) {
      GtkWidget *row_box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
      gchar name[8];

      cw->checks[i] = gtk_check_button_new_with_label (cat_name (i));
      gtk_check_button_set_active (GTK_CHECK_BUTTON (cw->checks[i]), i != CAT_UNMOUNTED);
      g_signal_connect (cw->checks[i], "toggled", G_CALLBACK (cb_check_toggled), cw);
      gtk_box_append (GTK_BOX (row_box), cw->checks[i]);

      cw->counts[i] = gtk_label_new (NULL);
      gtk_label_set_xalign (GTK_LABEL (cw->counts[i]), 1.0);
      gtk_widget_set_hexpand (cw->counts[i], TRUE);
      gtk_box_append (GTK_BOX (row_box), cw->counts[i]);

      gtk_widget_set_tooltip_text (row_box, cat_tip (i));
      gtk_widget_set_margin_top (row_box, 2);
      gtk_widget_set_margin_bottom (row_box, 2);
      gtk_widget_set_margin_end (row_box, 6);
      gtk_list_box_append (GTK_LIST_BOX (cw->rows), row_box);

      g_snprintf (name, sizeof (name), "%d", i);
      gtk_stack_add_named (GTK_STACK (cw->stack), list_new (cw->stores[i]), name);
   }
   gtk_widget_add_css_class (cw->rows, "boxed-list");
   g_signal_connect (cw->rows, "row-selected", G_CALLBACK (cb_row_selected), cw);
   gtk_box_append (GTK_BOX (vbox), cw->rows);
   gtk_box_append (GTK_BOX (vbox), cw->stack);

   cw->status = gtk_label_new (NULL);
   gtk_label_set_xalign (GTK_LABEL (cw->status), 0.0);
   gtk_label_set_wrap (GTK_LABEL (cw->status), TRUE);
   gtk_box_append (GTK_BOX (vbox), cw->status);

   hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
   cw->btn_delete = gtk_button_new_with_label (_("Delete the Checked..."));
   g_signal_connect (cw->btn_delete, "clicked", G_CALLBACK (cb_delete), cw);
   gtk_box_append (GTK_BOX (hbox), cw->btn_delete);
   cw->btn_again = gtk_button_new_with_label (_("Look Again"));
   g_signal_connect (cw->btn_again, "clicked", G_CALLBACK (cb_again), cw);
   gtk_box_append (GTK_BOX (hbox), cw->btn_again);
   b = gtk_button_new_with_label (_("Close"));
   g_signal_connect_swapped (b, "clicked", G_CALLBACK (gtk_window_destroy), cw->window);
   gtk_widget_set_hexpand (b, TRUE);
   gtk_widget_set_halign (b, GTK_ALIGN_END);
   gtk_box_append (GTK_BOX (hbox), b);
   gtk_box_append (GTK_BOX (vbox), hbox);

   gtk_list_box_select_row (GTK_LIST_BOX (cw->rows),
                            gtk_list_box_get_row_at_index (GTK_LIST_BOX (cw->rows), 0));
   update_counts (cw);
   gtk_window_present (GTK_WINDOW (cw->window));
   start_scan (cw);
}


/******************************************************************************
 *  Tools > Clear All Caches (the GImageView cache)
 *
 *  Counts ~/.gimv/thumbnail in a thread, asks once with the number and the
 *  size (Cancel by default), and deletes all under it in a thread.  The
 *  folder itself is left.  Before, the plugin asked "Delete ...?" and
 *  "... is not empty" with the focus on Yes, and deleted in the main loop.
 ******************************************************************************/

typedef struct {
   GtkWindow *parent;     /* weak */
   gchar     *dir;
   guint      files;
   gint64     bytes;
   guint      failed;
} ClearJob;

static gboolean clearing = FALSE;


static void
clear_job_free (ClearJob *job)
{
   if (job->parent)
      g_object_remove_weak_pointer (G_OBJECT (job->parent), (gpointer *) &job->parent);
   g_free (job->dir);
   g_free (job);
}


/* files (not following links) and their size; with remove, deleted too,
   and the folders under dir */
static void
clear_walk (ClearJob *job, const gchar *dir, gboolean remove)
{
   GDir *d = g_dir_open (dir, 0, NULL);
   const gchar *name;

   if (!d) return;
   while ((name = g_dir_read_name (d))) {
      gchar *path = g_build_filename (dir, name, NULL);
      GStatBuf st;
      if (g_lstat (path, &st) == 0) {
         if (S_ISDIR (st.st_mode)) {
            clear_walk (job, path, remove);
            if (remove && g_rmdir (path) != 0) job->failed++;
         } else if (!remove) {
            job->files++;
            if (S_ISREG (st.st_mode)) job->bytes += st.st_size;
         } else if (g_unlink (path) == 0) {
            job->files++;
            if (S_ISREG (st.st_mode)) job->bytes += st.st_size;
         } else {
            job->failed++;
         }
      }
      g_free (path);
   }
   g_dir_close (d);
}


static void
clear_count_thread (GTask *task, gpointer src, gpointer data, GCancellable *c)
{
   ClearJob *job = data;
   clear_walk (job, job->dir, FALSE);
   g_task_return_boolean (task, TRUE);
}


static void
clear_delete_thread (GTask *task, gpointer src, gpointer data, GCancellable *c)
{
   ClearJob *job = data;
   job->files = 0;
   job->bytes = 0;
   clear_walk (job, job->dir, TRUE);
   g_task_return_boolean (task, TRUE);
}


static void
clear_message (GtkWindow *parent, const gchar *message, const gchar *detail)
{
   GtkAlertDialog *dialog = gtk_alert_dialog_new ("%s", message);
   const gchar *labels[] = { _("Close"), NULL };
   if (detail) gtk_alert_dialog_set_detail (dialog, detail);
   gtk_alert_dialog_set_buttons (dialog, labels);
   gtk_alert_dialog_show (dialog, parent);
   g_object_unref (dialog);
}


static void
cb_clear_deleted (GObject *src, GAsyncResult *res, gpointer data)
{
   ClearJob *job = g_task_get_task_data (G_TASK (res));
   gchar *size = g_format_size (job->bytes);
   gchar *text = g_strdup_printf (_("Deleted %u thumbnail files (%s)."), job->files, size);
   gchar *detail = job->failed
      ? g_strdup_printf (_("%u could not be deleted."), job->failed) : NULL;

   clear_message (job->parent, text, detail);
   g_free (detail);
   g_free (text);
   g_free (size);
   clearing = FALSE;
}


static void
cb_clear_answer (GObject *source, GAsyncResult *res, gpointer data)
{
   ClearJob *job = data;
   gint button = gtk_alert_dialog_choose_finish (GTK_ALERT_DIALOG (source), res, NULL);
   GTask *task;

   if (button != 1) {
      clear_job_free (job);
      clearing = FALSE;
      return;
   }
   task = g_task_new (NULL, NULL, cb_clear_deleted, NULL);
   g_task_set_task_data (task, job, (GDestroyNotify) clear_job_free);
   g_task_run_in_thread (task, clear_delete_thread);
   g_object_unref (task);
}


static void
cb_clear_counted (GObject *src, GAsyncResult *res, gpointer data)
{
   ClearJob *job = g_task_get_task_data (G_TASK (res));
   ClearJob *ask;
   GtkAlertDialog *dialog;
   const gchar *labels[3];
   gchar *size, *detail;

   if (!job->files) {
      clear_message (job->parent, _("There are no thumbnails in the cache."), job->dir);
      clearing = FALSE;
      return;
   }

   /* the job goes on to the answer (the task frees its own copy) */
   ask = g_new0 (ClearJob, 1);
   ask->dir = g_strdup (job->dir);
   ask->parent = job->parent;
   if (ask->parent)
      g_object_add_weak_pointer (G_OBJECT (ask->parent), (gpointer *) &ask->parent);

   size = g_format_size (job->bytes);
   detail = g_strdup_printf (_("All the %u files (%s) in %s are deleted.  They can not "
                               "be taken back, but thumbnails are made again when they "
                               "are needed.  The images are not deleted.\n\n"
                               "To delete only the thumbnails not wanted any more, use "
                               "Tools > Clean Up Thumbnail Caches..."),
                             job->files, size, job->dir);
   labels[0] = _("_Cancel");
   labels[1] = _("_Delete");
   labels[2] = NULL;
   dialog = gtk_alert_dialog_new (_("Delete all the thumbnails of the GImageView cache?"));
   gtk_alert_dialog_set_detail (dialog, detail);
   gtk_alert_dialog_set_buttons (dialog, labels);
   gtk_alert_dialog_set_cancel_button (dialog, 0);
   gtk_alert_dialog_set_default_button (dialog, 0);
   gtk_alert_dialog_choose (dialog, ask->parent, NULL, cb_clear_answer, ask);
   g_object_unref (dialog);
   g_free (detail);
   g_free (size);
}


void
gimv_thumb_clean_clear_all (GtkWindow *parent)
{
   ClearJob *job;
   GTask *task;

   if (clearing) return;
   clearing = TRUE;

   job = g_new0 (ClearJob, 1);
   job->dir = g_build_filename (g_getenv ("HOME") ? g_getenv ("HOME")
                                : g_get_home_dir (), GIMV_CACHE_DIR, NULL);
   job->parent = parent;
   if (parent) g_object_add_weak_pointer (G_OBJECT (parent), (gpointer *) &job->parent);

   task = g_task_new (NULL, NULL, cb_clear_counted, NULL);
   g_task_set_task_data (task, job, (GDestroyNotify) clear_job_free);
   g_task_run_in_thread (task, clear_count_thread);
   g_object_unref (task);
}
