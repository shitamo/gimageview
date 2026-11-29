/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView image index: editing the tags of images.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef __GIMV_INDEX_TAGS_H__
#define __GIMV_INDEX_TAGS_H__

#include <gtk/gtk.h>

/* the dialog to edit the tags of the images (a list of GimvImageInfo) */
void gimv_index_edit_tags (GtkWindow *parent, GList *infos);

/* the same for the images in dir and the folders in it (looked for in a
 * worker thread first) */
/* the tags of from added to to (from is a copy deleted); TRUE: to changed */
gboolean gimv_index_tags_merge (const gchar *from, const gchar *to);
/* the tags put on an image (GPtrArray of strings; "person/NAME" too) */
GPtrArray *gimv_index_tags_read (const gchar *path);
/* written as the dialog writes them; FALSE: too many, or not a file */
gboolean gimv_index_tags_write (const gchar *path, GPtrArray *tags);
void gimv_index_edit_tags_dir (GtkWindow *parent, const gchar *dir);

#endif /* __GIMV_INDEX_TAGS_H__ */
