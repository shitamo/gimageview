/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: what scripts ask the gimv running to do (gimv-ctl), on the
 * session bus: the files renamed, found in the index, ... as gimv does
 * them (the tags, notes, bookmarks and thumbnails go with a file, the
 * index follows), with the same care (nothing overwritten).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef __GIMV_CTL_H__
#define __GIMV_CTL_H__

#define GIMV_CTL_BUS_NAME   "org.gimageview.GImageView"
#define GIMV_CTL_PATH       "/org/gimageview/GImageView"
#define GIMV_CTL_INTERFACE  "org.gimageview.GImageView.Ctl"

/* the exit status of gimv-ctl */
enum {
   GIMV_CTL_OK          = 0,
   GIMV_CTL_FAILED      = 1,   /* some (or all) could not be done */
   GIMV_CTL_USAGE       = 2,   /* the command or its arguments are wrong */
   GIMV_CTL_NOT_RUNNING = 3,   /* gimv is not running (gimv-ctl itself) */
   GIMV_CTL_CANCELLED   = 4,   /* [Cancel] in gimv */
   GIMV_CTL_NOT_HERE    = 5,   /* a gimv on another display, or with other
                                  settings: the second gimv starts */
};

/* gimv answers gimv-ctl from now (one gimv: the first one) */
void gimv_ctl_init (void);

/* gives "open ARGUMENT..." to the gimv running (a second gimv started):
   its exit status, or -1 when no gimv (that knows "open") answers */
int  gimv_ctl_forward (char **argv);

/* the display and the settings folder of this gimv (g_free ()) */
char *gimv_ctl_display_name (void);
char *gimv_ctl_config_dir   (void);

#endif /* __GIMV_CTL_H__ */
