/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: the list of new names of "gimv-ctl rename-list": a line a
 * file, the path now and the new name separated by a tab (more columns are
 * left alone); empty lines and lines starting with "#" are left out.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef __GIMV_CTL_LIST_H__
#define __GIMV_CTL_LIST_H__

#include <glib.h>

typedef enum {
   GIMV_CTL_ROW_OK,          /* to be renamed */
   GIMV_CTL_ROW_SAME,        /* the new name is the name now (or none): left */
   GIMV_CTL_ROW_NO_NAME,     /* the line has no new name (no tab) */
   GIMV_CTL_ROW_MISSING,     /* the file is not there */
   GIMV_CTL_ROW_BAD_NAME,    /* ".", "..", ... */
   GIMV_CTL_ROW_OTHER_DIR,   /* the new path is in another folder */
   /* found when they are checked together (gimv_rename_plan_check) */
   GIMV_CTL_ROW_EXISTS,      /* a file there has the name */
   GIMV_CTL_ROW_TWICE,       /* another file gets the name too */
   GIMV_CTL_ROW_ROUND,       /* the names go round (a swap) */
} GimvCtlRowState;

typedef struct {
   guint            line;      /* of the list (1-); 0: not of a list */
   gchar           *path;      /* absolute */
   gchar           *new_path;  /* absolute; NULL: not known */
   GimvCtlRowState  state;
} GimvCtlRow;

void        gimv_ctl_row_free       (gpointer row);

/* one file: path (relative to cwd) and the new name (or a path in the same
 * folder) */
GimvCtlRow *gimv_ctl_row_new        (const gchar *path,
                                     const gchar *new_name,
                                     const gchar *cwd,
                                     guint        line);

/* the rows of the list (GimvCtlRow) */
GPtrArray  *gimv_ctl_list_parse     (const gchar *text,
                                     const gchar *cwd);

/* the word of a state, for scripts: "ok", "same", "exists", ... */
const gchar *gimv_ctl_row_state_word (GimvCtlRowState state);

#endif /* __GIMV_CTL_LIST_H__ */
