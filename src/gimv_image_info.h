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
 * $Id: gimv_image_info.h,v 1.2 2003/07/06 16:46:21 makeinu Exp $
 */

#ifndef __GIMV_IMAGE_INFO_H__
#define __GIMV_IMAGE_INFO_H__

#include <sys/stat.h>
#include <unistd.h>

#include "gimageview.h"
#include "gimv_io.h"


typedef enum
{
   GIMV_IMAGE_INFO_SYNCED_FLAG               = 1 << 0,
   GIMV_IMAGE_INFO_DIR_FLAG                  = 1 << 1,
   GIMV_IMAGE_INFO_ARCHIVE_FLAG              = 1 << 2,
   GIMV_IMAGE_INFO_ARCHIVE_MEMBER_FLAG       = 1 << 3,
   GIMV_IMAGE_INFO_ANIMATION_FLAG            = 1 << 5,
   GIMV_IMAGE_INFO_VECTOR_FLAG               = 1 << 6,
   GIMV_IMAGE_INFO_MOVIE_FLAG                = 1 << 7,
   GIMV_IMAGE_INFO_URL_FLAG                  = 1 << 8,
   GIMV_IMAGE_INFO_MRL_FLAG                  = 1 << 9,   /* used by xine */
   /* the size and the dates (st) not read yet (gimv_image_info_get_stat_later ()) */
   GIMV_IMAGE_INFO_STAT_LATER_FLAG           = 1 << 10
} GimvImageInfoFlags;


struct GimvImageInfo_Tag
{
   gchar          *filename;   /* If the file is a member of a archive,
                                  this value sholud be set as relative path. */
   const gchar    *format;
   struct stat     st;

   gint            width;      /* if unknown, value is -1  */
   gint            height;     /* same with above */
   gint            depth;
   /* ColorSpace   color_space; */

   GimvImageInfoFlags  flags;

   /* reference count */
   guint           ref_count;
};


#define GIMV_IMAGE_INFO_STAT_LATER(info) \
   (info ? (info->flags & GIMV_IMAGE_INFO_STAT_LATER_FLAG) != 0 : FALSE)

#define GIMV_IMAGE_INFO_IS_SYNCED(info) \
   (info ? (info->flags & GIMV_IMAGE_INFO_SYNCED_FLAG) : FALSE)


/*
 *  Get GimvImageInfo object for specified file. If file is not exist,
 *  allocate new GimvImageInfo.
 *  To get GimvImageInfo for archive member, simply treat archive as directory.
 */
GimvImageInfo  *gimv_image_info_get                  (const gchar   *filename);
GimvImageInfo  *gimv_image_info_get_with_stat        (const gchar   *filename,
                                                      const struct stat *st);
/* a file whose name is known first (a folder listed in a thread): its stat
   is put by gimv_image_info_set_stat () when read; an info already known
   is given as it is */
GimvImageInfo  *gimv_image_info_get_stat_later      (const gchar   *filename);
/* the stat read; TRUE if it was not known (GIMV_IMAGE_INFO_STAT_LATER) */
gboolean        gimv_image_info_set_stat            (GimvImageInfo *info,
                                                     const struct stat *st);
/* for the known stats of insert_thumb_frames_known (): "read later" */
extern const struct stat gimv_image_info_stat_later; 
GimvImageInfo  *gimv_image_info_get_url              (const gchar   *url);

/*
 *  Same with gimv_image_info_get, but never allocate new GimvImageInfo.
 */
GimvImageInfo  *gimv_image_info_lookup               (const gchar   *filename);

/* setter/getter */
void            gimv_image_info_set_size             (GimvImageInfo *info,
                                                      gint           width,
                                                      gint           height);
void            gimv_image_info_set_comment          (GimvImageInfo *info,
                                                      GimvComment   *comment);
GimvComment    *gimv_image_info_get_comment          (GimvImageInfo *info);
void            gimv_image_info_set_link             (GimvImageInfo *info,
                                                      const gchar   *link);
FRArchive      *gimv_image_info_get_archive          (GimvImageInfo *info);
void            gimv_image_info_set_flags            (GimvImageInfo *info,
                                                      GimvImageInfoFlags flags);
void            gimv_image_info_unset_flags          (GimvImageInfo *info,
                                                      GimvImageInfoFlags flags);

/*  If the object is archive member, return relative path in archive. */
const gchar    *gimv_image_info_get_path             (GimvImageInfo *info);

/*  If the object is archive member, add prefix (archive path). */
gchar          *gimv_image_info_get_path_with_archive(GimvImageInfo *info);

/*  If the object is archive member, return the archive path. */
const gchar    *gimv_image_info_get_archive_path     (GimvImageInfo *info);

gboolean        gimv_image_info_is_dir               (GimvImageInfo *info);
/* filename (or a part of the path) for display, in the internal charset,
   with "/" after directories */
gchar          *gimv_image_info_get_display_name     (GimvImageInfo *info,
                                                      const gchar   *filename);
/* the name of an archive's data: the names of its files not in UTF-8 (see
   libarchive-ext.c) */
#define GIMV_ARCHIVE_NAME_NOTES "gimv-name-notes"
/* the name of info when it is not in UTF-8 (nor in the charset set for
   file names): TRUE if it was read in a charset guessed (shown in italics),
   *note (may be NULL): what to tell about it, for a tooltip and the status
   bar ("The name is not in UTF-8 ...", the bytes as %XX); NULL and FALSE
   for names as they are */
gboolean        gimv_image_info_get_name_note        (GimvImageInfo *info,
                                                      gchar        **note);
/* a file on the disk for programs that read it themselves (movie players):
   archive members are extracted first.  NULL if that failed; g_free () */
gchar          *gimv_image_info_get_local_path       (GimvImageInfo *info);
gboolean        gimv_image_info_is_archive           (GimvImageInfo *info);
gboolean        gimv_image_info_is_in_archive        (GimvImageInfo *info);
gboolean        gimv_image_info_is_url               (GimvImageInfo *info);

gboolean        gimv_image_info_is_animation         (GimvImageInfo *info);
gboolean        gimv_image_info_is_movie             (GimvImageInfo *info);
gboolean        gimv_image_info_is_audio             (GimvImageInfo *info);
gboolean        gimv_image_info_is_same              (GimvImageInfo *info1,
                                                      GimvImageInfo *info2);

gboolean        gimv_image_info_extract_archive      (GimvImageInfo *info);
const gchar    *gimv_image_info_get_format           (GimvImageInfo *info);
void            gimv_image_info_get_image_size       (GimvImageInfo *info,
                                                      gint          *width_ret,
                                                      gint          *height_ret);

gboolean        gimv_image_info_rename_image         (GimvImageInfo *info,
                                                      const gchar   *filename);
gboolean        gimv_image_info_need_temp_file       (GimvImageInfo *info);
gchar          *gimv_image_info_get_temp_file_path   (GimvImageInfo *info);
gchar          *gimv_image_info_get_temp_file        (GimvImageInfo *info);
GimvIO         *gimv_image_info_get_gio              (GimvImageInfo *info);

/*
 *  memory management
 */
void            gimv_image_info_finalize             (GimvImageInfo *info);
GimvImageInfo  *gimv_image_info_ref                  (GimvImageInfo *info);
void            gimv_image_info_unref                (GimvImageInfo *info);


/*
 *  used by fr-command only
 */
GimvImageInfo  *gimv_image_info_get_with_archive     (const gchar   *filename,
                                                      FRArchive     *archive,
                                                      struct stat   *st);
void            gimv_image_info_unref_with_archive   (GimvImageInfo *info);

/* the date taken, "YYYY-MM-DD HH:MM:SS": as the index has it (the date in
 * the comment, EXIF, the name), else the modification time; in buf (32
 * bytes) or a string of the index; NULL for none */
const gchar *gimv_image_info_get_date_taken (GimvImageInfo *info,
                                             gchar          buf[32]);

#endif /* __GIMV_IMAGE_INFO_H__ */
