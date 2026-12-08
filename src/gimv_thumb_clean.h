/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: the window cleaning up the thumbnail caches.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef __GIMV_THUMB_CLEAN_H__
#define __GIMV_THUMB_CLEAN_H__

#include <gtk/gtk.h>

void gimv_thumb_clean_open      (GtkWindow *parent);
void gimv_thumb_clean_clear_all (GtkWindow *parent);

#endif /* __GIMV_THUMB_CLEAN_H__ */
