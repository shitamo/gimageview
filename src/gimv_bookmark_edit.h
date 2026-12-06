/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: bookmarking images (the popover with the note).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef __GIMV_BOOKMARK_EDIT_H__
#define __GIMV_BOOKMARK_EDIT_H__

#include <gtk/gtk.h>

#include "gimv_image_info.h"

/* shows a popover on parent (pointing to rect, NULL: all of it) to
 * bookmark the images (paths: gchar *) with a note: Save adds them (or
 * changes the note), Cancel (Esc) changes nothing; when all of them are
 * bookmarked already, a button removes them instead */
void   gimv_bookmark_edit            (GtkWidget          *parent,
                                      const GdkRectangle *rect,
                                      GList              *paths);
/* the paths of a list of GimvImageInfo that can be bookmarked (images, not
 * folders or the files in an archive); free with g_list_free_full (g_free) */
GList *gimv_bookmark_paths_of_infos  (GList              *infos);
/* whether the file of info is bookmarked (a file a bookmark can be on:
   not a folder, an archive, a member of one or a stream) */
gboolean gimv_bookmark_has_info      (GimvImageInfo      *info);

#endif /* __GIMV_BOOKMARK_EDIT_H__ */
