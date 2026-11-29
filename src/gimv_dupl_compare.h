/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: the window comparing two images of a group of the duplicate
 * images (A and B): side by side, one after the other, a divider or the
 * differences (gimv_compare_view.c), what they are, and to keep or delete
 * them (the marks of the window of the duplicates).  Also on its own, for
 * any two images put in it (gimv_dupl_compare_open_files ()).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef __GIMV_DUPL_COMPARE_H__
#define __GIMV_DUPL_COMPARE_H__

#include <gtk/gtk.h>

typedef struct {
   gchar   *path;
   gint     width, height;    /* as shown; 0: unknown */
   goffset  size;
   gint     quality;          /* JPEG; <= 0: not known or not JPEG */
   gchar   *date;
   gchar   *note;             /* how it differs from the first; may be NULL */
} GimvDuplCompareItem;

void gimv_dupl_compare_item_free (gpointer item);

typedef struct {
   /* marked to delete */
   gboolean      (*get_delete)  (const gchar *path, gpointer data);
   void          (*set_delete)  (const gchar *path, gboolean del, gpointer data);
   /* a small picture shown while it is read (a new reference); may be NULL */
   GdkPaintable *(*placeholder) (const gchar *path, gpointer data);
} GimvDuplCompareHost;

GtkWidget *gimv_dupl_compare_new           (GtkWindow                 *parent,
                                            const GimvDuplCompareHost *host,
                                            gpointer                   data);
/* the members of the group (GimvDuplCompareItem *: the array is taken), A
 * and B of them */
void       gimv_dupl_compare_set_items     (GtkWidget                 *window,
                                            GPtrArray                 *items,
                                            guint                      a,
                                            guint                      b);
/* the marks were changed in the window of the duplicates */
void       gimv_dupl_compare_marks_changed (GtkWidget                 *window);

/* the window on its own ([Tools | Compare Images...]): A and B put in by a
 * drop or [Open...] (two at most of the paths given at first: may be
 * NULL); no marks, no group */
GtkWidget *gimv_dupl_compare_open_files    (GtkWindow                 *parent,
                                            GList                     *paths);

#endif /* __GIMV_DUPL_COMPARE_H__ */
