/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView
 * Copyright (C) 2001 Takuro Ashie
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the 
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 * $Id: gimv_image_view.h,v 1.11 2004/09/21 08:44:32 makeinu Exp $
 */

#ifndef __GIMV_IMAGE_VIEW_H__
#define __GIMV_IMAGE_VIEW_H__

#include "gimageview.h"

#include "gimv_image.h"
#include "gimv_image_info.h"
#include "gimv_image_loader.h"

#define GIMV_TYPE_IMAGE_VIEW            (gimv_image_view_get_type ())
#define GIMV_IMAGE_VIEW(obj)            (G_TYPE_CHECK_INSTANCE_CAST (obj, gimv_image_view_get_type (), GimvImageView))
#define GIMV_IMAGE_VIEW_CLASS(klass)    (G_TYPE_CHECK_CLASS_CAST (klass, gimv_image_view_get_type (), GimvImageViewClass))
#define GIMV_IS_IMAGE_VIEW(obj)         (G_TYPE_CHECK_INSTANCE_TYPE (obj, gimv_image_view_get_type ()))
#define GIMV_IS_IMAGE_VIEW_CLASS(klass) (G_TYPE_CHECK_CLASS_TYPE ((klass), GIMV_TYPE_IMAGE_VIEW))


#define GIMV_IMAGE_VIEW_DEFAULT_VIEW_MODE N_("Default Image Viewer")

#define GIMV_IMAGE_VIEW_MIN_SCALE 5
#define GIMV_IMAGE_VIEW_MAX_SCALE 100000
#define GIMV_IMAGE_VIEW_SCALE_STEP 5


typedef enum
{
   GIMV_IMAGE_VIEW_ZOOM_100,  /* Real Size */
   GIMV_IMAGE_VIEW_ZOOM_IN,   /* Increase Image Size 5% */
   GIMV_IMAGE_VIEW_ZOOM_OUT,  /* Decrease Image Size 5% */
   GIMV_IMAGE_VIEW_ZOOM_FIT,  /* Fit to Widnow */
   GIMV_IMAGE_VIEW_ZOOM_FIT_ZOOM_OUT_ONLY,
   GIMV_IMAGE_VIEW_ZOOM_FIT_WIDTH,
   GIMV_IMAGE_VIEW_ZOOM_FIT_HEIGHT,
   GIMV_IMAGE_VIEW_ZOOM_10,
   GIMV_IMAGE_VIEW_ZOOM_25,
   GIMV_IMAGE_VIEW_ZOOM_50,
   GIMV_IMAGE_VIEW_ZOOM_75,
   GIMV_IMAGE_VIEW_ZOOM_125,
   GIMV_IMAGE_VIEW_ZOOM_150,
   GIMV_IMAGE_VIEW_ZOOM_175,
   GIMV_IMAGE_VIEW_ZOOM_200,
   GIMV_IMAGE_VIEW_ZOOM_300,
   GIMV_IMAGE_VIEW_ZOOM_FREE
} GimvImageViewZoomType;


typedef enum
{
   GIMV_IMAGE_VIEW_ROTATE_0,
   GIMV_IMAGE_VIEW_ROTATE_90,
   GIMV_IMAGE_VIEW_ROTATE_180,
   GIMV_IMAGE_VIEW_ROTATE_270
} GimvImageViewOrientation;


typedef enum
{
   GimvImageViewPlayableDisable = -1,
   GimvImageViewPlayableStop,
   GimvImageViewPlayablePlay,
   GimvImageViewPlayablePause,
   GimvImageViewPlayableForward,
   GimvImageViewPlayableReverse,
} GimvImageViewPlayableStatus;


typedef enum
{
   GimvImageViewPlayerVisibleHide,
   GimvImageViewPlayerVisibleShow,
   GimvImageViewPlayerVisibleAuto
} GimvImageViewPlayerVisibleType;


typedef struct GimvImageViewClass_Tag        GimvImageViewClass;
typedef struct GimvImageViewPrivate_Tag      GimvImageViewPrivate;
typedef struct GimvImageViewPlugin_Tag       GimvImageViewPlugin;
typedef struct GimvImageViewScalableIF_Tag   GimvImageViewScalableIF;
typedef struct GimvImageViewRotatableIF_Tag  GimvImageViewRotatableIF;
typedef struct GimvImageViewScrollableIF_Tag GimvImageViewScrollableIF;
typedef struct GimvImageViewPlayableIF_Tag   GimvImageViewPlayableIF;


typedef GList *(*GimvImageViewNextFn)     (GimvImageView *iv,
                                           gpointer   list_owner,
                                           GList     *list,
                                           gpointer   data);
typedef GList *(*GimvImageViewPrevFn)     (GimvImageView *iv,
                                           gpointer   list_owner,
                                           GList     *list,
                                           gpointer   data);
typedef GList *(*GimvImageViewNthFn)      (GimvImageView *iv,
                                           gpointer   list_owner,
                                           GList     *list,
                                           guint      nth,
                                           gpointer   data);
typedef void (*GimvImageViewRemoveListFn) (GimvImageView *iv,
                                           gpointer list_owner,
                                           gpointer data);

struct GimvImageView_Tag
{
   GtkBox          parent;

   GtkWidget       *draw_area;
   GimvImageViewPlugin *draw_area_funcs;

   /* other widgets */
   GtkWidget       *table;
   GtkWidget       *hscrollbar;
   GtkWidget       *vscrollbar;
   GtkWidget       *nav_button;
   GtkWidget       *imageview_popup;
   GtkWidget       *zoom_menu;
   GtkWidget       *rotate_menu;
   GtkWidget       *movie_menu;
   GtkWidget       *view_modes_menu;
   GtkWidget       *spread_menu;
   GdkCursor       *cursor;
   GtkAdjustment   *hadj, *vadj;

   GtkWidget       *progressbar;

   GtkWidget       *player_container;
   GtkWidget       *player_toolbar;

   struct    /* buttons in player */
   {
      GtkWidget *rw;
      GtkWidget *play;
      GtkWidget *stop;
      GtkWidget *fw;
      GtkWidget *eject;
      GtkWidget *seekbar;
      GtkWidget *play_icon;
      GtkWidget *time_label;   /* "elapsed / total" */
      GtkWidget *mute;         /* sound on / off */
      GtkWidget *mute_icon;
      GtkWidget *volume;       /* the volume slider */
      GtkWidget *preview;      /* seek bar preview popover */
      GtkWidget *preview_picture;
      GtkWidget *preview_label;
   } player;

   /* information about image */
   GimvImageInfo   *info;

   /* image */
   GimvImageLoader *loader;
   GimvImage       *image;

   /* imageview status */
   GdkRGBA         *bg_color;

   GimvImageViewPrivate *priv;
};


struct GimvImageViewClass_Tag
{
   GtkBoxClass parent_class;

   /* signals */
   void     (*image_changed)     (GimvImageView *iv);
   void     (*load_start)        (GimvImageView *iv,
                                  GimvImageInfo *info);
   void     (*load_end)          (GimvImageView *iv,
                                  GimvImageInfo *info,
                                  gboolean       cancel);
   void     (*set_list)          (GimvImageView *iv);
   void     (*unset_list)        (GimvImageView *iv);
   void     (*rendered)          (GimvImageView *iv);
   void     (*toggle_aspect)     (GimvImageView *iv,
                                  gboolean       keep_aspect);
   void     (*toggle_buffer)     (GimvImageView *iv,
                                  gboolean       buffered);
   void     (*thumbnail_created) (GimvImageView *iv,
                                  GimvImageInfo *info);

   gboolean (*image_pressed)     (GimvImageView  *iv,
                                  GimvEventButton *button);
   gboolean (*image_released)    (GimvImageView  *iv,
                                  GimvEventButton *button);
   gboolean (*image_clicked)     (GimvImageView  *iv,
                                  GimvEventButton *button);
};


GList     *gimv_image_view_get_list               (void);
GType    gimv_image_view_get_type               (void);
GtkWidget *gimv_image_view_new                    (GimvImageInfo  *info);

void       gimv_image_view_change_image           (GimvImageView  *iv,
                                                   GimvImageInfo  *info);
void       gimv_image_view_change_image_info      (GimvImageView  *iv,
                                                   GimvImageInfo  *info);
void       gimv_image_view_draw_image             (GimvImageView  *iv);
void       gimv_image_view_show_image             (GimvImageView  *iv);

void       gimv_image_view_create_thumbnail       (GimvImageView  *iv);
gboolean    gimv_image_view_open_folder     (GimvImageView  *iv);

/* creating/show/hide child widgets */
void       gimv_image_view_change_view_mode       (GimvImageView  *iv,
                                                   const gchar    *label);
GtkWidget *gimv_image_view_create_zoom_menu       (GtkWidget      *window,
                                                   GimvImageView  *iv,
                                                   const gchar    *path);
GtkWidget *gimv_image_view_create_rotate_menu     (GtkWidget      *window,
                                                   GimvImageView  *iv,
                                                   const gchar    *path);
void       gimv_image_view_set_menu_ptr           (GimvImageView  *iv,
                                                   GtkWidget     **field,
                                                   GtkWidget      *menu);
GtkWidget *gimv_image_view_create_popup_menu      (GtkWidget      *window,
                                                   GimvImageView  *iv,
                                                   const gchar    *path);
GtkWidget *gimv_image_view_create_movie_menu      (GtkWidget      *window,
                                                   GimvImageView  *iv,
                                                   const gchar    *path);
/* two pages (a spread of a book), turned on by hand */
GtkWidget *gimv_image_view_create_loupe_zoom_menu (GtkWidget     *window,
                                                   GimvImageView *iv,
                                                   const gchar   *path);
GtkWidget *gimv_image_view_create_spread_menu (GtkWidget     *window,
                                              GimvImageView *iv,
                                              const gchar   *path);
gboolean   gimv_image_view_get_spread         (GimvImageView *iv);
void       gimv_image_view_set_spread         (GimvImageView *iv,
                                              gboolean       on);
void       gimv_image_view_resume_spread      (GimvImageView *iv,
                                              const gchar   *layout);
/* on for the list of owner (pages side by side are for the tab they were
   turned on in only) */
gboolean   gimv_image_view_spread_for         (GimvImageView *iv,
                                              gpointer       owner);
gchar     *gimv_image_view_spread_status      (GimvImageView *iv);
gchar     *gimv_image_view_spread_status_widest (GimvImageView *iv);
gint       gimv_image_view_spread_shown       (GimvImageView *iv);
void       gimv_image_view_get_shown_size     (GimvImageView *iv,
                                              gint          *width,
                                              gint          *height);
void       gimv_image_view_get_spread_full_size (GimvImageView *iv,
                                              gint          *width,
                                              gint          *height);
void       gimv_image_view_fit_when_resized   (GimvImageView *iv);
void       gimv_image_view_refit_when_resized (GimvImageView *iv);
/* the layouts of pages side by side (GimvPageLayout, gimv_page_layout.h):
   the list (changed in place, then _changed ()), that of a view */
GPtrArray   *gimv_image_view_page_layouts       (void);
void         gimv_image_view_page_layouts_changed (gboolean reload);
gint         gimv_image_view_get_page_layout    (GimvImageView *iv);
void         gimv_image_view_set_page_layout    (GimvImageView *iv,
                                                gint           n);
const gchar *gimv_image_view_page_layout_icon   (GimvImageView *iv);
gboolean   gimv_image_view_spread_click       (GimvImageView *iv,
                                              gdouble        x);
GtkWidget *gimv_image_view_create_view_modes_menu (GtkWidget      *window,
                                                   GimvImageView  *iv,
                                                   const gchar    *path);
void       gimv_image_view_set_progressbar        (GimvImageView  *iv,
                                                   GtkWidget      *progressbar);
void       gimv_image_view_set_player_visible     (GimvImageView  *iv,
                                                   GimvImageViewPlayerVisibleType type);
GimvImageViewPlayerVisibleType
           gimv_image_view_get_player_visible     (GimvImageView  *iv);
void       gimv_image_view_show_scrollbar         (GimvImageView  *iv);
void       gimv_image_view_hide_scrollbar         (GimvImageView  *iv);
void       gimv_image_view_popup_menu             (GimvImageView  *iv,
                                                   GimvEventButton *event);
void       gimv_image_view_set_bg_color           (GimvImageView  *iv,
                                                   gint            red,
                                                   gint            green,
                                                   gint            blue);
/* GTK4: current background color, components are 0 - 65535 */
void       gimv_image_view_get_bg_color           (GimvImageView  *iv,
                                                   gint           *red,
                                                   gint           *green,
                                                   gint           *blue);
/* the loupe: the image under the pointer magnified (of the image itself:
 * 100%, 200%, ...) until the button pressed is released; the wheel changes
 * how much.  x, y: in the draw area */
void       gimv_image_view_loupe_begin            (GimvImageView  *iv,
                                                   gdouble         x,
                                                   gdouble         y);
/* the loupe with the pointer: on or off (the menu "Loupe", Z) */
void       gimv_image_view_set_loupe_follow       (GimvImageView  *iv,
                                                   gboolean        follow);
gboolean   gimv_image_view_get_loupe_follow       (GimvImageView  *iv);
/* text shown over the image at its bottom left, NULL: none */
void       gimv_image_view_set_overlay_text       (GimvImageView  *iv,
                                                   const gchar    *text);
void       gimv_image_view_open_navwin            (GimvImageView  *iv,
                                                   gint            x_root,
                                                   gint            y_root);
void       gimv_image_view_set_fullscreen         (GimvImageView  *iv,
                                                   GtkWindow      *fullscreen);
void       gimv_image_view_unset_fullscreen       (GimvImageView  *iv);

/* loading */
void       gimv_image_view_free_image_buf         (GimvImageView  *iv);
void       gimv_image_view_load_image_buf         (GimvImageView  *iv);
gboolean   gimv_image_view_is_loading             (GimvImageView  *iv);
void       gimv_image_view_cancel_loading         (GimvImageView  *iv);

/* scalable interface */
void       gimv_image_view_zoom_image             (GimvImageView  *iv,
                                                   GimvImageViewZoomType zoom,
                                                   gfloat x_scale,
                                                   gfloat y_scale);
gboolean   gimv_image_view_get_image_size         (GimvImageView  *iv,
                                                   gint           *width,
                                                   gint           *height);

/* rotatable interface */
void       gimv_image_view_rotate_image           (GimvImageView  *iv,
                                                   GimvImageViewOrientation angle);
void        gimv_image_view_flip_horizontal (GimvImageView *iv);
/* a face marked on the image (show FALSE: none); x, y, w, h in [0, 1] of
 * the image as its EXIF orientation shows it */
void        gimv_image_view_set_face_mark   (GimvImageView *iv,
                                             gboolean       show,
                                             gdouble        x,
                                             gdouble        y,
                                             gdouble        w,
                                             gdouble        h,
                                             const gchar   *label);
gint        gimv_image_view_get_exif_orientation (GimvImageView *iv);
/* the rectangle to crop (show FALSE: none); x, y, w, h in [0, 1] of the
 * image as it is shown (turned) */
void        gimv_image_view_set_crop_mark   (GimvImageView *iv,
                                             gboolean       show,
                                             gdouble        x,
                                             gdouble        y,
                                             gdouble        w,
                                             gdouble        h);
/* a point of the drawing area <-> [0, 1] of the image as it is shown;
 * FALSE: no image shown */
gboolean    gimv_image_view_point_to_shown  (GimvImageView *iv,
                                             gdouble        wx,
                                             gdouble        wy,
                                             gdouble       *fx,
                                             gdouble       *fy);
gboolean    gimv_image_view_shown_to_point  (GimvImageView *iv,
                                             gdouble        fx,
                                             gdouble        fy,
                                             gdouble       *wx,
                                             gdouble       *wy);
/* turned over left and right (before the rotation) */
gboolean    gimv_image_view_get_flip        (GimvImageView *iv);
/* a widget over the image */
void        gimv_image_view_add_overlay     (GimvImageView *iv,
                                             GtkWidget     *widget);
void        gimv_image_view_remove_overlay  (GimvImageView *iv,
                                             GtkWidget     *widget);
/* a bar above the image, taking room */
void        gimv_image_view_add_bar         (GimvImageView *iv,
                                             GtkWidget     *widget);
void        gimv_image_view_remove_bar      (GimvImageView *iv,
                                             GtkWidget     *widget);
/* a point of the drawing area -> [0, 1] of the image as its EXIF
 * orientation shows it (as the face marks); FALSE: no image shown */
gboolean    gimv_image_view_point_to_face   (GimvImageView *iv,
                                             gdouble        wx,
                                             gdouble        wy,
                                             gdouble       *fx,
                                             gdouble       *fy);
/* the image as shown (to the clipboard, for an image search and the like);
 * the face: x, y, w, h in [0, 1] of the image as its EXIF orientation shows
 * it, with some room around it */
gboolean    gimv_image_view_copy_to_clipboard      (GimvImageView *iv);
/* the tags of the image shown (the dialog; with the index only) */
void        gimv_image_view_edit_tags              (GimvImageView *iv);
/* the image shown bookmarked (the popover for the note) */
void        gimv_image_view_bookmark               (GimvImageView *iv);
gboolean    gimv_image_view_copy_face_to_clipboard (GimvImageView *iv,
                                                    gdouble x, gdouble y,
                                                    gdouble w, gdouble h);
void       gimv_image_view_rotate_ccw             (GimvImageView  *iv);
void       gimv_image_view_rotate_cw              (GimvImageView  *iv);
GimvImageViewOrientation
           gimv_image_view_get_orientation        (GimvImageView  *iv);

/* scrollable interface */
/*
 * +----------->
 * | (0, 0)                               (width, 0)
 * |  +------------------------------------+
 * |  |                                    |
 * |  |         Image                      |
 * v  |                                    |
 *    |   (x, y)               (x + fwidth, y)
 *    |     +-------------------+          |
 *    |     |                   |          |
 *    |     |                   |          |
 *    |     |    View Port      |          |
 *    |     |                   |          |
 *    |     |                   |          |
 *    |     +-------------------+          |
 *    |   (x, y + fheight)     (x + fwidth, y + fheight)
 *    |                                    |
 *    +------------------------------------+
 *   (0, height)                          (width, height)
 */
void       gimv_image_view_get_image_frame_size   (GimvImageView  *iv,
                                                   gint           *fwidth,
                                                   gint           *fheight);
gboolean   gimv_image_view_get_view_position      (GimvImageView  *iv,
                                                   gint           *x,
                                                   gint           *y);
void       gimv_image_view_moveto                 (GimvImageView  *iv,
                                                   gint            x,
                                                   gint            y);
#define    gimv_image_view_set_view_position(iv, x, y) \
           gimv_image_view_moveto (iv, x, y)
void       gimv_image_view_reset_scrollbar        (GimvImageView  *iv);

/* playable interface */
gboolean   gimv_image_view_is_playable            (GimvImageView  *iv);
void       gimv_image_view_playable_play          (GimvImageView  *iv);
void       gimv_image_view_playable_stop          (GimvImageView  *iv);
void       gimv_image_view_playable_pause         (GimvImageView  *iv);
void       gimv_image_view_playable_forward       (GimvImageView  *iv);
void       gimv_image_view_playable_reverse       (GimvImageView  *iv);
void       gimv_image_view_playable_seek          (GimvImageView  *iv,
                                                   guint           pos);
void       gimv_image_view_playable_eject         (GimvImageView  *iv);
GimvImageViewPlayableStatus
           gimv_image_view_playable_get_status    (GimvImageView  *iv);
gboolean   gimv_image_view_playable_is_busy       (GimvImageView  *iv);
/* the volume of movies and sound, for all the views (kept in gimvrc) */
void       gimv_image_view_get_volume             (gint           *volume,
                                                   gboolean       *mute);
void       gimv_image_view_set_volume             (gint            volume,
                                                   gboolean        mute);
gboolean   gimv_image_view_frame_resized          (GimvImageView  *iv);
/* checkerboard behind the transparent parts of an image (else the
   background colour shows through) */
void       gimv_image_view_set_alpha_checker      (GimvImageView  *iv,
                                                   gboolean        checker);
gboolean   gimv_image_view_get_alpha_checker      (GimvImageView  *iv);
/* go to the next file when a movie ends (also updates the menu toggle) */
void       gimv_image_view_set_continuance        (GimvImageView  *iv,
                                                   gboolean        continuance);
guint      gimv_image_view_playable_get_length    (GimvImageView  *iv);
guint      gimv_image_view_playable_get_position  (GimvImageView  *iv);

/* list interface */
void       gimv_image_view_set_list               (GimvImageView  *iv,
                                                   GList          *list,
                                                   GList          *current,
                                                   gpointer        list_owner,
                                                   GimvImageViewNextFn  next_fn,
                                                   GimvImageViewPrevFn  prev_fn,
                                                   GimvImageViewNthFn   nth_fn,
                                                   GimvImageViewRemoveListFn remove_list_fn,
                                                   gpointer        user_data);
void       gimv_image_view_remove_list            (GimvImageView  *iv,
                                                   gpointer        list_owner);
void       gimv_image_view_set_list_self          (GimvImageView  *iv,
                                                   GList          *list,
                                                   GList          *current);
gboolean   gimv_image_view_has_list               (GimvImageView  *iv);
gint       gimv_image_view_image_list_length      (GimvImageView  *iv);
gint       gimv_image_view_image_list_position    (GimvImageView  *iv);
GList     *gimv_image_view_image_list_current     (GimvImageView  *iv);
void       gimv_image_view_next                   (GimvImageView  *iv);
void       gimv_image_view_prev                   (GimvImageView  *iv);
void       gimv_image_view_nth                    (GimvImageView  *iv,
                                                   guint           nth);


/****************************************************************************
 *
 *  GimvImageView Embeder Plugin interface
 *
 ****************************************************************************/
#define GIMV_IMAGE_VIEW_IF_VERSION 8

struct GimvImageViewPlugin_Tag
{
   const guint32 if_version; /* plugin interface version */

   const gchar * const label;

   gint priority_hint;

   gboolean   (*is_supported_fn)     (GimvImageView *iv,
                                      GimvImageInfo *info);;
   GtkWidget *(*create_fn)           (GimvImageView *iv);
   void       (*create_thumbnail_fn) (GimvImageView *iv,
                                      const gchar   *type);
   void       (*fullscreen_fn)       (GimvImageView *iv);

   GimvImageViewScalableIF     *scalable;
   GimvImageViewRotatableIF    *rotatable;
   GimvImageViewScrollableIF   *scrollable;
   GimvImageViewPlayableIF     *playable;
};


/* optional: the zoom of what the plugin shows (the album art of a song).
   TRUE: done by the plugin, the image view does nothing else. */
struct GimvImageViewScalableIF_Tag {
   gboolean (*zoom_fn) (GimvImageView         *iv,
                        GimvImageViewZoomType  zoom,
                        gfloat                 x_scale,  /* [%], ZOOM_FREE */
                        gfloat                 y_scale);
};


struct GimvImageViewPlayableIF_Tag {
   gboolean (*is_playable_fn)  (GimvImageView *iv,
                                GimvImageInfo *info);
   gboolean (*is_seekable_fn)  (GimvImageView *iv);
   void     (*play_fn)         (GimvImageView *iv);
   void     (*stop_fn)         (GimvImageView *iv);
   void     (*pause_fn)        (GimvImageView *iv);
   void     (*forward_fn)      (GimvImageView *iv);
   void     (*reverse_fn)      (GimvImageView *iv);
   void     (*seek_fn)         (GimvImageView *iv,
                                gfloat         pos); /* [%] */
   void     (*eject_fn)        (GimvImageView *iv);
   GimvImageViewPlayableStatus
            (*get_status_fn)   (GimvImageView *iv);
   guint    (*get_length_fn)   (GimvImageView *iv);
   guint    (*get_position_fn) (GimvImageView *iv);
   /* optional: seek bar preview.  Make a frame at pos [ms] and hand it to
      gimv_image_view_playable_set_preview () (may be later, from the main
      loop).  A new request may come before the last one is answered. */
   void     (*preview_fn)      (GimvImageView *iv,
                                guint          pos);
   /* optional: the volume of the sound [0 - 100 %] and mute; called when
      they are changed.  A player starting takes them from
      gimv_image_view_get_volume (). */
   void     (*set_volume_fn)   (GimvImageView *iv,
                                gint           volume,
                                gboolean       mute);
};


GList *gimv_image_view_plugin_get_list (void);


/* for internal use */
/* GTK4: paints background and image, used by the default draw area */
void gimv_image_view_paint                 (GimvImageView *iv,
                                            cairo_t       *cr,
                                            gint           width,
                                            gint           height);
void gimv_image_view_playable_set_status   (GimvImageView *iv,
                                            GimvImageViewPlayableStatus status);
void gimv_image_view_playable_set_position (GimvImageView *iv,
                                            gfloat     pos); /* [%] */
/* answer to preview_fn: the frame at pos [ms], NULL if there is none */
void gimv_image_view_playable_set_preview  (GimvImageView *iv,
                                            GdkTexture    *frame,
                                            guint          pos);

/* for plugin loader */
gboolean gimv_image_view_plugin_regist (const gchar *plugin_name,
                                        const gchar *module_name,
                                        gpointer     impl,
                                        gint         size);

/* the image shown in its full size, turned as shown (a new reference),
 * to save it; NULL: none */
GimvImage *gimv_image_view_get_full_image (GimvImageView *iv);

#endif /* __GIMV_IMAGE_VIEW_H__ */
