/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: two pictures to compare by eye.  See gimv_compare_view.h.
 *
 * Where: the view is of the "A space", the pixels of A.  A pixel of B is
 * w[B] / w[A] of them: B is shown as large as A (or, side by side at their
 * own pixels, each at the zoom), and the same part of both at the same
 * place, whatever their sizes.  The pictures are read in threads; their
 * small pictures (of the window of the duplicates) are shown meanwhile.
 * The differences are found in a thread too (B made as large as A), and
 * drawn again in a thread when the strength is changed.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "gimv_compare_view.h"

#include <math.h>
#include <string.h>

#include "gimageview.h"

#define GAP          6       /* between the panes, side by side */
#define DIVIDER_GRAB 8       /* the divider is dragged this near */
#define BLINK_MS     600
#define DIFF_FLOOR   8       /* differences smaller than this: noise (JPEG) */
#define ZOOM_MIN     0.01
#define ZOOM_MAX     64.0

enum { SIG_CHANGED, N_SIGNALS };
static guint signals[N_SIGNALS];

struct _GimvCompareView
{
   GtkWidget        parent;

   /* the pictures: 0 A, 1 B */
   gchar           *path[2];
   GdkPixbuf       *pixbuf[2];     /* read (kept for the differences) */
   GdkTexture      *tex[2];
   GdkPaintable    *ph[2];         /* meanwhile */
   gint             w[2], h[2];    /* as shown; 0: not known yet */
   gboolean         failed[2];
   gchar           *empty_text[2];  /* shown without a file (may be NULL) */
   GCancellable    *cancel[2];

   GimvCompareMode  mode;
   gboolean         actual;
   gboolean         fitting;       /* the zoom follows the size */
   gdouble          z;             /* of A: screen pixels per pixel */
   gdouble          cx, cy;        /* the centre, in the A space */

   gboolean         blink_b;
   guint            blink_id;

   gdouble          swipe;         /* the divider: 0 .. 1 of the width */
   gboolean         drag_divider;
   gdouble          drag_cx, drag_cy;
   gboolean         moved;

   gdouble          px, py;        /* the pointer */

   /* the differences: one byte a pixel of A (GBytes, shared with the
    * threads); the picture of them, for gain and over */
   GBytes          *mask;
   gint             mask_w, mask_h;
   gboolean         mask_busy;
   guint            mask_serial;
   GdkTexture      *diff_tex;
   gdouble          diff_tex_gain;
   gboolean         diff_tex_over;
   gboolean         diff_busy;
   gdouble          gain;
   gboolean         over;
};

G_DEFINE_TYPE (GimvCompareView, gimv_compare_view, GTK_TYPE_WIDGET)


static void diff_request (GimvCompareView *cv);


static void
changed (GimvCompareView *cv)
{
   g_signal_emit (cv, signals[SIG_CHANGED], 0);
}


/******************************************************************************
 *   where
 ******************************************************************************/

/* the size of a picture as known (the placeholder's when not read yet) */
static gboolean
dims (GimvCompareView *cv, gint i, gdouble *w, gdouble *h)
{
   if (cv->w[i] > 0 && cv->h[i] > 0) {
      *w = cv->w[i]; *h = cv->h[i];
      return TRUE;
   }
   if (cv->ph[i]) {
      gint pw = gdk_paintable_get_intrinsic_width (cv->ph[i]);
      gint ph = gdk_paintable_get_intrinsic_height (cv->ph[i]);
      if (pw > 0 && ph > 0) { *w = pw; *h = ph; return TRUE; }
   }
   return FALSE;
}


/* the A space: the pixels of A (of B while A is not known) */
static gboolean
ref_dims (GimvCompareView *cv, gdouble *w, gdouble *h)
{
   return dims (cv, 0, w, h) || dims (cv, 1, w, h);
}


static gboolean
two_panes (GimvCompareView *cv)
{
   return cv->mode == GIMV_COMPARE_SIDE;
}


/* screen pixels per pixel of the picture i, the zoom being z */
static gdouble
k_of (GimvCompareView *cv, gint i, gdouble z)
{
   gdouble rw, rh, w, h;

   if (cv->actual && two_panes (cv)) return z;
   if (!ref_dims (cv, &rw, &rh) || !dims (cv, i, &w, &h)) return z;
   return z * rw / w;
}


/* screen pixels per unit of the A space, in a pane of the picture i */
static gdouble
s_of (GimvCompareView *cv, gint i)
{
   gdouble rw, rh, w, h;

   if (!(cv->actual && two_panes (cv))) return cv->z;
   if (!ref_dims (cv, &rw, &rh) || !dims (cv, i, &w, &h)) return cv->z;
   return cv->z * w / rw;
}


/* the zoom that shows the pictures whole in panes of pw × ph */
static gdouble
fit_zoom (GimvCompareView *cv, gdouble pw, gdouble ph, gboolean both)
{
   gdouble best = 0.0;
   gint i;

   for (i = 0; i < 2; i++) {
      gdouble w, h, k, z;
      if (!dims (cv, i, &w, &h)) continue;
      k = k_of (cv, i, 1.0);
      z = MIN (pw / (w * k), ph / (h * k));
      if (best == 0.0 || z < best) best = z;
   }
   return best;
}


/* the panes: side by side, the way the pictures are larger */
static gint
panes (GimvCompareView *cv, graphene_rect_t r[2])
{
   gdouble W = gtk_widget_get_width (GTK_WIDGET (cv));
   gdouble H = gtk_widget_get_height (GTK_WIDGET (cv));

   if (!two_panes (cv)) {
      graphene_rect_init (&r[0], 0, 0, W, H);
      return 1;
   } else {
      gdouble hw = MAX (1.0, (W - GAP) / 2.0), vh = MAX (1.0, (H - GAP) / 2.0);
      if (fit_zoom (cv, hw, H, TRUE) >= fit_zoom (cv, W, vh, TRUE)) {
         graphene_rect_init (&r[0], 0, 0, hw, H);
         graphene_rect_init (&r[1], W - hw, 0, hw, H);
      } else {
         graphene_rect_init (&r[0], 0, 0, W, vh);
         graphene_rect_init (&r[1], 0, H - vh, W, vh);
      }
      return 2;
   }
}


/* the place of the picture i in the pane */
static gboolean
image_rect (GimvCompareView *cv, gint i, const graphene_rect_t *pane,
            graphene_rect_t *out, gdouble *k)
{
   gdouble rw, rh, w, h, ratio;

   if (!ref_dims (cv, &rw, &rh) || !dims (cv, i, &w, &h)) return FALSE;
   ratio = w / rw;
   *k = k_of (cv, i, cv->z);
   graphene_rect_init (out,
                       pane->origin.x + pane->size.width / 2.0 - cv->cx * ratio * *k,
                       pane->origin.y + pane->size.height / 2.0 - cv->cy * ratio * *k,
                       w * *k, h * *k);
   return TRUE;
}


static void
clamp_centre (GimvCompareView *cv)
{
   gdouble rw, rh;

   if (!ref_dims (cv, &rw, &rh)) return;
   cv->cx = CLAMP (cv->cx, 0.0, rw);
   cv->cy = CLAMP (cv->cy, 0.0, rh);
}


static void
do_fit (GimvCompareView *cv)
{
   graphene_rect_t r[2];
   gdouble rw, rh, z;

   if (!ref_dims (cv, &rw, &rh)) return;
   panes (cv, r);
   z = fit_zoom (cv, r[0].size.width, r[0].size.height, two_panes (cv));
   if (z <= 0.0) return;
   cv->z = z;
   cv->cx = rw / 2.0;
   cv->cy = rh / 2.0;
}


/* the pane at a point, and the picture in it */
static gint
pane_at (GimvCompareView *cv, gdouble x, gdouble y, graphene_rect_t *pane)
{
   graphene_rect_t r[2];
   gint n = panes (cv, r), i;

   for (i = 0; i < n; i++)
      if (graphene_rect_contains_point (&r[i], &GRAPHENE_POINT_INIT (x, y))) {
         *pane = r[i];
         return n == 2 ? i : (cv->mode == GIMV_COMPARE_BLINK && cv->blink_b);
      }
   *pane = r[0];
   return 0;
}


static void
zoom_at (GimvCompareView *cv, gdouble z, gdouble x, gdouble y)
{
   graphene_rect_t pane;
   gint i = pane_at (cv, x, y, &pane);
   gdouble s = s_of (cv, i), ax, ay, mx, my;

   z = CLAMP (z, ZOOM_MIN, ZOOM_MAX);
   mx = pane.origin.x + pane.size.width / 2.0;
   my = pane.origin.y + pane.size.height / 2.0;
   ax = cv->cx + (x - mx) / s;
   ay = cv->cy + (y - my) / s;
   cv->z = z;
   s = s_of (cv, i);
   cv->cx = ax - (x - mx) / s;
   cv->cy = ay - (y - my) / s;
   cv->fitting = FALSE;
   clamp_centre (cv);
   gtk_widget_queue_draw (GTK_WIDGET (cv));
   changed (cv);
}


/******************************************************************************
 *   drawing
 ******************************************************************************/

static GskScalingFilter
filter_for (gdouble k)
{
   if (k >= 2.0) return GSK_SCALING_FILTER_NEAREST;
   if (k < 0.5)  return GSK_SCALING_FILTER_TRILINEAR;
   return GSK_SCALING_FILTER_LINEAR;
}


static void
draw_text (GimvCompareView *cv, GtkSnapshot *snap, const gchar *text,
           gdouble x, gdouble y, gboolean centre)
{
   PangoLayout *layout = gtk_widget_create_pango_layout (GTK_WIDGET (cv), text);
   PangoRectangle ink, logical;
   GdkRGBA bg = { 0, 0, 0, 0.6 }, fg = { 1, 1, 1, 1 };
   graphene_rect_t box;

   pango_layout_get_pixel_extents (layout, &ink, &logical);
   if (centre) {
      x -= logical.width / 2.0;
      y -= logical.height / 2.0;
   }
   graphene_rect_init (&box, x - 6, y - 3, logical.width + 12, logical.height + 6);
   {
      GskRoundedRect rr;
      gsk_rounded_rect_init_from_rect (&rr, &box, 4);
      gtk_snapshot_push_rounded_clip (snap, &rr);
      gtk_snapshot_append_color (snap, &bg, &box);
      gtk_snapshot_pop (snap);
   }
   gtk_snapshot_save (snap);
   gtk_snapshot_translate (snap, &GRAPHENE_POINT_INIT (x, y));
   gtk_snapshot_append_layout (snap, layout, &fg);
   gtk_snapshot_restore (snap);
   g_object_unref (layout);
}


/* what is told instead of the picture i: none put in, cannot be read,
   being read */
static const gchar *
status_text (GimvCompareView *cv, gint i)
{
   if (!cv->path[i]) return cv->empty_text[i];
   return cv->failed[i] ? _("Cannot read the image") : _("Loading...");
}


static void
draw_status (GimvCompareView *cv, GtkSnapshot *snap, gint i, const graphene_rect_t *pane)
{
   const gchar *text = status_text (cv, i);

   if (text && *text)
      draw_text (cv, snap, text,
                 pane->origin.x + pane->size.width / 2.0,
                 pane->origin.y + pane->size.height / 2.0, TRUE);
}


/* the picture i in the pane (clipped by the caller) */
static void
draw_picture (GimvCompareView *cv, GtkSnapshot *snap, gint i,
              const graphene_rect_t *pane)
{
   graphene_rect_t rect;
   gdouble k;

   if (!image_rect (cv, i, pane, &rect, &k)) {
      draw_status (cv, snap, i, pane);
      return;
   }
   if (cv->tex[i]) {
      gtk_snapshot_append_scaled_texture (snap, cv->tex[i], filter_for (k), &rect);
   } else if (cv->ph[i]) {
      gtk_snapshot_save (snap);
      gtk_snapshot_translate (snap, &rect.origin);
      gdk_paintable_snapshot (cv->ph[i], snap, rect.size.width, rect.size.height);
      gtk_snapshot_restore (snap);
   }
   if (!cv->tex[i])
      draw_status (cv, snap, i, pane);
}


static void
draw_badge (GimvCompareView *cv, GtkSnapshot *snap, gint i,
            const graphene_rect_t *pane, gboolean right)
{
   const gchar *text = i == 0 ? "A" : "B";
   gdouble x = right ? pane->origin.x + pane->size.width - 24 : pane->origin.x + 12;

   draw_text (cv, snap, text, x, pane->origin.y + 8, FALSE);
}


static void
draw_diff (GimvCompareView *cv, GtkSnapshot *snap, const graphene_rect_t *pane)
{
   graphene_rect_t rect;
   gdouble k;
   GdkRGBA dim = { 0, 0, 0, 0.5 }, black = { 0, 0, 0, 1 };

   if (!image_rect (cv, 0, pane, &rect, &k)) {
      draw_picture (cv, snap, 0, pane);
      return;
   }
   if (cv->over || !cv->diff_tex) {
      draw_picture (cv, snap, 0, pane);
      if (cv->diff_tex) gtk_snapshot_append_color (snap, &dim, &rect);
   } else {
      gtk_snapshot_append_color (snap, &black, &rect);
   }
   if (cv->diff_tex)
      gtk_snapshot_append_scaled_texture (snap, cv->diff_tex, filter_for (k), &rect);
   else if (cv->tex[0] && cv->tex[1])
      draw_text (cv, snap, _("Finding the differences..."),
                 pane->origin.x + pane->size.width / 2.0,
                 pane->origin.y + pane->size.height / 2.0, TRUE);
   else if (cv->tex[0])
      draw_status (cv, snap, 1, pane);
}


static void
gimv_compare_view_snapshot (GtkWidget *widget, GtkSnapshot *snap)
{
   GimvCompareView *cv = GIMV_COMPARE_VIEW (widget);
   GdkRGBA bg = { 0.20, 0.20, 0.20, 1 };
   graphene_rect_t r[2], all;
   gint n, i;

   graphene_rect_init (&all, 0, 0, gtk_widget_get_width (widget),
                       gtk_widget_get_height (widget));
   gtk_snapshot_append_color (snap, &bg, &all);
   n = panes (cv, r);

   switch (cv->mode) {
   case GIMV_COMPARE_SIDE:
      for (i = 0; i < n; i++) {
         gtk_snapshot_push_clip (snap, &r[i]);
         draw_picture (cv, snap, i, &r[i]);
         draw_badge (cv, snap, i, &r[i], FALSE);
         gtk_snapshot_pop (snap);
      }
      break;
   case GIMV_COMPARE_BLINK:
      gtk_snapshot_push_clip (snap, &r[0]);
      draw_picture (cv, snap, cv->blink_b ? 1 : 0, &r[0]);
      draw_badge (cv, snap, cv->blink_b ? 1 : 0, &r[0], FALSE);
      gtk_snapshot_pop (snap);
      break;
   case GIMV_COMPARE_SWIPE: {
      gdouble x = r[0].size.width * cv->swipe;
      graphene_rect_t left, line, knob;
      GdkRGBA white = { 1, 1, 1, 0.9 }, shade = { 0, 0, 0, 0.5 };
      GskRoundedRect rr;

      gtk_snapshot_push_clip (snap, &r[0]);
      draw_picture (cv, snap, 1, &r[0]);
      graphene_rect_init (&left, 0, 0, x, r[0].size.height);
      gtk_snapshot_push_clip (snap, &left);
      draw_picture (cv, snap, 0, &r[0]);
      gtk_snapshot_pop (snap);
      graphene_rect_init (&line, x - 2, 0, 4, r[0].size.height);
      gtk_snapshot_append_color (snap, &shade, &line);
      graphene_rect_init (&line, x - 1, 0, 2, r[0].size.height);
      gtk_snapshot_append_color (snap, &white, &line);
      graphene_rect_init (&knob, x - 7, r[0].size.height / 2.0 - 18, 14, 36);
      gsk_rounded_rect_init_from_rect (&rr, &knob, 7);
      gtk_snapshot_push_rounded_clip (snap, &rr);
      gtk_snapshot_append_color (snap, &white, &knob);
      gtk_snapshot_pop (snap);
      draw_badge (cv, snap, 0, &r[0], FALSE);
      draw_badge (cv, snap, 1, &r[0], TRUE);
      gtk_snapshot_pop (snap);
      break;
   }
   case GIMV_COMPARE_DIFF:
      gtk_snapshot_push_clip (snap, &r[0]);
      draw_diff (cv, snap, &r[0]);
      gtk_snapshot_pop (snap);
      break;
   default:
      break;
   }
}


static void
gimv_compare_view_size_allocate (GtkWidget *widget, gint width, gint height,
                                 gint baseline)
{
   GimvCompareView *cv = GIMV_COMPARE_VIEW (widget);

   if (cv->fitting) {
      do_fit (cv);
      changed (cv);
   }
}


/******************************************************************************
 *   the pointer
 ******************************************************************************/

static gboolean
near_divider (GimvCompareView *cv, gdouble x)
{
   return cv->mode == GIMV_COMPARE_SWIPE
      && fabs (x - gtk_widget_get_width (GTK_WIDGET (cv)) * cv->swipe) <= DIVIDER_GRAB;
}


static void
cb_motion (GtkEventControllerMotion *m, gdouble x, gdouble y, GimvCompareView *cv)
{
   cv->px = x;
   cv->py = y;
   gtk_widget_set_cursor_from_name (GTK_WIDGET (cv),
                                    near_divider (cv, x) ? "ew-resize" : NULL);
}


static gboolean
cb_scroll (GtkEventControllerScroll *s, gdouble dx, gdouble dy, GimvCompareView *cv)
{
   if (dy == 0.0) return FALSE;
   zoom_at (cv, cv->z * pow (1.25, -dy), cv->px, cv->py);
   return TRUE;
}


static void
cb_drag_begin (GtkGestureDrag *g, gdouble x, gdouble y, GimvCompareView *cv)
{
   cv->drag_divider = near_divider (cv, x);
   cv->drag_cx = cv->cx;
   cv->drag_cy = cv->cy;
   cv->moved = FALSE;
}


static void
cb_drag_update (GtkGestureDrag *g, gdouble ox, gdouble oy, GimvCompareView *cv)
{
   gdouble sx, sy;
   graphene_rect_t pane;

   if (fabs (ox) + fabs (oy) > 3) cv->moved = TRUE;
   if (!cv->moved) return;
   gtk_gesture_drag_get_start_point (g, &sx, &sy);
   if (cv->drag_divider) {
      gdouble w = gtk_widget_get_width (GTK_WIDGET (cv));
      cv->swipe = w > 0 ? CLAMP ((sx + ox) / w, 0.0, 1.0) : 0.5;
   } else {
      gint i = pane_at (cv, sx, sy, &pane);
      gdouble s = s_of (cv, i);
      cv->cx = cv->drag_cx - ox / s;
      cv->cy = cv->drag_cy - oy / s;
      cv->fitting = FALSE;
      clamp_centre (cv);
   }
   gtk_widget_queue_draw (GTK_WIDGET (cv));
}


static void
cb_drag_end (GtkGestureDrag *g, gdouble ox, gdouble oy, GimvCompareView *cv)
{
   /* a click: A or B, one after the other */
   if (!cv->moved && cv->mode == GIMV_COMPARE_BLINK)
      gimv_compare_view_set_blink_b (cv, !cv->blink_b);
}


static void
cb_click (GtkGestureClick *g, gint n_press, gdouble x, gdouble y, GimvCompareView *cv)
{
   if (n_press != 2 || near_divider (cv, x)) return;
   if (cv->fitting) {
      zoom_at (cv, 1.0, x, y);
   } else {
      cv->fitting = TRUE;
      do_fit (cv);
      gtk_widget_queue_draw (GTK_WIDGET (cv));
      changed (cv);
   }
}


/******************************************************************************
 *   reading the pictures
 ******************************************************************************/

static void
read_thread (GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
   const gchar *path = data;
   GError *error = NULL;
   GdkPixbuf *px = gdk_pixbuf_new_from_file (path, &error), *oriented;

   if (!px) {
      g_task_return_error (task, error);
      return;
   }
   oriented = gdk_pixbuf_apply_embedded_orientation (px);
   g_object_unref (px);
   g_task_return_pointer (task, oriented, g_object_unref);
}


static void
read_done (GObject *source, GAsyncResult *res, gpointer data)
{
   GimvCompareView *cv = GIMV_COMPARE_VIEW (source);
   GCancellable *cancel = g_task_get_cancellable (G_TASK (res));
   GdkPixbuf *px = g_task_propagate_pointer (G_TASK (res), NULL);
   gdouble old_w = 0, old_h = 0;
   gint i;

   /* A or B now (they may have changed places) */
   for (i = 0; i < 2 && cv->cancel[i] != cancel; i++) ;
   if (i == 2 || g_cancellable_is_cancelled (cancel)) {
      g_clear_object (&px);
      return;
   }
   if (!px) {
      cv->failed[i] = TRUE;
      gtk_widget_queue_draw (GTK_WIDGET (cv));
      changed (cv);
      return;
   }

   ref_dims (cv, &old_w, &old_h);
   cv->pixbuf[i] = px;
   cv->tex[i] = gdk_texture_new_for_pixbuf (px);
   cv->w[i] = gdk_pixbuf_get_width (px);
   cv->h[i] = gdk_pixbuf_get_height (px);

   /* A known at last: the same place in its pixels */
   if (i == 0 && old_w > 0 && old_w != cv->w[0]) {
      gdouble f = cv->w[0] / old_w;
      cv->cx *= f;
      cv->cy *= f;
      if (!cv->fitting) cv->z /= f;
   }
   if (cv->fitting) do_fit (cv);
   clamp_centre (cv);
   gtk_widget_queue_draw (GTK_WIDGET (cv));
   diff_request (cv);
   changed (cv);
}


static void
drop_diff (GimvCompareView *cv)
{
   cv->mask_serial++;
   g_clear_pointer (&cv->mask, g_bytes_unref);
   g_clear_object (&cv->diff_tex);
   cv->mask_busy = FALSE;
}


gint
gimv_compare_view_which_at (GimvCompareView *cv, gdouble x, gdouble y)
{
   graphene_rect_t r[2];
   graphene_point_t p = GRAPHENE_POINT_INIT (x, y);

   g_return_val_if_fail (GIMV_IS_COMPARE_VIEW (cv), 0);

   if (panes (cv, r) == 2)
      return graphene_rect_contains_point (&r[1], &p) ? 1 : 0;
   return x < gtk_widget_get_width (GTK_WIDGET (cv)) / 2.0 ? 0 : 1;
}


void
gimv_compare_view_set_empty_text (GimvCompareView *cv, gint which, const gchar *text)
{
   g_return_if_fail (GIMV_IS_COMPARE_VIEW (cv) && (which == 0 || which == 1));

   g_free (cv->empty_text[which]);
   cv->empty_text[which] = g_strdup (text);
   gtk_widget_queue_draw (GTK_WIDGET (cv));
}


gboolean
gimv_compare_view_get_pixels (GimvCompareView *cv, gint which, gint *width, gint *height)
{
   g_return_val_if_fail (GIMV_IS_COMPARE_VIEW (cv) && (which == 0 || which == 1), FALSE);

   if (!cv->pixbuf[which]) return FALSE;
   if (width)  *width  = gdk_pixbuf_get_width (cv->pixbuf[which]);
   if (height) *height = gdk_pixbuf_get_height (cv->pixbuf[which]);
   return TRUE;
}


void
gimv_compare_view_set_file (GimvCompareView *cv, gint which, const gchar *path,
                            gint width, gint height, GdkPaintable *placeholder)
{
   GTask *task;

   g_return_if_fail (GIMV_IS_COMPARE_VIEW (cv) && (which == 0 || which == 1));

   if (cv->cancel[which]) {
      g_cancellable_cancel (cv->cancel[which]);
      g_clear_object (&cv->cancel[which]);
   }
   g_free (cv->path[which]);
   cv->path[which] = g_strdup (path);
   g_clear_object (&cv->pixbuf[which]);
   g_clear_object (&cv->tex[which]);
   g_clear_object (&cv->ph[which]);
   cv->ph[which] = placeholder ? g_object_ref (placeholder) : NULL;
   cv->w[which] = width;
   cv->h[which] = height;
   cv->failed[which] = FALSE;
   drop_diff (cv);

   if (path) {
      cv->cancel[which] = g_cancellable_new ();
      task = g_task_new (cv, cv->cancel[which], read_done, NULL);
      g_task_set_task_data (task, g_strdup (path), g_free);
      g_task_run_in_thread (task, read_thread);
      g_object_unref (task);
   }
   if (cv->fitting) do_fit (cv);
   clamp_centre (cv);
   gtk_widget_queue_draw (GTK_WIDGET (cv));
   changed (cv);
}


void
gimv_compare_view_swap (GimvCompareView *cv)
{
   gdouble old_w = 0, old_h = 0, new_w = 0, new_h = 0;

#define SWAP(t, a) { t tmp = a[0]; a[0] = a[1]; a[1] = tmp; }
   ref_dims (cv, &old_w, &old_h);
   SWAP (gchar *, cv->path);
   SWAP (GdkPixbuf *, cv->pixbuf);
   SWAP (GdkTexture *, cv->tex);
   SWAP (GdkPaintable *, cv->ph);
   SWAP (gint, cv->w);
   SWAP (gint, cv->h);
   SWAP (gboolean, cv->failed);
   SWAP (GCancellable *, cv->cancel);
#undef SWAP
   /* the readings under way: the other one */
   drop_diff (cv);
   ref_dims (cv, &new_w, &new_h);
   if (old_w > 0 && new_w > 0) {
      gdouble f = new_w / old_w;
      cv->cx *= f;
      cv->cy *= f;
      if (!cv->fitting) cv->z /= f;
   }
   if (cv->fitting) do_fit (cv);
   clamp_centre (cv);
   gtk_widget_queue_draw (GTK_WIDGET (cv));
   diff_request (cv);
   changed (cv);
}


/******************************************************************************
 *   the differences
 ******************************************************************************/

typedef struct {
   GdkPixbuf *a, *b;
   GBytes    *mask;
   gint       w, h;
   gdouble    gain;
   gboolean   over;
   guint      serial;
} DiffJob;

static void
diff_job_free (gpointer p)
{
   DiffJob *job = p;
   g_clear_object (&job->a);
   g_clear_object (&job->b);
   g_clear_pointer (&job->mask, g_bytes_unref);
   g_free (job);
}


/* a byte a pixel of A: how much B differs there (the largest of R, G, B) */
static void
mask_thread (GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
   DiffJob *job = data;
   GdkPixbuf *b = job->b, *scaled = NULL;
   gint w = job->w, h = job->h, x, y;
   gint na, nb, ra, rb;
   const guchar *pa, *pb;
   guchar *mask;

   if (gdk_pixbuf_get_width (b) != w || gdk_pixbuf_get_height (b) != h) {
      scaled = gdk_pixbuf_scale_simple (b, w, h, GDK_INTERP_BILINEAR);
      if (!scaled) {
         g_task_return_pointer (task, NULL, NULL);
         return;
      }
      b = scaled;
   }
   na = gdk_pixbuf_get_n_channels (job->a);
   nb = gdk_pixbuf_get_n_channels (b);
   ra = gdk_pixbuf_get_rowstride (job->a);
   rb = gdk_pixbuf_get_rowstride (b);
   pa = gdk_pixbuf_read_pixels (job->a);
   pb = gdk_pixbuf_read_pixels (b);
   mask = g_malloc ((gsize) w * h);

   for (y = 0; y < h; y++) {
      const guchar *la = pa + (gsize) y * ra, *lb = pb + (gsize) y * rb;
      guchar *lm = mask + (gsize) y * w;
      if ((y & 63) == 0 && g_cancellable_is_cancelled (cancel)) {
         g_free (mask);
         g_clear_object (&scaled);
         g_task_return_pointer (task, NULL, NULL);
         return;
      }
      for (x = 0; x < w; x++) {
         gint d = ABS (la[0] - lb[0]), e = ABS (la[1] - lb[1]), f = ABS (la[2] - lb[2]);
         if (e > d) d = e;
         if (f > d) d = f;
         lm[x] = d;
         la += na;
         lb += nb;
      }
   }
   g_clear_object (&scaled);
   g_task_return_pointer (task, g_bytes_new_take (mask, (gsize) w * h),
                          (GDestroyNotify) g_bytes_unref);
}


/* the picture of the differences: red over A, or a heat map on black */
static void
paint_thread (GTask *task, gpointer source, gpointer data, GCancellable *cancel)
{
   DiffJob *job = data;
   gsize n = (gsize) job->w * job->h, i;
   const guchar *m = g_bytes_get_data (job->mask, NULL);
   guchar *out = g_malloc (n * 4), *o = out;
   guchar lut[256][4];
   gint d;

   for (d = 0; d < 256; d++) {
      gdouble v = MAX (0, d - DIFF_FLOOR) * job->gain;
      gint t = (gint) MIN (255.0, v);
      if (job->over) {
         lut[d][0] = 255; lut[d][1] = 32; lut[d][2] = 32;
         lut[d][3] = t;
      } else {
         /* black, red, yellow, white */
         gdouble u = MIN (1.0, v / 255.0) * 3.0;
         lut[d][0] = (guchar) (MIN (1.0, u) * 255);
         lut[d][1] = (guchar) (CLAMP (u - 1.0, 0.0, 1.0) * 255);
         lut[d][2] = (guchar) (CLAMP (u - 2.0, 0.0, 1.0) * 255);
         lut[d][3] = 255;
      }
   }
   for (i = 0; i < n; i++, o += 4) {
      if ((i & 0xfffff) == 0 && g_cancellable_is_cancelled (cancel)) {
         g_free (out);
         g_task_return_pointer (task, NULL, NULL);
         return;
      }
      memcpy (o, lut[m[i]], 4);
   }
   g_task_return_pointer (task, g_bytes_new_take (out, n * 4),
                          (GDestroyNotify) g_bytes_unref);
}


static void paint_request (GimvCompareView *cv);

static void
paint_done (GObject *source, GAsyncResult *res, gpointer data)
{
   GimvCompareView *cv = GIMV_COMPARE_VIEW (source);
   DiffJob *job = g_task_get_task_data (G_TASK (res));
   GBytes *bytes = g_task_propagate_pointer (G_TASK (res), NULL);

   cv->diff_busy = FALSE;
   if (bytes && job->serial == cv->mask_serial) {
      g_clear_object (&cv->diff_tex);
      cv->diff_tex = gdk_memory_texture_new (job->w, job->h, GDK_MEMORY_R8G8B8A8,
                                             bytes, (gsize) job->w * 4);
      cv->diff_tex_gain = job->gain;
      cv->diff_tex_over = job->over;
      gtk_widget_queue_draw (GTK_WIDGET (cv));
   }
   g_clear_pointer (&bytes, g_bytes_unref);
   /* asked again meanwhile */
   paint_request (cv);
}


static void
paint_request (GimvCompareView *cv)
{
   DiffJob *job;
   GTask *task;

   if (!cv->mask || cv->diff_busy || cv->mode != GIMV_COMPARE_DIFF) return;
   if (cv->diff_tex && cv->diff_tex_gain == cv->gain && cv->diff_tex_over == cv->over)
      return;
   job = g_new0 (DiffJob, 1);
   job->mask = g_bytes_ref (cv->mask);
   job->w = cv->mask_w;
   job->h = cv->mask_h;
   job->gain = cv->gain;
   job->over = cv->over;
   job->serial = cv->mask_serial;
   cv->diff_busy = TRUE;
   task = g_task_new (cv, NULL, paint_done, NULL);
   g_task_set_task_data (task, job, diff_job_free);
   g_task_run_in_thread (task, paint_thread);
   g_object_unref (task);
}


static void
mask_done (GObject *source, GAsyncResult *res, gpointer data)
{
   GimvCompareView *cv = GIMV_COMPARE_VIEW (source);
   DiffJob *job = g_task_get_task_data (G_TASK (res));
   GBytes *mask = g_task_propagate_pointer (G_TASK (res), NULL);

   if (job->serial != cv->mask_serial) {
      g_clear_pointer (&mask, g_bytes_unref);
      return;
   }
   cv->mask_busy = FALSE;
   if (!mask) return;
   cv->mask = mask;
   cv->mask_w = job->w;
   cv->mask_h = job->h;
   paint_request (cv);
}


static void
diff_request (GimvCompareView *cv)
{
   DiffJob *job;
   GTask *task;

   if (cv->mode != GIMV_COMPARE_DIFF) return;
   if (cv->mask) {
      paint_request (cv);
      return;
   }
   if (cv->mask_busy || !cv->pixbuf[0] || !cv->pixbuf[1]) return;
   job = g_new0 (DiffJob, 1);
   job->a = g_object_ref (cv->pixbuf[0]);
   job->b = g_object_ref (cv->pixbuf[1]);
   job->w = gdk_pixbuf_get_width (cv->pixbuf[0]);
   job->h = gdk_pixbuf_get_height (cv->pixbuf[0]);
   job->serial = cv->mask_serial;
   cv->mask_busy = TRUE;
   task = g_task_new (cv, NULL, mask_done, NULL);
   g_task_set_task_data (task, job, diff_job_free);
   g_task_run_in_thread (task, mask_thread);
   g_object_unref (task);
}


/******************************************************************************
 *   settings
 ******************************************************************************/

static gboolean
blink_tick (gpointer data)
{
   GimvCompareView *cv = data;
   gimv_compare_view_set_blink_b (cv, !cv->blink_b);
   return G_SOURCE_CONTINUE;
}


void
gimv_compare_view_set_mode (GimvCompareView *cv, GimvCompareMode mode)
{
   g_return_if_fail (GIMV_IS_COMPARE_VIEW (cv));

   if (cv->mode == mode) return;
   cv->mode = mode;
   if (mode != GIMV_COMPARE_BLINK && cv->blink_id) {
      g_source_remove (cv->blink_id);
      cv->blink_id = 0;
   }
   gtk_widget_set_cursor_from_name (GTK_WIDGET (cv), NULL);
   if (cv->fitting) do_fit (cv);
   diff_request (cv);
   gtk_widget_queue_draw (GTK_WIDGET (cv));
   changed (cv);
}


GimvCompareMode
gimv_compare_view_get_mode (GimvCompareView *cv)
{
   return cv->mode;
}


void
gimv_compare_view_set_actual (GimvCompareView *cv, gboolean actual)
{
   if (cv->actual == !!actual) return;
   cv->actual = !!actual;
   if (cv->fitting) do_fit (cv);
   gtk_widget_queue_draw (GTK_WIDGET (cv));
   changed (cv);
}


void
gimv_compare_view_fit (GimvCompareView *cv)
{
   cv->fitting = TRUE;
   do_fit (cv);
   gtk_widget_queue_draw (GTK_WIDGET (cv));
   changed (cv);
}


void
gimv_compare_view_zoom_by (GimvCompareView *cv, gdouble factor)
{
   graphene_rect_t r[2];

   /* about the centre of the first pane */
   panes (cv, r);
   zoom_at (cv, cv->z * factor, r[0].origin.x + r[0].size.width / 2.0,
            r[0].origin.y + r[0].size.height / 2.0);
}


void
gimv_compare_view_zoom_100 (GimvCompareView *cv)
{
   graphene_rect_t r[2];

   panes (cv, r);
   zoom_at (cv, 1.0, r[0].origin.x + r[0].size.width / 2.0,
            r[0].origin.y + r[0].size.height / 2.0);
}


gdouble
gimv_compare_view_get_zoom (GimvCompareView *cv)
{
   return cv->z;
}


void
gimv_compare_view_set_blink_b (GimvCompareView *cv, gboolean b)
{
   cv->blink_b = !!b;
   gtk_widget_queue_draw (GTK_WIDGET (cv));
   changed (cv);
}


gboolean
gimv_compare_view_get_blink_b (GimvCompareView *cv)
{
   return cv->blink_b;
}


void
gimv_compare_view_set_blink_auto (GimvCompareView *cv, gboolean on)
{
   if (cv->blink_id) {
      g_source_remove (cv->blink_id);
      cv->blink_id = 0;
   }
   if (on && cv->mode == GIMV_COMPARE_BLINK)
      cv->blink_id = g_timeout_add (BLINK_MS, blink_tick, cv);
}


void
gimv_compare_view_set_diff_gain (GimvCompareView *cv, gdouble gain)
{
   cv->gain = CLAMP (gain, 1.0, 32.0);
   paint_request (cv);
}


void
gimv_compare_view_set_diff_over (GimvCompareView *cv, gboolean over)
{
   cv->over = !!over;
   paint_request (cv);
   gtk_widget_queue_draw (GTK_WIDGET (cv));
}


/******************************************************************************
 *   the object
 ******************************************************************************/

static void
gimv_compare_view_dispose (GObject *object)
{
   GimvCompareView *cv = GIMV_COMPARE_VIEW (object);
   gint i;

   if (cv->blink_id) {
      g_source_remove (cv->blink_id);
      cv->blink_id = 0;
   }
   for (i = 0; i < 2; i++) {
      if (cv->cancel[i]) g_cancellable_cancel (cv->cancel[i]);
      g_clear_object (&cv->cancel[i]);
      g_clear_object (&cv->pixbuf[i]);
      g_clear_object (&cv->tex[i]);
      g_clear_object (&cv->ph[i]);
   }
   drop_diff (cv);
   G_OBJECT_CLASS (gimv_compare_view_parent_class)->dispose (object);
}


static void
gimv_compare_view_finalize (GObject *object)
{
   GimvCompareView *cv = GIMV_COMPARE_VIEW (object);

   g_free (cv->path[0]);
   g_free (cv->path[1]);
   g_free (cv->empty_text[0]);
   g_free (cv->empty_text[1]);
   G_OBJECT_CLASS (gimv_compare_view_parent_class)->finalize (object);
}


static void
gimv_compare_view_class_init (GimvCompareViewClass *klass)
{
   GObjectClass *object_class = G_OBJECT_CLASS (klass);
   GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

   object_class->dispose = gimv_compare_view_dispose;
   object_class->finalize = gimv_compare_view_finalize;
   widget_class->snapshot = gimv_compare_view_snapshot;
   widget_class->size_allocate = gimv_compare_view_size_allocate;

   signals[SIG_CHANGED] = g_signal_new ("changed", G_TYPE_FROM_CLASS (klass),
                                        G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL,
                                        G_TYPE_NONE, 0);
}


static void
gimv_compare_view_init (GimvCompareView *cv)
{
   GtkEventController *ec;
   GtkGesture *g;

   cv->fitting = TRUE;
   cv->z = 1.0;
   cv->swipe = 0.5;
   cv->gain = 4.0;
   cv->over = TRUE;
   gtk_widget_set_focusable (GTK_WIDGET (cv), TRUE);
   gtk_widget_set_hexpand (GTK_WIDGET (cv), TRUE);
   gtk_widget_set_vexpand (GTK_WIDGET (cv), TRUE);
   gtk_widget_set_overflow (GTK_WIDGET (cv), GTK_OVERFLOW_HIDDEN);

   ec = gtk_event_controller_motion_new ();
   g_signal_connect (ec, "motion", G_CALLBACK (cb_motion), cv);
   gtk_widget_add_controller (GTK_WIDGET (cv), ec);

   ec = gtk_event_controller_scroll_new (GTK_EVENT_CONTROLLER_SCROLL_VERTICAL);
   g_signal_connect (ec, "scroll", G_CALLBACK (cb_scroll), cv);
   gtk_widget_add_controller (GTK_WIDGET (cv), ec);

   g = gtk_gesture_drag_new ();
   g_signal_connect (g, "drag-begin", G_CALLBACK (cb_drag_begin), cv);
   g_signal_connect (g, "drag-update", G_CALLBACK (cb_drag_update), cv);
   g_signal_connect (g, "drag-end", G_CALLBACK (cb_drag_end), cv);
   gtk_widget_add_controller (GTK_WIDGET (cv), GTK_EVENT_CONTROLLER (g));

   g = gtk_gesture_click_new ();
   g_signal_connect (g, "pressed", G_CALLBACK (cb_click), cv);
   gtk_widget_add_controller (GTK_WIDGET (cv), GTK_EVENT_CONTROLLER (g));
}


GtkWidget *
gimv_compare_view_new (void)
{
   return g_object_new (GIMV_TYPE_COMPARE_VIEW, NULL);
}
