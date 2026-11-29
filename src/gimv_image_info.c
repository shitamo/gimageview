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
 * $Id: gimv_image_info.c,v 1.6 2004/09/21 08:44:32 makeinu Exp $
 */

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gimv_bookmark.h"
#include "gimageview.h"

#include "charset.h"
#include "fileutil.h"
#include "fr-archive.h"
#include "gfileutil.h"
#include "gimv_comment.h"
#ifdef ENABLE_INDEX
#  include "gimv_index.h"
#endif
#include "gimv_anim.h"
#include "gimv_image.h"
#include "gimv_image_info.h"
#include "gimv_mime_types.h"
#include "gimv_thumb.h"
#include "gimv_thumb_cache.h"
#include "prefs.h"


static GHashTable *gimv_image_info_table = NULL;
static GHashTable *comment_table    = NULL;
static GHashTable *archive_table    = NULL;
static GHashTable *link_table       = NULL;


/******************************************************************************
 *
 *   Private Functions.
 *
 ******************************************************************************/
static GimvImageInfo *
gimv_image_info_new (const gchar *filename)
{
   GimvImageInfo *info;

   info = g_new0 (GimvImageInfo, 1);
   g_return_val_if_fail (info, NULL);

   info->filename     = g_strdup (filename);
   info->format       = gimv_image_detect_type_by_ext (filename);
   info->width        = -1;
   info->height       = -1;
   info->depth        = -1;
   info->flags        = 0;

   info->ref_count = 1;

   return info;
}


/******************************************************************************
 *
 *   Public Functions.
 *
 ******************************************************************************/

/* like gimv_image_info_get () with the stat already known (from the image
 * index): nothing is read from the disk */
GimvImageInfo *
gimv_image_info_get_with_stat (const gchar *filename, const struct stat *st)
{
   GimvImageInfo *info;

   g_return_val_if_fail (filename && st, NULL);

   if (!gimv_image_info_table)
      gimv_image_info_table = g_hash_table_new (g_str_hash, g_str_equal);

   info = g_hash_table_lookup (gimv_image_info_table, filename);
   if (info) {
      if (info->flags & GIMV_IMAGE_INFO_STAT_LATER_FLAG) {
         info->st = *st;
         info->flags &= ~GIMV_IMAGE_INFO_STAT_LATER_FLAG;
      } else if (info->st.st_size != st->st_size || info->st.st_mtime != st->st_mtime) {
         info->st.st_size  = st->st_size;
         info->st.st_mtime = st->st_mtime;
         info->width = -1;
         info->height = -1;
         info->flags &= ~GIMV_IMAGE_INFO_SYNCED_FLAG;
      }
      return gimv_image_info_ref (info);
   }

   info = gimv_image_info_new (filename);
   if (!info) return NULL;
   info->st = *st;
   g_hash_table_insert (gimv_image_info_table, info->filename, info);
   return info;
}


const struct stat gimv_image_info_stat_later = { .st_mode = S_IFREG | 0644 };


GimvImageInfo *
gimv_image_info_get_stat_later (const gchar *filename)
{
   GimvImageInfo *info;

   g_return_val_if_fail (filename, NULL);

   if (!gimv_image_info_table)
      gimv_image_info_table = g_hash_table_new (g_str_hash, g_str_equal);

   info = g_hash_table_lookup (gimv_image_info_table, filename);
   if (info) return gimv_image_info_ref (info);

   info = gimv_image_info_new (filename);
   if (!info) return NULL;
   info->st = gimv_image_info_stat_later;
   info->flags |= GIMV_IMAGE_INFO_STAT_LATER_FLAG;
   g_hash_table_insert (gimv_image_info_table, info->filename, info);
   return info;
}


gboolean
gimv_image_info_set_stat (GimvImageInfo *info, const struct stat *st)
{
   g_return_val_if_fail (info && st, FALSE);

   if (!(info->flags & GIMV_IMAGE_INFO_STAT_LATER_FLAG)) return FALSE;
   info->st = *st;
   info->flags &= ~GIMV_IMAGE_INFO_STAT_LATER_FLAG;
   return TRUE;
}


GimvImageInfo *
gimv_image_info_get (const gchar *filename)
{
   GimvImageInfo *info;
   struct stat st;

   g_return_val_if_fail (filename, NULL);

   if (!gimv_image_info_table) {
      gimv_image_info_table = g_hash_table_new (g_str_hash, g_str_equal);
   }

   info = g_hash_table_lookup (gimv_image_info_table, filename);
   if (!info) {
      if (!file_exists (filename)) return NULL;
      info = gimv_image_info_new (filename);
      if (!info) return NULL;
      stat (filename, &info->st);
      g_hash_table_insert (gimv_image_info_table, info->filename, info);
   } else {
      if (stat (filename, &st)) return NULL;
      if (info->flags & GIMV_IMAGE_INFO_STAT_LATER_FLAG) {
         info->st = st;
         info->flags &= ~GIMV_IMAGE_INFO_STAT_LATER_FLAG;
      } else if (info->st.st_size != st.st_size
          || info->st.st_mtime != st.st_mtime
          || info->st.st_ctime != st.st_ctime)
      {
         info->st = st;
         info->width = -1;
         info->height = -1;
         info->flags &= ~GIMV_IMAGE_INFO_SYNCED_FLAG;
      }
      gimv_image_info_ref (info);
   }

   return info;
}


GimvImageInfo *
gimv_image_info_get_url (const gchar *url)
{
   GimvImageInfo *info;

   g_return_val_if_fail (url, NULL);

   if (!gimv_image_info_table) {
      gimv_image_info_table = g_hash_table_new (g_str_hash, g_str_equal);
   }

   info = g_hash_table_lookup (gimv_image_info_table, url);
   if (!info) {
      info = gimv_image_info_new (url);
      if (!info) return NULL;
      info->flags |= GIMV_IMAGE_INFO_URL_FLAG;
      g_hash_table_insert (gimv_image_info_table, info->filename, info);
   } else {
      gimv_image_info_ref (info);
   }

   return info;
}


GimvImageInfo *
gimv_image_info_get_with_archive (const gchar *filename,
                                  FRArchive   *archive,
                                  struct stat *st)
{
   GimvImageInfo *info;
   gchar buf[MAX_PATH_LEN];

   g_return_val_if_fail (filename, NULL);
   g_return_val_if_fail (archive, NULL);

   if (!gimv_image_info_table)
      gimv_image_info_table = g_hash_table_new (g_str_hash, g_str_equal);

   if (!archive_table)
      archive_table = g_hash_table_new (g_direct_hash, g_direct_equal);

   g_snprintf (buf, MAX_PATH_LEN, "%s/%s", archive->filename, filename);

   info = g_hash_table_lookup (gimv_image_info_table, buf);
   if (info && g_hash_table_lookup (archive_table, info) == archive) {
      /* the same name twice in the archive: each entry of the list of the
         command holds a reference (unref_with_archive () each) */
      info->ref_count++;
   } else {
      /* new, or of an archive object of the same file opened before and
         still held (the preview, the pages read first): that one stays
         its archive's, this one is the new archive's (before, the old
         info was given without a reference: freed twice, a crash when a
         tab of the archive was closed) */
      gpointer orig_key = NULL, old = NULL;

      info = gimv_image_info_new (filename);
      if (g_hash_table_lookup_extended (gimv_image_info_table, buf, &orig_key, &old))
         g_hash_table_insert (gimv_image_info_table, orig_key, info);
      else
         g_hash_table_insert (gimv_image_info_table, g_strdup (buf), info);
      g_hash_table_insert (archive_table, info, archive);
   }

   if (st)
      info->st = *st;

   info->flags |= GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG;

   return info;
}


GimvImageInfo *
gimv_image_info_lookup (const gchar *filename)
{
   GimvImageInfo *info;

   info = g_hash_table_lookup (gimv_image_info_table, filename);

   if (info)
      gimv_image_info_ref (info);

   return info;
}


void
gimv_image_info_finalize (GimvImageInfo *info)
{
   guint num;
   gchar buf[MAX_PATH_LEN];

   g_return_if_fail (info);

   /* remove data from hash table */
   if (info->flags & GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG) {
      gchar *orig_key;
      GimvImageInfo *value;
      gboolean success = FALSE;
      FRArchive *archive = g_hash_table_lookup (archive_table, info);

      if (archive) {
         g_snprintf (buf, MAX_PATH_LEN, "%s/%s",
                     archive->filename, info->filename);
         success = g_hash_table_lookup_extended (gimv_image_info_table, buf,
                                                 (gpointer) &orig_key,
                                                 (gpointer) &value);
         g_hash_table_remove (archive_table, info);
      }
      /* only if the name is still this one's (not that of a newer info of
         the archive opened again) */
      if (success && value == info) {
         g_hash_table_remove (gimv_image_info_table, buf);
         g_free (orig_key);
      }
   } else if (g_hash_table_lookup (gimv_image_info_table, info->filename) == info) {
      g_hash_table_remove (gimv_image_info_table, info->filename);
   }

   gimv_image_info_set_comment (info, NULL);
   gimv_image_info_set_link (info, NULL);

   if (info->filename) {
      g_free (info->filename);
      info->filename = NULL;
   }
   g_free (info);

   /* destroy hash table if needed */
   num = g_hash_table_size (gimv_image_info_table);
   if (num < 1) {
      g_hash_table_destroy (gimv_image_info_table);
      gimv_image_info_table = NULL;
   }
}


GimvImageInfo *
gimv_image_info_ref (GimvImageInfo *info)
{
   g_return_val_if_fail (info, NULL);

   info->ref_count++;

   if (info->flags & GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG) {
      FRArchive *archive = g_hash_table_lookup (archive_table, info);
      if (archive)
         fr_archive_ref (archive);
   }

   return info;
}


void
gimv_image_info_unref (GimvImageInfo *info)
{
   FRArchive *archive = NULL;

   g_return_if_fail (info);

   if (info->flags & GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG)
      archive = g_hash_table_lookup (archive_table, info);

   info->ref_count--;

   if (info->ref_count < 1) {
      gimv_image_info_finalize (info);
   }

   if (archive)
      fr_archive_unref (FR_ARCHIVE (archive));
}


/* used by fr-command */
void
gimv_image_info_unref_with_archive (GimvImageInfo *info)
{
   g_return_if_fail (info);

   info->ref_count--;
   /* info->archive = NULL; */

   if (info->ref_count < 1)
      gimv_image_info_finalize (info);
}


void
gimv_image_info_set_size (GimvImageInfo *info, gint width, gint height)
{
   g_return_if_fail (info);

   if (info->flags & GIMV_IMAGE_INFO_SYNCED_FLAG) return;

   info->width  = width;
   info->height = height;
}


void
gimv_image_info_set_comment (GimvImageInfo *info, GimvComment *comment)
{
   GimvComment *prev;

   g_return_if_fail (info);

   if (!comment_table)
      comment_table = g_hash_table_new (g_direct_hash, g_direct_equal);

   prev = g_hash_table_lookup (comment_table, info);
   if (prev) {
      g_hash_table_remove (comment_table, info);
      /* comment_unref (prev); */
   }

   if (comment) {
      /* comment_ref (comment); */
      g_hash_table_insert (comment_table, info, comment);
   }
}


GimvComment *
gimv_image_info_get_comment (GimvImageInfo *info)
{
   g_return_val_if_fail (info, NULL);

   if (!comment_table) return NULL;
   return g_hash_table_lookup (comment_table, info);
}


void
gimv_image_info_set_link (GimvImageInfo *info, const gchar *link)
{
   gchar *old_link;

   g_return_if_fail (info);

   if (!link_table)
      link_table = g_hash_table_new (g_direct_hash, g_direct_equal);

   old_link = g_hash_table_lookup (link_table, info);
   if (old_link) {
      g_hash_table_remove (link_table, info);
      g_free (old_link);
   }

   if (link && *link)
      g_hash_table_insert (link_table, info, g_strdup (link));
}


FRArchive *
gimv_image_info_get_archive (GimvImageInfo *info)
{
   g_return_val_if_fail (info, NULL);

   if (!archive_table) return NULL;
   return g_hash_table_lookup (archive_table, info);
}


void
gimv_image_info_set_flags (GimvImageInfo *info, GimvImageInfoFlags flags)
{
   g_return_if_fail (info);

   if (!(info->flags & GIMV_IMAGE_INFO_SYNCED_FLAG)
       || (flags & GIMV_IMAGE_INFO_SYNCED_FLAG))
   {
      info->flags |= flags;
   }
}


void
gimv_image_info_unset_flags (GimvImageInfo *info, GimvImageInfoFlags flags)
{
   g_return_if_fail (info);

   if (!(info->flags & GIMV_IMAGE_INFO_SYNCED_FLAG)
       || (flags & GIMV_IMAGE_INFO_SYNCED_FLAG))
   {
      info->flags &= ~flags;
   }
}


gboolean
gimv_image_info_is_dir (GimvImageInfo *info)
{
   g_return_val_if_fail (info, FALSE);

   /* the stat taken with the info (or from the image index); the sort
    * functions ask this for every comparison */
   if (info->st.st_mode)
      return S_ISDIR (info->st.st_mode);

   if (isdir (gimv_image_info_get_path (info)))
      return TRUE;

   return FALSE;
}


gchar *
gimv_image_info_get_local_path (GimvImageInfo *info)
{
   g_return_val_if_fail (info, NULL);

   /* the path of an archive member is relative to the archive
      ("sub/movie.mp4"); a player would look for it in the current
      directory ("Resource not found") */
   if (gimv_image_info_need_temp_file (info))
      return gimv_image_info_get_temp_file (info);

   return g_strdup (gimv_image_info_get_path (info));
}


gchar *
gimv_image_info_get_display_name (GimvImageInfo *info, const gchar *filename)
{
   gchar *name, *tmp;

   g_return_val_if_fail (filename, NULL);

   name = gimv_filename_to_internal (filename);
   if (!name) name = g_strdup (filename);

   if (info && !gimv_image_info_is_in_archive (info)
       && gimv_image_info_is_dir (info)
       && !g_str_has_suffix (name, "/"))
   {
      tmp = g_strconcat (name, "/", NULL);
      g_free (name);
      name = tmp;
   }

   return name;
}


static gchar *
name_note_text (const gchar *charset, const gchar *bytes)
{
   if (charset && *charset)
      return g_strdup_printf (_("The file name is not in UTF-8: shown as %s (guessed).\n"
                                "Its bytes: %s"), charset, bytes);
   return g_strdup_printf (_("The file name is not in UTF-8 and could not be read: "
                             "its bytes are shown as %%XX.\n"
                             "Its bytes: %s"), bytes);
}


gboolean
gimv_image_info_get_name_note (GimvImageInfo *info, gchar **note)
{
   const gchar *path;
   gboolean guessed = FALSE;

   if (note) *note = NULL;
   g_return_val_if_fail (info, FALSE);
   path = gimv_image_info_get_path (info);
   if (!path) return FALSE;

   if (gimv_image_info_is_in_archive (info)) {
      FRArchive *archive = gimv_image_info_get_archive (info);
      GHashTable *notes = archive ? g_object_get_data (G_OBJECT (archive),
                                                       GIMV_ARCHIVE_NAME_NOTES) : NULL;
      const gchar *value = notes ? g_hash_table_lookup (notes, path) : NULL;
      const gchar *tab;

      if (!value || !(tab = strchr (value, '\t'))) return FALSE;
      guessed = tab > value;
      if (note) {
         gchar *cs = g_strndup (value, tab - value);
         *note = name_note_text (cs, tab + 1);
         g_free (cs);
      }
   } else {
      const gchar *base = fileutil_basename (path);
      CharsetNameKind kind;
      const gchar *cs;
      gchar *text = charset_to_internal_full (base, conf.charset_filename,
                                              conf.charset_auto_detect_fn,
                                              conf.charset_filename_mode, &kind, &cs);
      g_free (text);
      if (kind == CHARSET_NAME_PLAIN) return FALSE;
      guessed = kind == CHARSET_NAME_GUESSED;
      if (note) {
         gchar *bytes = charset_escape_bytes (base, -1);
         *note = name_note_text (guessed ? cs : NULL, bytes);
         g_free (bytes);
      }
   }
   return guessed;
}


gboolean
gimv_image_info_is_archive (GimvImageInfo *info)
{
   g_return_val_if_fail (info, FALSE);

   if (fr_archive_utils_get_file_name_ext (gimv_image_info_get_path (info)))
      return TRUE;

   return FALSE;
}


gboolean
gimv_image_info_is_in_archive (GimvImageInfo *info)
{
   g_return_val_if_fail (info, FALSE);

   if (info->flags & GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG)
      return TRUE;
   else
      return FALSE;
}


gboolean
gimv_image_info_is_url (GimvImageInfo *info)
{
   g_return_val_if_fail (info, FALSE);

   if (info->flags & GIMV_IMAGE_INFO_URL_FLAG)
      return TRUE;
   else
      return FALSE;
}


gboolean
gimv_image_info_is_animation (GimvImageInfo *info)
{
   g_return_val_if_fail (info, FALSE);  

   if (info->flags & GIMV_IMAGE_INFO_ANIMATION_FLAG)
      return TRUE;

   return FALSE;
}


gboolean
gimv_image_info_is_movie (GimvImageInfo *info)
{
   const gchar *ext;
   const gchar *type;

   g_return_val_if_fail (info, FALSE);

   if ((info->flags & GIMV_IMAGE_INFO_MOVIE_FLAG)
       || (info->flags & GIMV_IMAGE_INFO_MRL_FLAG))
   {
      return TRUE;
   }

   ext  = fileutil_get_extention (info->filename);
   type = gimv_mime_types_get_type_from_ext (ext);

   if (type 
       && (!g_ascii_strncasecmp (type, "video", 5))
       && g_ascii_strcasecmp (type, "video/x-mng")) /* FIXME!! */
   {
      return TRUE;
   }

   return FALSE;
}


gboolean
gimv_image_info_is_audio (GimvImageInfo *info)
{
   const gchar *ext;
   const gchar *type;

   g_return_val_if_fail (info, FALSE);

   ext  = gimv_mime_types_get_extension (info->filename);
   type = gimv_mime_types_get_type_from_ext (ext);

   if (type && !g_ascii_strncasecmp (type, "audio", 5))
      return TRUE;

   return FALSE;
}


gboolean
gimv_image_info_is_same (GimvImageInfo *info1, GimvImageInfo *info2)
{
   FRArchive *arc1 = NULL, *arc2 = NULL;

   g_return_val_if_fail (info1, FALSE);
   g_return_val_if_fail (info2, FALSE);
   g_return_val_if_fail (info1->filename && *info1->filename, FALSE);
   g_return_val_if_fail (info2->filename && *info2->filename, FALSE);

   if (strcmp (info1->filename, info2->filename))
      return FALSE;

   if (!(info1->flags & GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG)
       && !(info2->flags & GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG))
   {
      return TRUE;
   }

   if (archive_table) {
      arc1 = g_hash_table_lookup (archive_table, info1);
      arc2 = g_hash_table_lookup (archive_table, info2);
   }

   if (arc1 && arc1->filename && *arc1->filename
       && arc2 && arc2->filename && *arc2->filename
       && !strcmp (arc1->filename, arc2->filename))
   {
      return TRUE;
   }

   return FALSE;
}


const gchar *
gimv_image_info_get_path (GimvImageInfo *info)
{
   g_return_val_if_fail (info, NULL);

   return info->filename;
}


gchar *
gimv_image_info_get_path_with_archive (GimvImageInfo *info)
{
   FRArchive *arc;

   g_return_val_if_fail (info, NULL);

   if (!(info->flags & GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG))
      return g_strdup (info->filename);

   arc = g_hash_table_lookup (archive_table, info);
   g_return_val_if_fail (arc, NULL);

   return g_strconcat (arc->filename, "/", info->filename, NULL);
}


const gchar *
gimv_image_info_get_archive_path (GimvImageInfo *info)
{
   FRArchive *arc;

   g_return_val_if_fail (info, NULL);
   g_return_val_if_fail (info->flags & GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG,
                         NULL);

   arc = g_hash_table_lookup (archive_table, info);

   return arc->filename;
}


gboolean
gimv_image_info_need_temp_file (GimvImageInfo *info)
{
   g_return_val_if_fail (info, FALSE);

   if (gimv_image_info_is_in_archive (info))
      return TRUE;
   else
      return FALSE;
}


gchar *
gimv_image_info_get_temp_file_path (GimvImageInfo *info)
{
   FRArchive *archive;
   gchar *temp_dir;
   gchar *filename, buf[MAX_PATH_LEN];

   g_return_val_if_fail (info, NULL);
   g_return_val_if_fail (archive_table, FALSE);

   archive = g_hash_table_lookup (archive_table, info);
   g_return_val_if_fail (archive, NULL);

   filename = info->filename;

   temp_dir = g_object_get_data (G_OBJECT (archive), "temp-dir");

   g_return_val_if_fail (temp_dir && *temp_dir, NULL);

   g_snprintf (buf, MAX_PATH_LEN, "%s/%s",
               temp_dir, filename);

   return g_strdup (buf);
}


gchar *
gimv_image_info_get_temp_file (GimvImageInfo *info)
{
   gboolean success;
   gchar *filename;

   /* load the image */
   if (!gimv_image_info_need_temp_file (info))
      return NULL;

   filename = gimv_image_info_get_temp_file_path (info);
   g_return_val_if_fail (filename, NULL);

   if (file_exists (filename)) {
      return filename;
   }

   success = gimv_image_info_extract_archive (info);
   if (success)
      return filename;

   g_free (filename);
   return NULL;
}


/*
 *  FIXME!!
 *  If archive was already destroyed, create FRArchive object first.
 *  To detect whether archive was destroyed or not, check info->archive.
 *  When archive is destroyed, fr-archive class will set this value to NULL
 *  by using gimv_image_info_unref_with_archive ().
 */
gboolean
gimv_image_info_extract_archive (GimvImageInfo *info)
{
   FRArchive *archive;
   GList *filelist = NULL;
   gchar *temp_dir;
   gchar *filename, *temp_file, buf[MAX_PATH_LEN];
   GHashTable *failed;

   g_return_val_if_fail (info, FALSE);
   g_return_val_if_fail (archive_table, FALSE);

   archive = g_hash_table_lookup (archive_table, info);
   g_return_val_if_fail (archive, FALSE);

   filename = info->filename;

   temp_dir = g_object_get_data (G_OBJECT (archive), "temp-dir");

   g_return_val_if_fail (temp_dir && *temp_dir, FALSE);

   g_snprintf (buf, MAX_PATH_LEN, "%s/%s",
               temp_dir, filename);
   temp_file = buf;

   /* a member that could not be extracted is not tried again (each try
      would tell the error again: a thumbnail view asks many times) */
   failed = g_object_get_data (G_OBJECT (archive), "gimv-failed-members");
   if (failed && g_hash_table_contains (failed, filename))
      return FALSE;

   /* the archive kept while it is waited for (a tab closed meanwhile would
      take it, and its "done" that ends the wait: see fileload.c) */
   g_object_ref (archive);

   /* another member being extracted (the thumbnails): after it, not
      given up (the preview stayed on the image before, whatever page was
      chosen while the thumbnails were made) */
   while (!file_exists (temp_file) && archive->process->running)
      g_main_context_iteration (NULL, TRUE);

   if (!file_exists (temp_file) && !archive->process->running) {
      ensure_dir_exists (temp_dir);
      filelist = g_list_append (filelist, filename);

      fr_archive_extract (archive, filelist, temp_dir,
                          FALSE, TRUE, FALSE);

      gimv_main ();   /* will be quited by callback function
                        of archive (see fileload.c) */

      if (!file_exists (temp_file)) {
         if (!failed) {
            failed = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
            g_object_set_data_full (G_OBJECT (archive), "gimv-failed-members",
                                    failed, (GDestroyNotify) g_hash_table_destroy);
         }
         g_hash_table_add (failed, g_strdup (filename));
      }
   }

   {
      gboolean ok = file_exists (temp_file);
      g_object_unref (archive);
      return ok;
   }
}


GimvIO *
gimv_image_info_get_gio (GimvImageInfo *info)
{
   gboolean need_temp;
   const gchar *filename;
   gchar *temp_file = NULL;
   GimvIO *gio = NULL;

   g_return_val_if_fail (info, NULL);

   need_temp = gimv_image_info_need_temp_file (info);
   if (need_temp) {
      temp_file = gimv_image_info_get_temp_file (info);
      filename = temp_file;
   } else {
      filename = gimv_image_info_get_path (info);
   }

   if (filename)
      gio = gimv_io_new (filename, "rb");

   g_free (temp_file);

   return gio;
}


const gchar *
gimv_image_info_get_format (GimvImageInfo *info)
{
   g_return_val_if_fail (info, NULL);

   return info->format;
}


void
gimv_image_info_get_image_size (GimvImageInfo *info,
                           gint *width_ret, gint *height_ret)
{
   g_return_if_fail (width_ret && height_ret);
   *width_ret = -1;
   *height_ret = -1;

   g_return_if_fail (info);

   *width_ret  = info->width;
   *height_ret = info->height;
}


/* FIXME */
gboolean
gimv_image_info_rename_image (GimvImageInfo *info, const gchar *filename)
{
   struct stat st;
   gboolean success;
   gchar *cache_type;
   gchar *src_cache_path, *dest_cache_path;
   gchar *src_comment, *dest_comment;

   g_return_val_if_fail (info, FALSE);
   g_return_val_if_fail (info->filename, FALSE);
   g_return_val_if_fail (!(info->flags & GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG),
                         FALSE);
   g_return_val_if_fail (filename, FALSE);

   /* rename the file */
   success = !rename(info->filename, filename);
   if (!success) return FALSE;

   /* rename cache */
   src_cache_path = gimv_thumb_find_thumbcache (gimv_image_info_get_path (info),
                                                &cache_type);
   if (src_cache_path) {
      dest_cache_path
         = gimv_thumb_cache_get_path (filename, cache_type);
      if (rename (src_cache_path, dest_cache_path) < 0)
         g_print (_("Failed to rename cache file: %s\n"), filename);
      g_free (src_cache_path);
      g_free (dest_cache_path);
   }

   /* rename comment */
   src_comment = gimv_comment_find_file (gimv_image_info_get_path (info));
   if (src_comment) {
      dest_comment = gimv_comment_get_path (filename);
      if (rename (src_comment, dest_comment) < 0)
         g_print (_("Failed to rename comment file: %s\n"), dest_comment);
      g_free (src_comment);
      g_free (dest_comment);      
   }

   /* the bookmark goes with it */
   gimv_bookmark_move (info->filename, filename);

   if (stat (filename, &st)) return FALSE;
   info->st = st;
   g_free (info->filename);
   info->filename = (gchar *) g_strdup (filename);

   return success;
}


const gchar *
gimv_image_info_get_date_taken (GimvImageInfo *info, gchar buf[32])
{
   struct tm tm;
   time_t t;

   g_return_val_if_fail (info, NULL);
#ifdef ENABLE_INDEX
   if (!(info->flags & (GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG | GIMV_IMAGE_INFO_MRL_FLAG))) {
      const gchar *d = gimv_index_date_of (gimv_image_info_get_path (info));
      if (d) return d;
   }
#endif
   t = info->st.st_mtime;
   if (!t || !localtime_r (&t, &tm)) return NULL;
   strftime (buf, 32, "%Y-%m-%d %H:%M:%S", &tm);
   return buf;
}
