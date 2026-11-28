/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: the information of the image shown in the image window: a
 * panel at its right (the data and notes of the thumbnail window and the
 * EXIF data) and, in full screen, a summary over the image.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef __GIMV_INFO_PANEL_H__
#define __GIMV_INFO_PANEL_H__

#include "gimageview.h"
#include "gimv_image_info.h"

/* the panel (a widget); it follows gimv_info_panel_set_info () */
GtkWidget *gimv_info_panel_new      (void);
void       gimv_info_panel_set_info (GtkWidget     *panel,
                                     GimvImageInfo *info);

/* the summary of an image: its name, and the camera, the lens and how it
 * was taken (EXIF) on a second line when they are known; free it */
gchar     *gimv_info_panel_summary  (GimvImageInfo *info);

/* its window is closed: it does nothing more (the notebook removes its
   pages while it goes; a panel never shown was never unrealized) */
void       gimv_info_panel_shutdown (GtkWidget     *panel);

#endif /* __GIMV_INFO_PANEL_H__ */
