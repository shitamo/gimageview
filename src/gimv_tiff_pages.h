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

#ifndef __GIMV_TIFF_PAGES_H__
#define __GIMV_TIFF_PAGES_H__

#include <glib.h>

/* the name ends with .tif or .tiff */
gboolean gimv_tiff_pages_ext   (const gchar *path);

/* the pages of a TIFF file (its images but the reduced ones, the
 * thumbnails), counted up to max (0: all, up to a limit); 0 when it is
 * not a TIFF file.  Only the headers of the images are read. */
guint    gimv_tiff_pages_count (const gchar *path, guint max);

/* a TIFF file of two or more pages (opened as an archive, its pages in a
 * tab); remembered by the path, the size and the time of the file */
gboolean gimv_tiff_pages_many  (const gchar *path);

/* the pages of a TIFF file of two or more pages (0 for one page, or not
   a TIFF file); remembered as gimv_tiff_pages_many () */
guint    gimv_tiff_pages_number (const gchar *path);

#endif /* __GIMV_TIFF_PAGES_H__ */
