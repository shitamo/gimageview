/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: two pictures to compare by eye (A and B): side by side, one
 * after the other at the same place, a divider between them, or where they
 * differ.  Zooming and moving one moves the other alike: the same part of
 * the picture is shown in both, whatever their sizes.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#ifndef __GIMV_COMPARE_VIEW_H__
#define __GIMV_COMPARE_VIEW_H__

#include <gtk/gtk.h>

G_BEGIN_DECLS

#define GIMV_TYPE_COMPARE_VIEW (gimv_compare_view_get_type ())
G_DECLARE_FINAL_TYPE (GimvCompareView, gimv_compare_view, GIMV, COMPARE_VIEW, GtkWidget)

typedef enum {
   GIMV_COMPARE_SIDE,     /* side by side (or one over the other) */
   GIMV_COMPARE_BLINK,    /* A or B at the same place */
   GIMV_COMPARE_SWIPE,    /* A left of a divider, B right of it */
   GIMV_COMPARE_DIFF,     /* where they differ */
   GIMV_COMPARE_N_MODES
} GimvCompareMode;

GtkWidget *gimv_compare_view_new        (void);

/* the picture of A (0) or B (1): a file read in a thread; the placeholder
 * (a small picture: may be NULL) is shown meanwhile at the size given (as
 * shown: 0 if unknown) */
void       gimv_compare_view_set_file   (GimvCompareView *cv,
                                         gint             which,
                                         const gchar     *path,
                                         gint             width,
                                         gint             height,
                                         GdkPaintable    *placeholder);
/* A (0) or B (1) at a point: its pane side by side, otherwise the left
   or the right half */
gint       gimv_compare_view_which_at   (GimvCompareView *cv,
                                         gdouble          x,
                                         gdouble          y);
/* told where A (0) or B (1) has no file (NULL: nothing) */
void       gimv_compare_view_set_empty_text (GimvCompareView *cv,
                                             gint             which,
                                             const gchar     *text);
/* the pixels of the picture of A (0) or B (1) once it is read */
gboolean   gimv_compare_view_get_pixels (GimvCompareView *cv,
                                         gint             which,
                                         gint            *width,
                                         gint            *height);
/* A and B change places (their pictures are kept) */
void       gimv_compare_view_swap       (GimvCompareView *cv);

void            gimv_compare_view_set_mode (GimvCompareView *cv,
                                            GimvCompareMode  mode);
GimvCompareMode gimv_compare_view_get_mode (GimvCompareView *cv);

/* each picture at its own pixels (otherwise B as large as A) */
void       gimv_compare_view_set_actual (GimvCompareView *cv,
                                         gboolean         actual);
void       gimv_compare_view_fit        (GimvCompareView *cv);
void       gimv_compare_view_zoom_by    (GimvCompareView *cv,
                                         gdouble          factor);
/* A at 100 % */
void       gimv_compare_view_zoom_100   (GimvCompareView *cv);
gdouble    gimv_compare_view_get_zoom   (GimvCompareView *cv);

/* BLINK: B shown (otherwise A); every 0.6 seconds, by itself */
void       gimv_compare_view_set_blink_b    (GimvCompareView *cv,
                                             gboolean         b);
gboolean   gimv_compare_view_get_blink_b    (GimvCompareView *cv);
void       gimv_compare_view_set_blink_auto (GimvCompareView *cv,
                                             gboolean         on);

/* DIFF: how strongly the differences are shown (1 .. 32); over A
 * (otherwise the differences only, on black) */
void       gimv_compare_view_set_diff_gain (GimvCompareView *cv,
                                            gdouble          gain);
void       gimv_compare_view_set_diff_over (GimvCompareView *cv,
                                            gboolean         over);

/* the signal "changed": the zoom, the mode or what is shown changed */

G_END_DECLS

#endif /* __GIMV_COMPARE_VIEW_H__ */
