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
 * $Id: gimv_thumb_win.c,v 1.21 2004/12/20 18:18:30 makeinu Exp $
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>

#include "gimageview.h"

#include "auto_completion.h"
#include "charset.h"
#include "dirview.h"
#include "dnd.h"
#include "fileutil.h"
#include "gfileutil.h"
#include "gimv_comment_view.h"
#include "gimv_info_panel.h"
#include "gimv_hpaned.h"
#include "gimv_vpaned.h"
#include "gimv_icon_stock.h"
#include "gimv_image_win.h"
#include "gimv_prefs_win.h"
#include "gimv_slideshow.h"
#include "gimv_thumb.h"
#include "gimv_thumb_view.h"
#include "gimv_thumb_win.h"
#ifdef ENABLE_INDEX
#include "gimv_face_panel.h"
#endif
#include "gtk2-compat.h"
#include "help.h"
#include "gimv_shortcuts_win.h"
#include "menu.h"
#include "gimv_print.h"
#include "prefs.h"
#include "gimv_thumb_cache.h"
#ifdef ENABLE_INDEX
#include "gimv_index.h"
#include "gimv_index_view.h"
#include "gimv_index_notice.h"
#include "gimv_index_missing.h"
#include "gimv_index_search.h"
#include "gimv_dupl_win.h"
#include "gimv_thumb_clean.h"
#include "gimv_dupl_compare.h"
#endif


typedef enum {
   OPEN_FILE,
   OPEN_IMAGEWIN,
   OPEN_THUMBWIN,
   OPEN_THUMBTAB,
   OPEN_PREFS,
   OPEN_GIMV_INFO
} OpenItem;


typedef enum {
   CLOSE_FILE,
   CLOSE_THUMBWIN,
   CLOSE_THUMBTAB,
   CLOSE_PREFS,
   CLOSE_GIMV_INFO,
   CLOSE_ALL
} CloseItem;


typedef enum {
   CURRENT,
   NEXT,
   PREV,
   FIRST,
   LAST
} SwitchPage;


typedef enum {
   DIR_VIEW,
   THUMBNAIL_VIEW,
   PREVIEW,
   LOCATION_ENTRY,
   THUMBNAIL_SIZE_ENTRY
} FocusItem;

typedef enum {
   MENUBAR,
   TOOLBAR,
   TAB,
   STATUSBAR,
   DIR_TOOLBAR,
   PREVIEW_TAB,
   PREVIEW_INFO
} ShowItem;


typedef enum {
   LEFT,
   RIGHT
} MoveTabItem;


typedef enum {
   PERVIEW_NONE,
   PREVIEW_NEXT,
   PREVIEW_PREV,
   PREVIEW_SHAREDWIN,
   PREVIEW_NEWWIN,
   PREVIEW_POPUP,
   PREVIEW_ZOOM_IN,
   PREVIEW_ZOOM_OUT,
   PREVIEW_FIT,
   PREVIEW_ROTATE_CCW,
   PREVIEW_ROTATE_CW,
   PREVIEW_NAVWIN,
   PREVIEW_UP,
   PREVIEW_DOWN,
   PREVIEW_LEFT,
   PREVIEW_RIGHT,
   PREVIEW_OPEN_FOLDER,  /* an image of a collection: its folder */
   PREVIEW_LOUPE         /* while the button is pressed */
} PreviewPressType;


typedef enum {
   CLEAR_CACHE_NONE,
   CLEAR_CACHE_TAB,
   CLEAR_CACHE_ALL
} CacheClearType;


typedef enum {
   SLIDESHOW_START_FROM_FIRST,
   SLIDESHOW_START_FROM_SELECTED,
   SLIDESHOW_RANDOM_ORDER,
} SlideShowOrder;


typedef enum {
   SLIDESHOW_IMAGES_AND_MOVIES,
   SLIDESHOW_IMAGES_ONLY,
   SLIDESHOW_MOVIES_ONLY
} SlideShowFileType;


struct GimvThumbWinPriv_Tag {
   SlideShowOrder    slideshow_order;
   gboolean          slideshow_selected_only;
   SlideShowFileType slideshow_file_type;

   /* GTK4: replacement of adding/removing the window's accel groups */
   gboolean          key_accel_removed;
   gboolean          menubar_sensitive;
   guint             hook_menubar_id;

   /* GTK4: menu bar items (branches) can't be made insensitive, remember
      the state gimv_thumb_win_set_sensitive () wants for their sub menus */
   gboolean          file_menu_sensitive;
   gboolean          edit_menu_sensitive;

   /* the status bar: two pages in the preview, and which */
   GtkWidget        *spread_label;
};


static void       gimv_thumb_win_dispose             (GObject           *object);
static void       gimv_thumb_win_realize             (GtkWidget         *widget);
static gboolean   gimv_thumb_win_close_request       (GtkWindow         *window);

/* Parts of Thumbnail Window and utilities */
static void       create_gimv_thumb_win_menus        (GimvThumbWin   *tw);
static void       sync_widget_state_to_menu          (GimvThumbWin   *tw);
static GtkWidget *create_toolbar                     (GimvThumbWin   *tw,
                                                      GtkWidget      *container);
static void       gimv_thumb_win_get_layout          (GimvThumbwinComposeType *compose,
                                                      gint            layout);
static void       gimv_thumb_win_pane_set_visible    (GimvThumbWin   *tw,
                                                      GimvComponentType item);
static GtkWidget *thumbnail_window_contents_new      (GimvThumbWin   *tw);
static GtkWidget *side_notebook_new (GimvThumbWin *tw);
static GtkWidget *thumbnail_view_new                 (GimvThumbWin   *tw);
static gint       image_preview_action               (GimvImageView  *iv,
                                                      GimvEventButton *event,
                                                      gint            num);
static gint       cb_image_preview_pressed           (GimvImageView  *iv,
                                                      GimvEventButton *event,
                                                      gpointer        data);
static gint       cb_image_preview_clicked           (GimvImageView  *iv,
                                                      GimvEventButton *event,
                                                      gpointer        data);
static GtkWidget *image_preview_new                  (GimvThumbWin   *tw);
static void       add_accel_label_to_disp_mode_menu  (GimvThumbWin   *tw);
static void       hook_menubar_popovers              (GimvThumbWin   *tw);
static void       update_shortcut_state              (GimvThumbWin   *tw);
static void       location_entry_set_text            (GimvThumbWin   *tw,
                                                      GimvThumbView  *tv,
                                                      const gchar    *location);


/* Callback Functions for main menu */
static void cb_print                (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem  *widget);
static void cb_shortcuts            (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem  *widget);
static void cb_open                 (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *widget);
static void cb_close                (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *widget);
static void cb_select_all           (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *widget);
static void cb_bookmark             (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *widget);
#ifdef ENABLE_INDEX
static void cb_edit_tags            (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *widget);
#endif
static void cb_refresh_list         (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *widget);
static void cb_reload               (GimvThumbWin  *tw,
                                     ThumbLoadType  type,
                                     GimvMenuItem     *widget);
static void cb_clean_caches         (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem  *widget);
static void cb_clear_cache          (GimvThumbWin  *tw,
                                     CacheClearType type,
                                     GimvMenuItem     *widget);
#ifdef ENABLE_INDEX
static void cb_find_dupl_index      (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem  *widget);
static void cb_search_images        (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem  *widget);
static void cb_missing_images       (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *widget);
#endif
static void cb_names_utf8           (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem  *menuitem);
static void cb_file_operate         (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *menuitem);
static void cb_compare_images       (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem  *widget);
static void cb_find_similar         (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem  *widget);
static void cb_move_tab             (GimvThumbWin  *tw,
                                     MoveTabItem    sortitem,
                                     GimvMenuItem     *widget);
static void cb_cut_out_tab          (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *widget);
static void cb_switch_layout        (GimvThumbWin  *tw,
                                     gint          action,
                                     GimvMenuItem     *widget);
static void cb_switch_tab_pos       (GimvThumbWin  *tw,
                                     GtkPositionType pos,
                                     GimvMenuItem     *widget);
static void cb_slideshow            (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *widget);
static void cb_slideshow_order      (GimvThumbWin  *tw,
                                     SlideShowOrder action,
                                     GimvMenuItem     *widget);
static void cb_slideshow_selected   (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *widget);
static void cb_slideshow_file_type  (GimvThumbWin  *tw,
                                     SlideShowFileType action,
                                     GimvMenuItem     *widget);
static void cb_switch_page          (GimvThumbWin  *tw,
                                     SwitchPage     action,
                                     GimvMenuItem     *widget);
static void cb_focus                (GimvThumbWin  *tw,
                                     FocusItem      item,
                                     GimvMenuItem     *widget);
static void cb_toggle_view          (GimvThumbWin  *tw,
                                     GimvComponentType item,
                                     GimvMenuItem     *widget);
static void cb_toggle_show          (GimvThumbWin  *tw,
                                     ShowItem       action,
                                     GimvMenuItem     *widget);
static void cb_switch_player        (GimvThumbWin  *tw,
                                     GimvImageViewPlayerVisibleType visible,
                                     GimvMenuItem     *widget);
static void cb_toggle_maximize      (GimvThumbWin  *tw,
                                     guint          action,
                                     GimvMenuItem     *widget);
/*
  static void cb_toggle_fullscreen    (GimvThumbWin   *tw,
  guint          action,
  GimvMenuItem     *widget);
*/
static void cb_sort_item            (GimvThumbWin  *tw,
                                     GimvSortItem   sortitem,
                                     GimvMenuItem     *widget);
static void cb_sort_flag            (GimvThumbWin  *tw,
                                     GimvSortFlag   sortflag,
                                     GimvMenuItem     *widget);
static void cb_win_composition_menu (GimvMenuItem  *item,
                                     gpointer       data);

static void cb_file_submenu_show    (GtkWidget     *widget,
                                     GimvThumbWin  *tw);
static void cb_file_submenu_hide    (GtkWidget     *widget,
                                     GimvThumbWin  *tw);
static void cb_edit_submenu_show    (GtkWidget     *widget,
                                     GimvThumbWin  *tw);
static void cb_edit_submenu_hide    (GtkWidget     *widget,
                                     GimvThumbWin  *tw);
static void cb_view_submenu_show    (GtkWidget     *widget,
                                     GimvThumbWin  *tw);
static void cb_view_submenu_hide    (GtkWidget     *widget,
                                     GimvThumbWin  *tw);
static void cb_tab_submenu_show     (GtkWidget     *widget,
                                     GimvThumbWin  *tw);
static void cb_tab_submenu_hide     (GtkWidget     *widget,
                                     GimvThumbWin  *tw);

/* callback function for toolbar buttons */
static void cb_location_entry_enter              (GtkEditable  *entry,
                                                  GimvThumbWin *tw);
static void cb_location_entry_drag_data_received (GtkWidget *widget,
                                                  GimvDragContext  *context,
                                                  gint x, gint y,
                                                  GimvSelectionData *seldata,
                                                  guint     info,
                                                  guint     time,
                                                  gpointer  data);
static gboolean cb_location_entry_key_press (GtkWidget    *widget, 
                                             GimvEventKey  *event,
                                             GimvThumbWin *tw);
static void cb_open_button                  (GtkWidget    *widget,
                                             GimvThumbWin *tw);
static void cb_prefs_button                 (GtkWidget    *widget,
                                             GimvThumbWin *tw);
static void cb_previous_button              (GtkWidget    *widget,
                                             GimvThumbWin *tw);
static void cb_next_button                  (GtkWidget    *widget,
                                             GimvThumbWin *tw);
static void cb_refresh_button               (GtkWidget    *widget,
                                             GimvThumbWin *tw);
static void cb_skip_button                  (GtkWidget    *widget,
                                             GimvThumbWin *tw);
static void cb_stop_button                  (GtkWidget    *widget,
                                             GimvThumbWin *tw);
static gboolean cb_size_spinner_key_press   (GtkWidget    *widget, 
                                             GimvEventKey  *event,
                                             GimvThumbWin *tw);
static void cb_quit_button                  (GtkWidget    *widget,
                                             GimvThumbWin *tw);
static void cb_display_mode_menu            (GtkWidget    *widget,
                                             GimvThumbWin *tw);

/* other callback functions */
static void cb_thumb_notebook_page_reordered (GtkNotebook   *notebook,
                                              GtkWidget     *page,
                                              guint          pagenum,
                                              GimvThumbWin  *tw);
static void thumb_win_update_show_tabs (GimvThumbWin *tw);
static void thumb_tabs_update (GtkNotebook *notebook);
static void cb_thumb_notebook_switch_page_after (GtkNotebook  *notebook,
                                                 GtkWidget    *page,
                                                 gint          pagenum,
                                                 GimvThumbWin *tw);
static void cb_thumb_notebook_switch_page (GtkNotebook      *notebook,
                                           GtkWidget        *page,
                                           gint              pagenum,
                                           GimvThumbWin     *tw);
static void cb_tab_close_button_clicked   (GtkWidget        *button,
                                           GimvThumbWin     *tw);
static void cb_com_drag_begin             (GtkWidget        *widget,
                                           GimvDragContext   *context,
                                           gpointer          data);
static void cb_com_drag_data_get          (GtkWidget        *widget,
                                           GimvDragContext   *context,
                                           GimvSelectionData *seldata,
                                           guint             info,
                                           guint             time,
                                           gpointer          data);
static void cb_notebook_drag_begin    (GtkWidget        *widget,
                                       GimvDragContext  *context,
                                       gpointer          data);
static GtkWidget *notebook_drag_src_page (GtkNotebook *notebook);
static void cb_notebook_drag_data_received(GtkWidget        *widget,
                                           GimvDragContext   *context,
                                           gint x, gint y,
                                           GimvSelectionData *seldata,
                                           guint             info,
                                           guint             time,
                                           gpointer          data);
static void cb_tab_drag_data_received     (GtkWidget        *widget,
                                           GimvDragContext   *context,
                                           gint x, gint y,
                                           GimvSelectionData *seldata,
                                           guint             info,
                                           guint             time,
                                           gpointer          data);
static void cb_com_swap_drag_data_received(GtkWidget        *widget,
                                           GimvDragContext   *context,
                                           gint x, gint y,
                                           GimvSelectionData *seldata,
                                           guint             info,
                                           guint             time,
                                           gpointer          data);
static gboolean cb_focus_in               (GtkWidget        *widget,
                                           gpointer          event,
                                           GimvThumbWin     *tw);
static gboolean cb_focus_out              (GtkWidget        *widget,
                                           gpointer          event,
                                           GimvThumbWin     *tw);


/******************************************************************************
 *
 *   Parts of thumbnail window.
 *
 ******************************************************************************/
/* for main manu */
GimvMenuEntry gimv_thumb_win_menu_items[] =
{
   {N_("/_File"),                       NULL,         NULL,     0,               "<Branch>"},
   {N_("/_File/_Open..."),              "<control>F", cb_open,  OPEN_FILE,       NULL},
   {N_("/_File/New _Image Window"),     "<control>I", cb_open,  OPEN_IMAGEWIN,   NULL},
   {N_("/_File/New _Window"),           "<control>W", cb_open,  OPEN_THUMBWIN,   NULL},
   {N_("/_File/New _Tab"),              "<control>T", cb_open,  OPEN_THUMBTAB,   NULL},
   {N_("/_File/---"),                   NULL,         NULL,     0,               "<Separator>"},
   {N_("/_File/_Print..."),             "<control>P", cb_print, 0,               NULL},
   {N_("/_File/---"),                   NULL,         NULL,     0,               "<Separator>"},
   {N_("/_File/Close Ta_b"),            "Q",          cb_close, CLOSE_THUMBTAB,  NULL},
   {N_("/_File/_Close Window"),         "<control>Q", cb_close, CLOSE_THUMBWIN,  NULL},
   {N_("/_File/_Quit"),                 "<control>C", cb_close, CLOSE_ALL,       NULL},

   {N_("/_Edit"),                       NULL,         NULL,             0,            "<Branch>"},
   {N_("/_Edit/_Select All"),           "<control>A", cb_select_all,    TRUE,         NULL},
   {N_("/_Edit/U_nselect All"),         "<control>N", cb_select_all,    FALSE,        NULL},
   {N_("/_Edit/---"),                   NULL,         NULL,             0,            "<Separator>"},
   {N_("/_Edit/_Refresh List"),         "<shift><control>R", cb_refresh_list,   0,    NULL},
   {N_("/_Edit/Reload _Cache"),         "<shift>R",   cb_reload,        LOAD_CACHE,   NULL},
   {N_("/_Edit/_Update All Thumbnails"), "<control>R", cb_reload,        CREATE_THUMB, NULL},
   {N_("/_Edit/---"),                   NULL,         NULL,             0,            "<Separator>"},
   /*
   {N_("/_Edit/Clear cache for _this tab"), NULL,     cb_clear_cache,   CLEAR_CACHE_TAB, NULL},
   */
   {N_("/_Edit/R_ename..."),            "<shift>E",   cb_file_operate,  FILE_RENAME, NULL},
   {N_("/_Edit/File Names to _UTF-8..."), NULL,       cb_names_utf8,    0,           NULL},
   {N_("/_Edit/Co_py Files To..."),     "<shift>C",   cb_file_operate,  FILE_COPY,   NULL},
   {N_("/_Edit/_Move Files To..."),     "<shift>M",   cb_file_operate,  FILE_MOVE,   NULL},
   {N_("/_Edit/_Link Files To..."),     "<shift>L",   cb_file_operate,  FILE_LINK,   NULL},
   {N_("/_Edit/Remo_ve Files..."),       "<del>",      cb_file_operate,  FILE_REMOVE, NULL},
   {N_("/_Edit/---"),                   NULL,         NULL,             0,            "<Separator>"},
   /* no key: one can be given in ~/.gimv/keyaccelrc */
#ifdef ENABLE_INDEX
   {N_("/_Edit/Edit Ta_gs..."),         NULL,         cb_edit_tags,     0,            NULL},
#endif
   {N_("/_Edit/Boo_kmark..."),          NULL,         cb_bookmark,      0,            NULL},
   {N_("/_Edit/---"),                   NULL,         NULL,             0,            "<Separator>"},
   {N_("/_Edit/_Options..."),           "<control>O", cb_open,          OPEN_PREFS,   NULL},
   {N_("/_Edit/Keyboard S_hortcuts..."), NULL,        cb_shortcuts,     0,            NULL},

   {N_("/_View"), NULL, NULL, 0, "<Branch>"},

   {N_("/_Tab"),                       NULL,         NULL,              0,              "<Branch>"},
   {N_("/_Tab/_Tab Position"),         NULL,         NULL,              0,              "<Branch>"},  
   {N_("/_Tab/_Tab Position/_Top"),    NULL,         cb_switch_tab_pos, GTK_POS_TOP,    "<RadioItem>"},  
   {N_("/_Tab/_Tab Position/_Bottom"), NULL,         cb_switch_tab_pos, GTK_POS_BOTTOM, "/Tab/Tab Position/Top"},  
   {N_("/_Tab/_Tab Position/_Left"),   NULL,         cb_switch_tab_pos, GTK_POS_LEFT,   "/Tab/Tab Position/Bottom"},  
   {N_("/_Tab/_Tab Position/_Right"),  NULL,         cb_switch_tab_pos, GTK_POS_RIGHT,  "/Tab/Tab Position/Left"},  
   {N_("/_Tab/---"),                   NULL,         NULL,              0,              "<Separator>"},
   {N_("/_Tab/_First Page"),           "k",          cb_switch_page,    FIRST,          NULL},
   {N_("/_Tab/_Last Page"),            "J",          cb_switch_page,    LAST,           NULL},
   {N_("/_Tab/_Next Page"),            "L",          cb_switch_page,    NEXT,           NULL},
   {N_("/_Tab/_Previous Page"),        "H",          cb_switch_page,    PREV,           NULL},
   {N_("/_Tab/---"),                   NULL,         NULL,              0,              "<Separator>"},
   {N_("/_Tab/Move Tab For_ward"),     "<shift>F",   cb_move_tab,       LEFT,           NULL},
   {N_("/_Tab/Move Tab _Backward"),    "<shift>B",   cb_move_tab,       RIGHT,          NULL},
   {N_("/_Tab/_Detach Tab"),           "<control>D", cb_cut_out_tab,    0,              NULL},

   {N_("/_Action"),                        NULL,            NULL,     0,              "<Branch>"},
   {N_("/_Action/_Focus"),                 NULL,            NULL,     0,              "<Branch>"},
   {N_("/_Action/_Focus/_Directory View"), "<shift><alt>D", cb_focus, DIR_VIEW,       NULL},
   {N_("/_Action/_Focus/_Thumbnail View"), "<shift><alt>T", cb_focus, THUMBNAIL_VIEW, NULL},
   {N_("/_Action/_Focus/_Preview"),        "<shift><alt>P", cb_focus, PREVIEW,        NULL},
   {N_("/_Action/_Focus/_Location Entry"), "<shift><alt>L", cb_focus, LOCATION_ENTRY, NULL},
#if 0
   {N_("/_Action/_Directory View"),        NULL,            NULL,     0,              "<Branch>"},
   {N_("/_Action/_Thumbnail View"),        NULL,            NULL,     0,              "<Branch>"},
   {N_("/_Action/_Preview"),               NULL,            NULL,     0,              "<Branch>"},
   {N_("/_Action/_Preview/_Next"),         NULL,            cb_preview_move,     0,   NULL},
   {N_("/_Action/_Preview/_Previous"),     NULL,            cb_preview_move,     0,   NULL},
#endif

   {N_("/Too_ls"),                      NULL,         NULL,              0,              "<Branch>"},
   {N_("/Too_ls/_Clear All Caches"),     NULL,         cb_clear_cache,    CLEAR_CACHE_ALL, NULL},
   {N_("/Too_ls/Clean _Up Thumbnail Caches..."), NULL, cb_clean_caches,   0,               NULL},
#ifdef ENABLE_INDEX
   {N_("/Too_ls/_Missing Images..."),    NULL,         cb_missing_images, 0,               NULL},
   {N_("/Too_ls/_Search Images..."),     NULL,         cb_search_images,  0,               NULL},
#endif
   {N_("/Too_ls/---"),                  NULL,         NULL,              0,              "<Separator>"},
   {N_("/Too_ls/_Find Duplicates..."),  NULL,         cb_find_similar,   0,              NULL},
#ifdef ENABLE_INDEX
   {N_("/Too_ls/Find Duplicates in the _Index..."), NULL, cb_find_dupl_index, 0,       NULL},
#endif
   {N_("/Too_ls/C_ompare Images..."),   NULL,         cb_compare_images, 0,              NULL},
   {N_("/Too_ls/---"),                  NULL,         NULL,              0,              "<Separator>"},
   {N_("/Too_ls/Set as _Wallpaper"),   NULL,         NULL,              0,               "<Branch>"},

   {N_("/_Help"), NULL, NULL, 0, "<LastBranch>"},
   {NULL, NULL, NULL, 0, NULL},
};


/* for "View" sub menu */
GimvMenuEntry gimv_thumb_win_view_items [] =
{
   {N_("/_Sort File List"),        NULL,         NULL,                 0,              "<Branch>"},
   {N_("/_Layout"),                NULL,         NULL,                 0,              "<Branch>"},  
   {N_("/_Layout/Layout_0"),       "<control>0", cb_switch_layout,     0,              "<RadioItem>"},  
   {N_("/_Layout/Layout_1"),       "<control>1", cb_switch_layout,     1,              "/Layout/Layout0"},  
   {N_("/_Layout/Layout_2"),       "<control>2", cb_switch_layout,     2,              "/Layout/Layout1"},  
   {N_("/_Layout/Layout_3"),       "<control>3", cb_switch_layout,     3,              "/Layout/Layout2"},  
   {N_("/_Layout/Layout_4"),       "<control>4", cb_switch_layout,     4,              "/Layout/Layout3"},  
   {N_("/_Layout/_Custom"),        NULL,         cb_switch_layout,     -1,             "/Layout/Layout4"},  
   {N_("/_Layout/---"),            NULL,         NULL,                 0,              "<Separator>"},
   {N_("/_Layout/Window _Composition"), NULL,    NULL,                 0,              "<Branch>"},  

   {N_("/---"),                    NULL,         NULL,                 0,              "<Separator>"},

   {N_("/S_lideshow"),            "<control>S",  cb_slideshow,         0,              NULL},
   {N_("/Slideshow Opt_ions"),    NULL,          NULL,                 0,                       "<Branch>"},  
   {N_("/Slideshow Opt_ions/Start from the _First"),   NULL, cb_slideshow_order,     SLIDESHOW_START_FROM_FIRST,    "<RadioItem>"},
   {N_("/Slideshow Opt_ions/Start from the Se_lected"),NULL, cb_slideshow_order,     SLIDESHOW_START_FROM_SELECTED, "/Slideshow Options/Start from the first"},
   {N_("/Slideshow Opt_ions/_Random Order"),           NULL, cb_slideshow_order,     SLIDESHOW_RANDOM_ORDER,        "/Slideshow Options/Start from the selected"},
   {N_("/Slideshow Opt_ions/---"),                     NULL, NULL,                   0,                             "<Separator>"},
   {N_("/Slideshow Opt_ions/_Selected Only"),          NULL, cb_slideshow_selected,  0,                             "<CheckItem>"},
   {N_("/Slideshow Opt_ions/---"),                     NULL, NULL,                   0,                             "<Separator>"},
   {N_("/Slideshow Opt_ions/Images _and Movies"),      NULL, cb_slideshow_file_type, SLIDESHOW_IMAGES_AND_MOVIES,   "<RadioItem>"},
   {N_("/Slideshow Opt_ions/_Images Only"),            NULL, cb_slideshow_file_type, SLIDESHOW_IMAGES_ONLY,         "/Slideshow Options/Images and movies"},
   {N_("/Slideshow Opt_ions/_Movies Only"),            NULL, cb_slideshow_file_type, SLIDESHOW_MOVIES_ONLY,         "/Slideshow Options/Images only"},

   {N_("/---"),                    NULL,         NULL,                 0,              "<Separator>"},

   {N_("/_Directory View"),        "<shift>D",   cb_toggle_view,       GIMV_COM_DIR_VIEW,   "<ToggleItem>"},
   {N_("/_Preview"),               "<shift>P",   cb_toggle_view,       GIMV_COM_IMAGE_VIEW, "<ToggleItem>"},
   {N_("/_Menubar"),              "M",          cb_toggle_show,       MENUBAR,        "<ToggleItem>"},
   {N_("/T_oolbar"),              "N",          cb_toggle_show,       TOOLBAR,        "<CheckItem>"},
   {N_("/Dir_View Toolbar"),      "<shift>N",   cb_toggle_show,       DIR_TOOLBAR,    "<CheckItem>"},
   {N_("/St_atusbar"),            "V",          cb_toggle_show,       STATUSBAR,      "<CheckItem>"},
   {N_("/_Tab"),                   "B",          cb_toggle_show,       TAB,            "<CheckItem>"},
   {N_("/Ta_b (Preview)"),         "<shift>Z",   cb_toggle_show,       PREVIEW_TAB,    "<CheckItem>"},
   {N_("/_Information (Preview)"), "<shift>I",   cb_toggle_show,       PREVIEW_INFO,   "<CheckItem>"},
   {N_("/_Player"),                NULL,         NULL,                 0,              "<Branch>"},  
   {N_("/_Player/_Show"),          NULL,         cb_switch_player,     GimvImageViewPlayerVisibleShow, "<RadioItem>"},  
   {N_("/_Player/_Hide"),          NULL,         cb_switch_player,     GimvImageViewPlayerVisibleHide, "/Player/Show"},  
   {N_("/_Player/_Auto"),          NULL,         cb_switch_player,     GimvImageViewPlayerVisibleAuto, "/Player/Hide"},  

   {N_("/---"),                    NULL,         NULL,                 0,              "<Separator>"},

   {N_("/Ma_ximize"),              "F",          cb_toggle_maximize,   0,              "<ToggleItem>"},
   /* {N_("/_Full Screen"),        "F",          cb_toggle_fullscreen, 0,              "<ToggleItem>"}, */
   {NULL, NULL, NULL, 0, NULL},
};


/* for "Sort File List" sub menu */
GimvMenuEntry gimv_thumb_win_sort_items [] =
{
   {N_("/by _Name"),               NULL, cb_sort_item,      GIMV_SORT_NAME,   "<RadioItem>"},
   {N_("/by _Access Time"),        NULL, cb_sort_item,      GIMV_SORT_ATIME,  "/by Name"},
   {N_("/by _Modification Time"),  NULL, cb_sort_item,      GIMV_SORT_MTIME,  "/by Access Time"},
   {N_("/by Date Ta_ken"),         NULL, cb_sort_item,      GIMV_SORT_DATE,   "/by Modification Time"},
   {N_("/by _Change Time"),        NULL, cb_sort_item,      GIMV_SORT_CTIME,  "/by Date Taken"},
   {N_("/by _Size"),               NULL, cb_sort_item,      GIMV_SORT_SIZE,   "/by Change Time"},
   {N_("/by _Type"),               NULL, cb_sort_item,      GIMV_SORT_TYPE,   "/by Size"},
   {N_("/by Image _Width"),        NULL, cb_sort_item,      GIMV_SORT_WIDTH,  "/by Type"},
   {N_("/by Image _Height"),       NULL, cb_sort_item,      GIMV_SORT_HEIGHT, "/by Image Width"},
   {N_("/by Image Ar_ea"),         NULL, cb_sort_item,      GIMV_SORT_AREA,   "/by Image Height"},
   {N_("/by _Bookmark"),           NULL, cb_sort_item,      GIMV_SORT_BOOKMARK, "/by Image Area"},
   {N_("/---"),                    NULL, NULL,              0,                "<Separator>"},
   {N_("/_Reverse Order"),         NULL, cb_sort_flag,      GIMV_SORT_REVERSE,"<CheckItem>"},
   {N_("/---"),                    NULL, NULL,              0,                "<Separator>"},
   {N_("/Case _Insensitive"),      NULL, cb_sort_flag,      GIMV_SORT_CASE_INSENSITIVE, "<CheckItem>"},
   {N_("/Mix _Directories and Files"), NULL, cb_sort_flag,      GIMV_SORT_DIR_INSENSITIVE,  "<CheckItem>"},
   {N_("/_Numbers by Value"),      NULL, cb_sort_flag,      GIMV_SORT_NUMERIC,          "<CheckItem>"},
   {NULL, NULL, NULL, 0, NULL},
};


/* for layout */
GimvThumbwinComposeType compose_type[] =
{
   {TRUE,  FALSE, FALSE, {GIMV_COM_DIR_VIEW,   GIMV_COM_THUMB_VIEW, GIMV_COM_IMAGE_VIEW}},
   {TRUE,  FALSE, TRUE,  {GIMV_COM_IMAGE_VIEW, GIMV_COM_DIR_VIEW,   GIMV_COM_THUMB_VIEW}},
   {FALSE, TRUE,  TRUE,  {GIMV_COM_IMAGE_VIEW, GIMV_COM_DIR_VIEW,   GIMV_COM_THUMB_VIEW}},
   {TRUE,  FALSE, TRUE,  {GIMV_COM_THUMB_VIEW, GIMV_COM_DIR_VIEW,   GIMV_COM_IMAGE_VIEW}},
   {FALSE, TRUE,  TRUE,  {GIMV_COM_THUMB_VIEW, GIMV_COM_DIR_VIEW,   GIMV_COM_IMAGE_VIEW}},
};
gint compose_type_num = sizeof (compose_type) / sizeof (compose_type[0]);


static gboolean win_comp[][3] = {
   {TRUE,  FALSE, FALSE},
   {FALSE, TRUE,  FALSE},
   {TRUE,  FALSE, TRUE},
   {FALSE, TRUE,  TRUE},
   {FALSE, FALSE, FALSE},
   {TRUE,  TRUE,  FALSE},
};


static GList *ThumbWinList = NULL;


G_DEFINE_TYPE (GimvThumbWin, gimv_thumb_win, GTK_TYPE_WINDOW)

#define parent_class gimv_thumb_win_parent_class


static void
gimv_thumb_win_class_init (GimvThumbWinClass *klass)
{
   GObjectClass *gobject_class;
   GtkWidgetClass *widget_class;
   GtkWindowClass *window_class;

   gobject_class = (GObjectClass *) klass;
   widget_class = (GtkWidgetClass *) klass;
   window_class = (GtkWindowClass *) klass;

   gobject_class->dispose = gimv_thumb_win_dispose;

   widget_class->realize         = gimv_thumb_win_realize;
   window_class->close_request   = gimv_thumb_win_close_request;
}


static void
gimv_thumb_win_init (GimvThumbWin *tw)
{
   GtkWidget *vbox, *hbox;
   GtkWidget *separator;
   GtkWidget *entry;
   gint num, summary_mode;
   gboolean loading;
   gchar **summary_mode_labels = NULL;

   tw->dv            = NULL;
   tw->iv            = NULL;
   tw->cv            = NULL;
   tw->filenum       = 0;
   tw->pagenum       = 0;
   tw->filesize      = 0;
   tw->newpage_count = 0;
   tw->open_dialog   = NULL;
   tw->pane_size1    = conf.thumbwin_pane_size1;
   tw->pane_size2    = conf.thumbwin_pane_size2;
   tw->show_dirview  = conf.thumbwin_show_dir_view;
   tw->show_preview  = conf.thumbwin_show_preview;
   tw->player_visible= conf.preview_player_visible;
   tw->layout_type   = conf.thumbwin_layout_type;
   tw->tab_pos       = conf.thumbwin_tab_pos;
   tw->sortitem      = conf.thumbwin_sort_type;
   tw->sortflags     = 0;
   if (conf.thumbwin_sort_reverse)
      tw->sortflags |= GIMV_SORT_REVERSE;
   if (conf.thumbwin_sort_ignore_case)
      tw->sortflags |= GIMV_SORT_CASE_INSENSITIVE;
   if (conf.thumbwin_sort_ignore_dir)
      tw->sortflags |= GIMV_SORT_DIR_INSENSITIVE;
   if (conf.thumbwin_sort_numeric)
      tw->sortflags |= GIMV_SORT_NUMERIC;
   tw->changing_layout = FALSE;

   tw->priv = g_new0 (GimvThumbWinPriv, 1);
   tw->priv->slideshow_order         = SLIDESHOW_START_FROM_FIRST;
   tw->priv->slideshow_selected_only = FALSE;
   tw->priv->slideshow_file_type     = SLIDESHOW_IMAGES_AND_MOVIES;
   tw->priv->key_accel_removed       = FALSE;
   tw->priv->menubar_sensitive       = TRUE;
   tw->priv->hook_menubar_id         = 0;
   tw->priv->file_menu_sensitive     = TRUE;
   tw->priv->edit_menu_sensitive     = TRUE;

   ThumbWinList = g_list_append (ThumbWinList, tw);

   /* window */
   gtk_widget_set_name (GTK_WIDGET (tw), "ThumbWin");
   gtk_window_set_title (GTK_WINDOW (tw),
                         _(GIMV_PROG_NAME" -Thumbnail Window-"));
   /* GTK4: gtk_window_set_wmclass () is gone (no replacement) */
   gtk_window_set_default_size (GTK_WINDOW(tw),
                                conf.thumbwin_width, conf.thumbwin_height);
   gtk_window_set_resizable (GTK_WINDOW(tw), TRUE);

   /* Main vbox */
   vbox = gimv_vbox_new (FALSE, 0);
   tw->main_vbox = vbox;
   gimv_container_add (GTK_WIDGET (tw), vbox);
   gtk_widget_set_visible (vbox, TRUE);

   /* Menu Bar */
   /* GTK4: GtkHandleBox is gone, use a plain box */
   tw->menubar_handle = gimv_hbox_new (FALSE, 0);
   gtk_widget_set_name (tw->menubar_handle, "MenuBarContainer");
   gimv_container_set_border_width (GTK_WIDGET (tw->menubar_handle), 2);
   gimv_box_pack_start(GTK_BOX(vbox), tw->menubar_handle, FALSE, FALSE, 0);
   gtk_widget_set_visible (tw->menubar_handle, TRUE);

   /* toolbar */
   tw->toolbar_handle = gimv_hbox_new (FALSE, 0);
   gtk_widget_set_name (tw->toolbar_handle, "ToolBarContainer");
   gimv_container_set_border_width (GTK_WIDGET (tw->toolbar_handle), 2);
   gimv_box_pack_start(GTK_BOX(vbox), tw->toolbar_handle, FALSE, FALSE, 0);
   gtk_widget_set_visible (tw->toolbar_handle, TRUE);

   hbox = gimv_hbox_new (FALSE, 0);
   gimv_box_pack_start (GTK_BOX (tw->toolbar_handle), hbox, TRUE, TRUE, 0);
   gtk_widget_set_visible (hbox, TRUE);

   tw->toolbar = create_toolbar (tw, tw->toolbar_handle);
   gimv_box_pack_start (GTK_BOX (hbox), tw->toolbar, FALSE, FALSE, 0);
   gtk_widget_set_visible (tw->toolbar, TRUE);
   gtkutil_toolbar_set_style (tw->toolbar, conf.thumbwin_toolbar_style);

   /* location entry */
   tw->location_entry = entry = gtk_entry_new ();
   gtk_widget_set_name (tw->location_entry, "LocationEntry");
   gimv_box_pack_start (GTK_BOX (hbox), entry, TRUE, TRUE, 0);
   gimv_event_connect_after (GTK_WIDGET (entry), GIMV_EVENT_KEY_PRESS, G_CALLBACK(cb_location_entry_key_press), tw);
   dnd_dest_set (tw->location_entry, dnd_types_uri, dnd_types_uri_num);
   gimv_dnd_connect (GTK_WIDGET (tw->location_entry), GIMV_DND_DRAG_DATA_RECEIVED, G_CALLBACK (cb_location_entry_drag_data_received), tw);
   g_signal_connect(G_OBJECT (tw->location_entry), "activate",
                      G_CALLBACK (cb_location_entry_enter), tw);
   gimv_event_connect (GTK_WIDGET (tw->location_entry), GIMV_EVENT_FOCUS_IN, G_CALLBACK (cb_focus_in), tw);
   gimv_event_connect (GTK_WIDGET (tw->location_entry), GIMV_EVENT_FOCUS_OUT, G_CALLBACK (cb_focus_out), tw);
   gtk_widget_set_visible (entry, TRUE);

   /* option menu for display mode */
   if (!summary_mode_labels)
      summary_mode_labels = gimv_thumb_view_get_summary_mode_labels (&num);

   summary_mode = gimv_thumb_view_label_to_num (conf.thumbwin_disp_mode);
   tw->thumbview_summary_mode = gimv_thumb_view_num_to_label (summary_mode);
   if (summary_mode < 0)
      summary_mode = gimv_thumb_view_label_to_num (GIMV_THUMB_VIEW_DEFAULT_SUMMARY_MODE);

   tw->summary_mode_menu = create_option_menu ((const gchar **)summary_mode_labels,
                                               summary_mode,
                                               cb_display_mode_menu, tw);
   gtk_widget_set_name (tw->summary_mode_menu, "DispModeOptionMenu");
   add_accel_label_to_disp_mode_menu (tw);
   gimv_box_pack_end (GTK_BOX (hbox), tw->summary_mode_menu, FALSE, FALSE, 0);
   gtk_widget_set_visible (tw->summary_mode_menu, TRUE);

   /* separator */
   separator = gtk_separator_new (GTK_ORIENTATION_HORIZONTAL);
   gimv_box_pack_start (GTK_BOX (vbox), separator, FALSE, FALSE, 0);
   gtk_widget_set_visible (separator, TRUE);

   /* main contents */
   tw->main_contents = thumbnail_window_contents_new (tw);
   gtk_widget_set_name (tw->main_contents, "MainArea");
   /* GTK2: gtk_container_add () = pack_start (expand, fill) */
   gimv_box_pack_start (GTK_BOX (vbox), tw->main_contents, TRUE, TRUE, 0);
   gtk_widget_set_visible (tw->main_contents, TRUE);

   /* status bar */
   hbox = gimv_hbox_new (FALSE, 0);
   gtk_widget_set_name (hbox, "StatusBarContainer");
   tw->status_bar_container = hbox;
   gimv_box_pack_end (GTK_BOX (vbox), hbox, FALSE, FALSE, 0);
   gtk_widget_set_visible (hbox, TRUE);

   tw->status_bar1 = gimv_statusbar_new ();
   gtk_widget_set_name (tw->status_bar1, "StatusBar1");
   gimv_widget_set_size(tw->status_bar1, 150, -1);
   gimv_box_pack_start (GTK_BOX (hbox), tw->status_bar1, TRUE, TRUE, 0);
   gtk_widget_set_visible (tw->status_bar1, TRUE);
   gimv_statusbar_set_text (tw->status_bar1, _("New Window"));

   tw->status_bar2 = gimv_statusbar_new ();
   gtk_widget_set_name (tw->status_bar2, "StatusBar2");
   gimv_widget_set_size(tw->status_bar2, 150, -1);
   gimv_box_pack_start (GTK_BOX (hbox), tw->status_bar2, TRUE, TRUE, 0);
   gtk_widget_set_visible (tw->status_bar2, TRUE);

#ifdef ENABLE_INDEX
   tw->index_label = gtk_label_new (gimv_index_get_status_text ());
   gtk_widget_set_name (tw->index_label, "IndexStatus");
   /* short; the details (and why) in the tooltip */
   gtk_widget_set_tooltip_text (tw->index_label, gimv_index_get_status_tooltip ());
   gtk_widget_set_margin_start (tw->index_label, 4);
   gtk_widget_set_margin_end (tw->index_label, 4);
   gtk_widget_set_margin_top (tw->index_label, 3);
   gtk_widget_set_margin_bottom (tw->index_label, 3);
   gimv_box_pack_start (GTK_BOX (hbox), tw->index_label, FALSE, FALSE, 0);
   gtk_widget_set_visible (tw->index_label,
                           gimv_index_get_state () != GIMV_INDEX_STATE_OFF);
   tw->notice_button = gimv_index_notice_button_new ();
   gtk_menu_button_set_has_frame (GTK_MENU_BUTTON (tw->notice_button), FALSE);
   gimv_box_pack_start (GTK_BOX (hbox), tw->notice_button, FALSE, FALSE, 0);
#endif

   tw->priv->spread_label = gtk_label_new (NULL);
   gtk_widget_set_name (tw->priv->spread_label, "SpreadStatus");
   gtk_widget_set_tooltip_text (tw->priv->spread_label,
                                _("The preview shows two pages (the right button menu: Two Pages, T)"));
   /* as the status bars beside it (gimv_statusbar_new ()): the same
      height, so that a row made lower cuts their margins, not the text */
   gtk_widget_set_margin_start (tw->priv->spread_label, 6);
   gtk_widget_set_margin_end (tw->priv->spread_label, 6);
   /* the room above and below the text: padding (gimv.css), in the box
      drawn again with it (gimv_status_label_repaint ()) */
   gtk_label_set_single_line_mode (GTK_LABEL (tw->priv->spread_label), TRUE);
   /* next to the progress bar (of a fixed width): not moved by the texts
      of the index or its notices before it (moved, a little of the text
      drawn before was seen left in some environments) */
   gimv_box_pack_start (GTK_BOX (hbox), tw->priv->spread_label, FALSE, FALSE, 0);
   gtk_widget_set_visible (tw->priv->spread_label, FALSE);

   tw->progressbar = gtk_progress_bar_new();
   gtk_widget_set_name (tw->progressbar, "ProgressBar");
   /* in the middle of the row; its trough not drawn (see gimv.css: an
      empty one at the top of the row looked like a shadow) */
   gtk_widget_set_valign (tw->progressbar, GTK_ALIGN_CENTER);
   gtk_widget_add_css_class (tw->progressbar, "gimv-status-progress");
   gimv_box_pack_end (GTK_BOX (hbox), tw->progressbar, FALSE, FALSE, 0);
   gtk_widget_set_visible (tw->progressbar, TRUE);

   /* create menus */
   create_gimv_thumb_win_menus (tw);
   sync_widget_state_to_menu (tw);

   /* create new tab */
   /* gimv_thumb_win_create_new_tab (tw); */

   loading = files_loader_query_loading ();
   if (loading) gimv_thumb_win_set_sensitive (tw, GIMV_THUMB_WIN_STATUS_LOADING);
}


GtkWidget *
gimv_thumb_win_new (void)
{
   GimvThumbWin *tw = g_object_new (GIMV_TYPE_THUMB_WIN, NULL);

   return GTK_WIDGET (tw);
}


GimvThumbWin *
gimv_thumb_win_open_window (void)
{
   GimvThumbWin *tw = GIMV_THUMB_WIN (gimv_thumb_win_new());

   gtk_widget_set_visible (GTK_WIDGET (tw), TRUE);

#ifdef ENABLE_INDEX
   /* the "Date" tab is there as soon as directories are given for the index */
   gimv_index_tabs_sync (tw);
#endif

   return tw;
}


static void
gimv_thumb_win_dispose (GObject *object)
{
   GimvThumbWin *tw = GIMV_THUMB_WIN (object);
   GimvThumbView *tv;
   GList *node;
   gboolean first_time = g_list_find (ThumbWinList, tw) ? TRUE : FALSE;

   /* dispose may be run more than once */
   if (first_time) {
      /* for inhibiting Gtk-WARNING */
      tw->location_entry = NULL;
      tw->button.size_spin = NULL;
      tw->summary_mode_menu = NULL;

      node = g_list_first (gimv_thumb_view_get_list());
      while (node) {
         tv = node->data;
         node = g_list_next (node);

         if (tv->tw == tw) {
            if (tv->progress) {
               tv->progress->status = WINDOW_DESTROYED;
            } else {
               g_object_unref (G_OBJECT (tv));
            }
         }

      }

      ThumbWinList = g_list_remove (ThumbWinList, tw);
      if (tw->info_panel) gimv_info_panel_shutdown (tw->info_panel);
      tw->info_panel = NULL;
      tw->info_paned = NULL;
   }

   if (tw->priv) {
      if (tw->priv->hook_menubar_id)
         g_source_remove (tw->priv->hook_menubar_id);
      g_free(tw->priv);
      tw->priv = NULL;
   }

   G_OBJECT_CLASS (parent_class)->dispose (object);

   /* quit when last window */
   if (first_time && !gimv_image_win_get_list() && !gimv_thumb_win_get_list()) {
      gimv_quit();
   }
}


static void
gimv_thumb_win_realize (GtkWidget *widget)
{
   GimvThumbWin *tw = GIMV_THUMB_WIN (widget);

   if (GTK_WIDGET_CLASS (parent_class)->realize)
      GTK_WIDGET_CLASS (parent_class)->realize (widget);

   gimv_icon_stock_set_window_icon (GTK_WIDGET(tw), "gimv_icon");
   if (tw->dv && tw->dv->dirtree)
      gtk_widget_grab_focus (tw->dv->dirtree);
}


/* GTK2: "delete_event" class handler */
static gboolean
gimv_thumb_win_close_request (GtkWindow *window)
{
   GimvThumbWin *tw = GIMV_THUMB_WIN (window);
   GimvThumbView *tv;
   GList *node;

   if (GTK_WINDOW_CLASS (parent_class)->close_request)
      if (GTK_WINDOW_CLASS (parent_class)->close_request (window))
         return TRUE;

   if (tw->status == GIMV_THUMB_WIN_STATUS_CHECKING_DUPLICATE) return TRUE;

   node = g_list_first (gimv_thumb_view_get_list());
   while (node) {
      tv = node->data;
      node = g_list_next (node);

      if (tv->tw == tw) {
         /* do not destroy this window while loading */
         if (tv->progress) {
            return TRUE;
         }
      }
   }

   if (g_list_length (ThumbWinList) == 1 && conf.thumbwin_save_win_state)
      gimv_thumb_win_save_state (tw);

   return FALSE;
}


/*
 *  GTK4 port: pictures of the layouts / compositions for the menus.  The
 *  GTK2 version showed small button tables (create_composition_icon ()) in
 *  the composition menu only; the layouts had bare names.  Drawn with cairo
 *  (64x64 PNG, shown at 36 px): D = directory view, T = thumbnail view,
 *  P = preview.
 */
#define LAYOUT_ICON_SIZE 64

typedef struct {
   gdouble x, y, w, h;
} LayoutRect;


static cairo_status_t
layout_icon_write (void *closure, const unsigned char *data, unsigned int length)
{
   g_byte_array_append (closure, data, length);
   return CAIRO_STATUS_SUCCESS;
}


static void
layout_icon_split (const LayoutRect *area, gboolean horizontal, gdouble first,
                   LayoutRect *r1, LayoutRect *r2)
{
   *r1 = *r2 = *area;
   if (horizontal) {
      r1->w = area->w * first;
      r2->x = area->x + r1->w;
      r2->w = area->w - r1->w;
   } else {
      r1->h = area->h * first;
      r2->y = area->y + r1->h;
      r2->h = area->h - r1->h;
   }
}


static GIcon *
layout_icon_new (const GimvThumbwinComposeType *compose, gboolean letters)
{
   const gdouble m = 4.0, s = LAYOUT_ICON_SIZE;
   cairo_surface_t *surface;
   cairo_t *cr;
   LayoutRect area = { m, m, s - 2 * m, s - 2 * m }, pane2, cell[3];
   gdouble f;
   GByteArray *png;
   GBytes *bytes;
   GIcon *icon;
   gint i;

   /* the single widget of pane1 (widget_type[0]) and its share */
   if (compose->pane1_horizontal == compose->pane2_horizontal)
      f = 1.0 / 3.0;                       /* three in a row */
   else if (letters && compose->widget_type[0] == GIMV_COM_DIR_VIEW)
      f = 0.375;                           /* the directory tree is narrow */
   else
      f = 0.5;

   if (compose->pane2_attach_to_child1)
      layout_icon_split (&area, compose->pane1_horizontal, 1.0 - f, &pane2, &cell[0]);
   else
      layout_icon_split (&area, compose->pane1_horizontal, f, &cell[0], &pane2);
   layout_icon_split (&pane2, compose->pane2_horizontal, 0.5, &cell[1], &cell[2]);

   surface = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, s, s);
   cr = cairo_create (surface);

   /* frame */
   cairo_new_sub_path (cr);
   cairo_arc (cr, s - m - 5, m + 5, 5, -G_PI / 2, 0);
   cairo_arc (cr, s - m - 5, s - m - 5, 5, 0, G_PI / 2);
   cairo_arc (cr, m + 5, s - m - 5, 5, G_PI / 2, G_PI);
   cairo_arc (cr, m + 5, m + 5, 5, G_PI, 3 * G_PI / 2);
   cairo_close_path (cr);
   cairo_set_source_rgb (cr, 0xf5 / 255.0, 0xf5 / 255.0, 0xf5 / 255.0);
   cairo_fill_preserve (cr);
   cairo_set_source_rgb (cr, 0x66 / 255.0, 0x66 / 255.0, 0x66 / 255.0);
   cairo_set_line_width (cr, 4);
   cairo_stroke (cr);

   /* dividers */
   cairo_set_line_width (cr, 3);
   for (i = 0; i < 3; i++) {
      cairo_rectangle (cr, cell[i].x, cell[i].y, cell[i].w, cell[i].h);
      cairo_stroke (cr);
   }

   /* labels */
   if (letters) {
      cairo_select_font_face (cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
                              CAIRO_FONT_WEIGHT_BOLD);
      cairo_set_font_size (cr, 22);
      cairo_set_source_rgb (cr, 0x33 / 255.0, 0x33 / 255.0, 0x33 / 255.0);
      for (i = 0; i < 3; i++) {
         const gchar *letter;
         cairo_text_extents_t ext;

         switch (compose->widget_type[i]) {
         case GIMV_COM_DIR_VIEW:   letter = "D"; break;
         case GIMV_COM_THUMB_VIEW: letter = "T"; break;
         case GIMV_COM_IMAGE_VIEW: letter = "P"; break;
         default:                  letter = NULL; break;
         }
         if (!letter) continue;
         cairo_text_extents (cr, letter, &ext);
         cairo_move_to (cr,
                        cell[i].x + (cell[i].w - ext.width) / 2 - ext.x_bearing,
                        cell[i].y + (cell[i].h - ext.height) / 2 - ext.y_bearing);
         cairo_show_text (cr, letter);
      }
   }

   cairo_destroy (cr);

   png = g_byte_array_new ();
   cairo_surface_write_to_png_stream (surface, layout_icon_write, png);
   cairo_surface_destroy (surface);

   bytes = g_byte_array_free_to_bytes (png);
   icon = g_bytes_icon_new (bytes);
   g_bytes_unref (bytes);

   return icon;
}


static void
layout_menu_set_icons (GimvThumbWin *tw)
{
   GimvThumbwinComposeType compose;
   gint i;

   for (i = 0; i < 6; i++) {
      GIcon *icon;

      if (!tw->menuitem.layout[i]) continue;
      gimv_thumb_win_get_layout (&compose, i < 5 ? i : -1);
      icon = layout_icon_new (&compose, TRUE);
      gimv_menu_item_set_icon (tw->menuitem.layout[i], icon);
      g_object_unref (icon);
   }
}


/*
 *  GTK4: menu items can't contain arbitrary widgets any more (GMenuModel
 *  based menus); the compositions are shown as icons (gimv_menu_item_set_icon ()).
 */
static GtkWidget *
create_wincomp_sub_menu (GimvThumbWin *tw)
{
   GtkWidget *menu;
   GimvMenuItem *item;
   gchar buf[128];
   gint i;

   menu = gimv_menu_new (GTK_WIDGET (tw));

   for (i = 0; i < 6; i++) {
      g_snprintf (buf, 128, _("Composition %d"), i);
      item = gimv_menu_append_item (menu, buf,
                                    (GimvMenuActivateFunc) cb_win_composition_menu,
                                    tw);
      if (item) {
         GimvThumbwinComposeType compose = {
            win_comp[i][0], win_comp[i][1], win_comp[i][2],
            { GIMV_COM_UNKNOWN, GIMV_COM_UNKNOWN, GIMV_COM_UNKNOWN }
         };
         GIcon *icon = layout_icon_new (&compose, FALSE);

         g_object_set_data (G_OBJECT (item), "num", GINT_TO_POINTER (i));
         gimv_menu_item_set_icon (item, icon);
         g_object_unref (icon);
      }
   }

   return menu;
}


static void
cb_file_submenu_show (GtkWidget *widget, GimvThumbWin *tw)
{
   GtkWidget *ifactory;
   GimvMenuItem *menuitem;

   g_return_if_fail (tw);

   if (tw->pagenum < 1) {
      ifactory = (tw->menubar);
      menuitem = gimv_menu_get_item (ifactory, "/File/Close Tab");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }
}


static void
cb_file_submenu_hide (GtkWidget *widget, GimvThumbWin *tw)
{
   GtkWidget *ifactory;
   GimvMenuItem *menuitem;

   g_return_if_fail (tw);

   /* GTK4: keep the items disabled by gimv_thumb_win_set_sensitive () */
   if (tw->priv && !tw->priv->file_menu_sensitive) return;

   ifactory = (tw->menubar);
   menuitem = gimv_menu_get_item (ifactory, "/File/Close Tab");
   gimv_menu_item_set_sensitive (menuitem, TRUE);
}


static void
cb_edit_submenu_show (GtkWidget *widget, GimvThumbWin *tw)
{
   GimvThumbView *tv;
   GList *list = NULL;
   gint len;

   g_return_if_fail (tw);
   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (!tv || tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      if (!tv) {
         gimv_menu_item_set_sensitive (tw->menuitem.select,   FALSE);
         gimv_menu_item_set_sensitive (tw->menuitem.unselect, FALSE);
         gimv_menu_item_set_sensitive (tw->menuitem.refresh,  FALSE);
         gimv_menu_item_set_sensitive (tw->menuitem.reload,   FALSE);
         gimv_menu_item_set_sensitive (tw->menuitem.recreate, FALSE);
      }
      gimv_menu_item_set_sensitive (tw->menuitem.rename,   FALSE);
      gimv_menu_item_set_sensitive (tw->menuitem.copy,     FALSE);
      gimv_menu_item_set_sensitive (tw->menuitem.move,     FALSE);
      gimv_menu_item_set_sensitive (tw->menuitem.link,     FALSE);
      gimv_menu_item_set_sensitive (tw->menuitem.delete,   FALSE);
   }

   if (!tv) return;

   list = gimv_thumb_view_get_selection_list (tv);

   if (list) {
      len = g_list_length (list);
      if (len > 1) {
         gimv_menu_item_set_sensitive (tw->menuitem.rename,   FALSE);
      }
      if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR) {
         const gchar *dirname = gimv_thumb_view_get_path (tv);
         if (!iswritable (dirname)) {
            gimv_menu_item_set_sensitive (tw->menuitem.rename,   FALSE);
            gimv_menu_item_set_sensitive (tw->menuitem.move,     FALSE);
            gimv_menu_item_set_sensitive (tw->menuitem.delete,   FALSE);
         } else if (tv->mode == GIMV_THUMB_VIEW_MODE_COLLECTION) {
            /* FIXME */
         }
      }
   } else {
      gimv_menu_item_set_sensitive (tw->menuitem.rename,   FALSE);
      gimv_menu_item_set_sensitive (tw->menuitem.copy,     FALSE);
      gimv_menu_item_set_sensitive (tw->menuitem.move,     FALSE);
      gimv_menu_item_set_sensitive (tw->menuitem.link,     FALSE);
      gimv_menu_item_set_sensitive (tw->menuitem.delete,   FALSE);
   }

   if (list)
      g_list_free (list);
}


static void
cb_edit_submenu_hide (GtkWidget *widget, GimvThumbWin *tw)
{
   g_return_if_fail (tw);

   /* GTK4: keep the items disabled by gimv_thumb_win_set_sensitive () */
   if (tw->priv && !tw->priv->edit_menu_sensitive) return;

   gimv_menu_item_set_sensitive (tw->menuitem.select,   TRUE);
   gimv_menu_item_set_sensitive (tw->menuitem.unselect, TRUE);
   gimv_menu_item_set_sensitive (tw->menuitem.refresh,  TRUE);
   gimv_menu_item_set_sensitive (tw->menuitem.reload,   TRUE);
   gimv_menu_item_set_sensitive (tw->menuitem.recreate, TRUE);
   gimv_menu_item_set_sensitive (tw->menuitem.rename,   TRUE);
   gimv_menu_item_set_sensitive (tw->menuitem.copy,     TRUE);
   gimv_menu_item_set_sensitive (tw->menuitem.move,     TRUE);
   gimv_menu_item_set_sensitive (tw->menuitem.link,     TRUE);
   gimv_menu_item_set_sensitive (tw->menuitem.delete,   TRUE);
}


static void
cb_tool_submenu_show (GtkWidget *widget, GimvThumbWin *tw)
{
   GimvThumbView *tv;
   GtkWidget *ifactory;
   GimvMenuItem /* *menuitem1, */ *menuitem2;

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (!tv) {
      /* gimv_menu_item_set_sensitive (tw->menuitem.find_sim, FALSE); */
   }

   ifactory = (tw->menubar);
   /* menuitem1 = gimv_menu_get_item (ifactory, "/Tool/Clear cache for this tab"); */
   menuitem2 = gimv_menu_get_item (ifactory, "/Tools/Clear All Caches");

   if (gimv_thumb_cache_write_disabled ()
       || !gimv_thumb_cache_can_clear (NULL, conf.cache_write_type))
       gimv_menu_item_set_sensitive (menuitem2, FALSE);

   /*
   if (tw->pagenum < 1 || !tv) {
      gimv_menu_item_set_sensitive (menuitem1, FALSE);
   } else {
      const gchar *path = thumbview_get_path (tv);

      if (path && *path && !thumbsupport_can_clear_cache (path, conf.cache_write_type))
          gimv_menu_item_set_sensitive (menuitem1, FALSE);
   }
   */
}


static void
cb_tool_submenu_hide (GtkWidget *widget, GimvThumbWin *tw)
{
   GtkWidget *ifactory;
   GimvMenuItem *menuitem;

   g_return_if_fail (tw);

   /* gimv_menu_item_set_sensitive (tw->menuitem.find_sim, TRUE); */

   ifactory = (tw->menubar);
   /*
   menuitem = gimv_menu_get_item (ifactory, "/Edit/Clear cache for this tab");
   gimv_menu_item_set_sensitive (menuitem,     TRUE);
   */
   menuitem = gimv_menu_get_item (ifactory, "/Tools/Clear All Caches");
   gimv_menu_item_set_sensitive (menuitem, TRUE);
}


static void
cb_view_submenu_show (GtkWidget *widget, GimvThumbWin *tw)
{
   GimvThumbView *tv;
   /*
     GtkWidget *ifactory;
     GimvMenuItem *menuitem;
   */

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);

   /*
     if (!tv || tv->mode == THUMB_VIEW_MODE_ARCHIVE) {
     ifactory = (tw->view_menu);
     menuitem = gimv_menu_get_item (ifactory, "/Slideshow");
     gimv_menu_item_set_sensitive (menuitem, FALSE);
     }
   */
}


static void
cb_view_submenu_hide (GtkWidget *widget, GimvThumbWin *tw)
{
   /*
     GtkWidget *ifactory;
     GimvMenuItem *menuitem;

     ifactory = (tw->view_menu);
     menuitem = gimv_menu_get_item (ifactory, "/Slideshow");
     gimv_menu_item_set_sensitive (menuitem, TRUE);
   */
}


static void
cb_tab_submenu_show (GtkWidget *widget, GimvThumbWin *tw)
{
   GtkWidget *ifactory;
   GimvMenuItem *menuitem;

   g_return_if_fail (tw);

   ifactory = (tw->menubar);

   if (tw->pagenum < 1 || !gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE)) {
      menuitem = gimv_menu_get_item (ifactory, "/Tab/Detach Tab");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }

   if (tw->pagenum < 2) {
      menuitem = gimv_menu_get_item (ifactory, "/Tab/First Page");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
      menuitem = gimv_menu_get_item (ifactory, "/Tab/Last Page");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
      menuitem = gimv_menu_get_item (ifactory, "/Tab/Next Page");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
      menuitem = gimv_menu_get_item (ifactory, "/Tab/Previous Page");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
      menuitem = gimv_menu_get_item (ifactory, "/Tab/Move Tab Forward");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
      menuitem = gimv_menu_get_item (ifactory, "/Tab/Move Tab Backward");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }
}


static void
cb_tab_submenu_hide (GtkWidget *widget, GimvThumbWin *tw)
{
   GtkWidget *ifactory;
   GimvMenuItem *menuitem;

   g_return_if_fail (tw);

   ifactory = (tw->menubar);

   menuitem = gimv_menu_get_item (ifactory, "/Tab/First Page");
   gimv_menu_item_set_sensitive (menuitem, TRUE);
   menuitem = gimv_menu_get_item (ifactory, "/Tab/Last Page");
   gimv_menu_item_set_sensitive (menuitem, TRUE);
   menuitem = gimv_menu_get_item (ifactory, "/Tab/Next Page");
   gimv_menu_item_set_sensitive (menuitem, TRUE);
   menuitem = gimv_menu_get_item (ifactory, "/Tab/Previous Page");
   gimv_menu_item_set_sensitive (menuitem, TRUE);
   menuitem = gimv_menu_get_item (ifactory, "/Tab/Move Tab Forward");
   gimv_menu_item_set_sensitive (menuitem, TRUE);
   menuitem = gimv_menu_get_item (ifactory, "/Tab/Move Tab Backward");
   gimv_menu_item_set_sensitive (menuitem, TRUE);
   menuitem = gimv_menu_get_item (ifactory, "/Tab/Detach Tab");
   gimv_menu_item_set_sensitive (menuitem, TRUE);
}


/*
 *  GTK4: GtkMenu "show"/"hide" signals of the menu bar's sub menus are
 *  emulated by connecting to the GtkPopoverMenus which GtkPopoverMenuBar
 *  creates for its items (one item per top level branch, in this order).
 */
static const struct {
   const gchar *path;
   GCallback    show;
   GCallback    hide;
} menubar_submenu_hooks[] = {
   {"/File",   G_CALLBACK (cb_file_submenu_show), G_CALLBACK (cb_file_submenu_hide)},
   {"/Edit",   G_CALLBACK (cb_edit_submenu_show), G_CALLBACK (cb_edit_submenu_hide)},
   {"/View",   G_CALLBACK (cb_view_submenu_show), G_CALLBACK (cb_view_submenu_hide)},
   {"/Tab",    G_CALLBACK (cb_tab_submenu_show),  G_CALLBACK (cb_tab_submenu_hide)},
   {"/Action", NULL,                              NULL},
   {"/Tools",   G_CALLBACK (cb_tool_submenu_show), G_CALLBACK (cb_tool_submenu_hide)},
   {"/Help",   NULL,                              NULL},
};


static gboolean
idle_hook_menubar_popovers (gpointer data)
{
   GimvThumbWin *tw = data;

   if (tw->priv)
      tw->priv->hook_menubar_id = 0;
   hook_menubar_popovers (tw);

   return FALSE;
}


static void
cb_menubar_model_changed (GMenuModel *model,
                          gint position, gint removed, gint added,
                          GimvThumbWin *tw)
{
   /* GtkPopoverMenuBar recreates its items, hook the new popovers later */
   if (tw->priv && !tw->priv->hook_menubar_id)
      tw->priv->hook_menubar_id = g_idle_add (idle_hook_menubar_popovers, tw);
}


static void
hook_menubar_popovers (GimvThumbWin *tw)
{
   GtkWidget *item, *child;
   guint i;

   g_return_if_fail (GIMV_IS_THUMB_WIN (tw));
   if (!tw->menubar || !GTK_IS_POPOVER_MENU_BAR (tw->menubar)) return;

   if (!g_object_get_data (G_OBJECT (tw->menubar), "gimv-thumbwin-model-hooked")) {
      GMenuModel *model;

      model = gtk_popover_menu_bar_get_menu_model (GTK_POPOVER_MENU_BAR (tw->menubar));
      if (model)
         g_signal_connect_object (model, "items-changed",
                                  G_CALLBACK (cb_menubar_model_changed), tw,
                                  G_CONNECT_AFTER);
      g_object_set_data (G_OBJECT (tw->menubar), "gimv-thumbwin-model-hooked",
                         GINT_TO_POINTER (1));
   }

   for (item = gtk_widget_get_first_child (tw->menubar), i = 0;
        item && i < G_N_ELEMENTS (menubar_submenu_hooks);
        item = gtk_widget_get_next_sibling (item), i++)
   {
      for (child = gtk_widget_get_first_child (item);
           child;
           child = gtk_widget_get_next_sibling (child))
      {
         if (!GTK_IS_POPOVER (child)) continue;
         if (g_object_get_data (G_OBJECT (child), "gimv-thumbwin-hooked")) continue;
         g_object_set_data (G_OBJECT (child), "gimv-thumbwin-hooked",
                            GINT_TO_POINTER (1));

         if (menubar_submenu_hooks[i].show)
            g_signal_connect (child, "show",
                              menubar_submenu_hooks[i].show, tw);
         if (menubar_submenu_hooks[i].hide)
            g_signal_connect (child, "hide",
                              menubar_submenu_hooks[i].hide, tw);
      }
   }
}


/*
 *  GTK4: replacement of adding/removing the window's accel groups.
 *  Keyboard shortcuts of the menus (and of the display mode menu) live in
 *  shortcut controllers of the window, they are switched off instead.
 */
static void
update_shortcut_state (GimvThumbWin *tw)
{
   GtkEventController *controller;
   gboolean removed;

   g_return_if_fail (GIMV_IS_THUMB_WIN (tw));
   if (!tw->priv) return;

   removed = tw->priv->key_accel_removed;

   controller = g_object_get_data (G_OBJECT (tw), "gimv-menu-shortcuts");
   if (controller)
      gtk_event_controller_set_propagation_phase (
         controller,
         (!removed && tw->priv->menubar_sensitive)
         ? GTK_PHASE_BUBBLE : GTK_PHASE_NONE);

   controller = g_object_get_data (G_OBJECT (tw), "gimv-shortcut-controller");
   if (controller)
      gtk_event_controller_set_propagation_phase (
         controller, !removed ? GTK_PHASE_BUBBLE : GTK_PHASE_NONE);
}


/* set sensitivity of all items of a menu (and optionally only below "prefix") */
static void
menu_entries_set_sensitive (GtkWidget *menu, GimvMenuEntry *entries,
                            const gchar *prefix, gboolean sensitive)
{
   gint i;

   if (!menu) return;

   for (i = 0; entries[i].path; i++) {
      GimvMenuItem *item;
      const gchar *type = entries[i].item_type;

      if (prefix && !g_str_has_prefix (entries[i].path, prefix)) continue;
      if (type && (!strcmp (type, "<Branch>") || !strcmp (type, "<LastBranch>")
                   || !strcmp (type, "<Separator>") || !strcmp (type, "<Tearoff>")))
      {
         continue;
      }

      item = gimv_menu_get_item (menu, entries[i].path);
      if (item)
         gimv_menu_item_set_sensitive (item, sensitive);
   }
}


static void
menu_items_set_sensitive (GtkWidget *menu, gboolean sensitive)
{
   GList *list, *node;

   if (!menu) return;

   list = gimv_menu_get_items (menu);
   for (node = list; node; node = g_list_next (node))
      gimv_menu_item_set_sensitive (node->data, sensitive);
   g_list_free (list);
}


/******************************************************************************
 *
 *   Set as Wallpaper
 *
 *   conf.wallpaper_menu: "label,command;..."  (see WALLPAPER_MENU_DEFAULT)
 *   %s -> image file, %u -> file:// URI.  A command without them is an old
 *   style launcher (a settings program) and is just started.
 *
 ******************************************************************************/
typedef struct WallpaperJob_Tag
{
   GimvThumbWin *tw;
   gchar        *label;
   gchar        *command;
} WallpaperJob;


static void
wallpaper_message (GimvThumbWin *tw, const gchar *message)
{
   gtkutil_message_dialog (_("Set as Wallpaper"), message,
                           tw ? GTK_WINDOW (tw) : NULL);
}


/* the image to use: the (first) selected thumbnail, else the preview */
static GimvImageInfo *
wallpaper_get_image_info (GimvThumbWin *tw)
{
   GimvThumbView *tv;
   GimvImageInfo *info = NULL;
   GList *list;

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (tv) {
      list = gimv_thumb_view_get_selection_list (tv);
      if (list && list->data)
         info = GIMV_THUMB (list->data)->info;
      g_list_free (list);
   }

   if (!info && tw->iv && tw->show_preview)
      info = tw->iv->info;

   return info;
}


static gboolean
wallpaper_can_use_directly (const gchar *path)
{
   const gchar *type = gimv_image_detect_type_by_ext (path);

   return type && (!g_ascii_strcasecmp (type, "image/jpeg")
                   || !g_ascii_strcasecmp (type, "image/png"));
}


/*
 *  Returns a file the desktop can show: JPEG and PNG files are used as they
 *  are; other formats (MAG, PI, ... read by gimv plugins) and files in
 *  archives are converted to ~/.gimv/wallpaper/<name>.png, which stays
 *  there while it is the wallpaper (the previous one is removed).
 */
static gchar *
wallpaper_prepare_file (GimvThumbWin *tw, GimvImageInfo *info)
{
   GimvImageLoader *loader;
   GimvImage *image;
   GdkPixbuf *pixbuf;
   GError *error = NULL;
   gchar *dir, *base, *dot, *dest, *msg;
   const gchar *path, *name;
   GDir *gdir;
   gboolean in_archive, ok;

   in_archive = gimv_image_info_is_in_archive (info);
   path = gimv_image_info_get_path (info);

   if (!in_archive && path && g_path_is_absolute (path)
       && wallpaper_can_use_directly (path))
   {
      return g_strdup (path);
   }

   if (in_archive && !gimv_image_info_extract_archive (info)) {
      wallpaper_message (tw, _("Cannot extract the image from the archive."));
      return NULL;
   }

   loader = gimv_image_loader_new_with_image_info (info);
   if (!loader) return NULL;
   gimv_image_loader_set_as_animation (loader, FALSE);
   gimv_image_loader_load (loader);
   image = gimv_image_loader_get_image (loader);
   if (image) gimv_image_ref (image);
   gimv_image_loader_unref (loader);

   if (!image || !gimv_image_get_pixels (image)) {
      if (image) gimv_image_unref (image);
      wallpaper_message (tw, _("Cannot load the image."));
      return NULL;
   }

   pixbuf = gdk_pixbuf_new_from_data (gimv_image_get_pixels (image),
                                      GDK_COLORSPACE_RGB,
                                      gimv_image_has_alpha (image), 8,
                                      gimv_image_width (image),
                                      gimv_image_height (image),
                                      gimv_image_rowstride (image),
                                      NULL, NULL);

   dir = g_build_filename (g_get_home_dir (), GIMV_RC_DIR, "wallpaper", NULL);
   g_mkdir_with_parents (dir, 0700);

   /* keep only the current wallpaper there */
   gdir = g_dir_open (dir, 0, NULL);
   while (gdir && (name = g_dir_read_name (gdir))) {
      gchar *old = g_build_filename (dir, name, NULL);
      g_unlink (old);
      g_free (old);
   }
   if (gdir) g_dir_close (gdir);

   base = g_path_get_basename (path);
   dot = strrchr (base, '.');
   if (dot && dot != base) *dot = '\0';
   dest = g_strdup_printf ("%s/%s.png", dir, base);

   ok = gdk_pixbuf_save (pixbuf, dest, "png", &error, NULL);
   if (!ok) {
      msg = g_strdup_printf (_("Cannot write %s:\n%s"), dest,
                             error ? error->message : "");
      wallpaper_message (tw, msg);
      g_free (msg);
      g_clear_error (&error);
      g_free (dest);
      dest = NULL;
   }

   g_object_unref (pixbuf);
   gimv_image_unref (image);
   g_free (base);
   g_free (dir);

   return dest;
}


/* replace %s (file) and %u (URI), shell quoted */
static gchar *
wallpaper_expand_command (const gchar *command, const gchar *file)
{
   GString *str = g_string_new (NULL);
   gchar *qfile, *uri, *quri;
   const gchar *p;

   qfile = g_shell_quote (file);
   uri   = g_filename_to_uri (file, NULL, NULL);
   quri  = g_shell_quote (uri ? uri : file);

   for (p = command; *p; p++) {
      if (p[0] == '%' && p[1] == 's') {
         g_string_append (str, qfile);
         p++;
      } else if (p[0] == '%' && p[1] == 'u') {
         g_string_append (str, quri);
         p++;
      } else if (p[0] == '%' && p[1] == '%') {
         g_string_append_c (str, '%');
         p++;
      } else {
         g_string_append_c (str, *p);
      }
   }

   g_free (qfile);
   g_free (uri);
   g_free (quri);

   return g_string_free (str, FALSE);
}


static void
wallpaper_job_free (WallpaperJob *job)
{
   if (job->tw)
      g_object_remove_weak_pointer (G_OBJECT (job->tw), (gpointer *) &job->tw);
   g_free (job->label);
   g_free (job->command);
   g_free (job);
}


static void
cb_wallpaper_child_exit (GPid pid, gint status, gpointer data)
{
   WallpaperJob *job = data;
   GError *error = NULL;

   g_spawn_close_pid (pid);

   if (!g_spawn_check_wait_status (status, &error)) {
      gchar *msg;

      if (g_error_matches (error, G_SPAWN_EXIT_ERROR, 127))
         msg = g_strdup_printf (_("Failed to set the wallpaper (%s):\n"
                                  "the command was not found (not installed?).\n\n%s"),
                                job->label, job->command);
      else
         msg = g_strdup_printf (_("Failed to set the wallpaper (%s):\n%s\n\n%s"),
                                job->label, error->message, job->command);
      wallpaper_message (job->tw, msg);
      g_free (msg);
      g_error_free (error);
   }

   wallpaper_job_free (job);
}


static void
wallpaper_run (GimvThumbWin *tw, const gchar *label, const gchar *command)
{
   gchar *cmd = NULL, *file = NULL;
   gchar *argv[4];
   GError *error = NULL;
   GPid pid;
   WallpaperJob *job;

   if (strstr (command, "%s") || strstr (command, "%u")) {
      GimvImageInfo *info = wallpaper_get_image_info (tw);

      if (!info || gimv_image_info_is_dir (info)
          || gimv_image_info_is_archive (info)
          || gimv_image_info_is_movie (info)
          || gimv_image_info_is_audio (info))
      {
         wallpaper_message (tw, _("Select an image first."));
         return;
      }

      file = wallpaper_prepare_file (tw, info);
      if (!file) return;
      cmd = wallpaper_expand_command (command, file);
   } else {
      cmd = g_strdup (command);   /* old style: start a settings program */
   }

   argv[0] = "/bin/sh";
   argv[1] = "-c";
   argv[2] = cmd;
   argv[3] = NULL;

   if (!g_spawn_async (NULL, argv, NULL,
                       G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL,
                       NULL, NULL, &pid, &error))
   {
      wallpaper_message (tw, error->message);
      g_error_free (error);
   } else {
      job = g_new0 (WallpaperJob, 1);
      job->tw      = tw;
      job->label   = g_strdup (label);
      job->command = g_strdup (cmd);
      g_object_add_weak_pointer (G_OBJECT (tw), (gpointer *) &job->tw);
      g_child_watch_add (pid, cb_wallpaper_child_exit, job);
   }

   g_free (cmd);
   g_free (file);
}


static void
cb_wallpaper_setting (GimvMenuItem *menuitem, GimvThumbWin *tw)
{
   const gchar *label, *command;

   command = g_object_get_data (G_OBJECT (menuitem), "command");
   label   = g_object_get_data (G_OBJECT (menuitem), "label");
   if (!command || !*command) return;

   wallpaper_run (tw, label ? label : "", command);
}


/* does the menu label name the running desktop ($XDG_CURRENT_DESKTOP)? */
static gboolean
wallpaper_label_matches_desktop (const gchar *label, const gchar *desktops)
{
   gchar **words, **names;
   gboolean match = FALSE;
   gint i, j;

   words = g_regex_split_simple ("[^A-Za-z0-9]+", label, 0, 0);
   names = g_strsplit (desktops, ":", -1);

   for (i = 0; names[i] && !match; i++) {
      gchar *name = g_ascii_strdown (names[i], -1);
      for (j = 0; words[j] && !match; j++) {
         gchar *word;
         if (strlen (words[j]) < 3) continue;
         word = g_ascii_strdown (words[j], -1);
         /* "X-Cinnamon" ~ "Cinnamon", "ubuntu:GNOME" ~ "GNOME" */
         match = !strcmp (name, word) || g_str_has_suffix (name, word);
         g_free (word);
      }
      g_free (name);
   }

   g_strfreev (words);
   g_strfreev (names);

   return match;
}


static void
cb_wallpaper_auto (GimvMenuItem *menuitem, GimvThumbWin *tw)
{
   const gchar *desktops = g_getenv ("XDG_CURRENT_DESKTOP");
   gchar **menus, **pair;
   gboolean done = FALSE;
   gint i;

   if (!desktops || !*desktops) desktops = g_getenv ("DESKTOP_SESSION");

   menus = g_strsplit (conf.wallpaper_menu ? conf.wallpaper_menu : "", ";", -1);
   for (i = 0; menus[i] && !done; i++) {
      pair = g_strsplit (menus[i], ",", 2);
      if (pair[0] && pair[1] && desktops
          && wallpaper_label_matches_desktop (pair[0], desktops))
      {
         wallpaper_run (tw, pair[0], pair[1]);
         done = TRUE;
      }
      g_strfreev (pair);
   }
   g_strfreev (menus);

   if (!done) {
      gchar *msg = g_strdup_printf (
         _("No wallpaper command for this desktop (%s).\n"
           "Choose one from the menu, or add one to \"wallpaper_menu\" "
           "in ~/.gimv/gimvrc."),
         desktops ? desktops : "?");
      wallpaper_message (tw, msg);
      g_free (msg);
   }
}


static GtkWidget *
create_wallpaper_submenu (GimvThumbWin *tw)
{
   GtkWidget *menu;
   GimvMenuItem *menu_item;
   gint i;
   gchar **menus, **pair;

   menus = g_strsplit (conf.wallpaper_menu ? conf.wallpaper_menu : "", ";", -1);
   if (!menus) return NULL;

   menu = gimv_menu_new (GTK_WIDGET (tw));

   gimv_menu_append_item (menu, _("This Desktop"),
                          (GimvMenuActivateFunc) cb_wallpaper_auto, tw);
   gimv_menu_append_separator (menu);

   for (i = 0; menus[i]; i++) {
      if (!*menus[i]) continue;

      pair = g_strsplit (menus[i], ",", 2);

      if (pair && pair[0] && pair[1]) {
         menu_item = gimv_menu_append_item (menu, pair[0],
                                            (GimvMenuActivateFunc) cb_wallpaper_setting,
                                            tw);
         if (menu_item) {
            g_object_set_data_full (G_OBJECT (menu_item), "command",
                                    g_strdup (pair[1]),
                                    (GDestroyNotify) g_free);
            g_object_set_data_full (G_OBJECT (menu_item), "label",
                                    g_strdup (pair[0]),
                                    (GDestroyNotify) g_free);
         }
      }

      g_strfreev (pair);
   }

   g_strfreev (menus);

   return menu;
}


#define SORT_SYNCING "gimv-sort-syncing"

/* the sort menu showing a sort (that of the tab shown), its items not
   acting meanwhile */
static void
sort_menu_show (GimvThumbWin *tw, GimvSortItem sortitem, GimvSortFlag sortflags)
{
   GimvMenuItem *item;

   g_object_set_data (G_OBJECT (tw), SORT_SYNCING, GINT_TO_POINTER (1));
   switch (sortitem) {
   case GIMV_SORT_NAME:
      item = tw->menuitem.sort_name;
      break;
   case GIMV_SORT_ATIME:
      item = tw->menuitem.sort_access;
      break;
   case GIMV_SORT_MTIME:
      item = tw->menuitem.sort_time;
      break;
   case GIMV_SORT_CTIME:
      item = tw->menuitem.sort_change;
      break;
   case GIMV_SORT_SIZE:
      item = tw->menuitem.sort_size;
      break;
   case GIMV_SORT_TYPE:
      item = tw->menuitem.sort_type;
      break;
   case GIMV_SORT_WIDTH:
      item = tw->menuitem.sort_width;
      break;
   case GIMV_SORT_HEIGHT:
      item = tw->menuitem.sort_height;
      break;
   case GIMV_SORT_AREA:
      item = tw->menuitem.sort_area;
      break;
   case GIMV_SORT_DATE:
      item = tw->menuitem.sort_date;
      break;
   case GIMV_SORT_BOOKMARK:
      item = tw->menuitem.sort_bookmark;
      break;
   default:
      item = tw->menuitem.sort_name;
      break;
   }
   gimv_menu_item_set_active (item, TRUE);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.sort_rev), sortflags & GIMV_SORT_REVERSE);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.sort_case), sortflags & GIMV_SORT_CASE_INSENSITIVE);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.sort_dir), sortflags & GIMV_SORT_DIR_INSENSITIVE);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.sort_num), sortflags & GIMV_SORT_NUMERIC);
   g_object_set_data (G_OBJECT (tw), SORT_SYNCING, NULL);
}


static void
sort_menu_show_tab (GimvThumbWin *tw, GimvThumbView *tv)
{
   gint flags = 0, item;

   if (!tw->menuitem.sort_name) return;
   if (tv) {
      item = gimv_thumb_view_peek_sort (tv, &flags);
   } else {
      item = tw->sortitem;
      flags = tw->sortflags;
   }
   sort_menu_show (tw, item, flags);
}


static void
create_gimv_thumb_win_menus (GimvThumbWin *tw)
{
   GtkWidget *ifactory;
   guint n_menu_items, layout;
   GtkWidget *submenu, *help;

   /* main menu */
   n_menu_items = sizeof (gimv_thumb_win_menu_items)
      / sizeof (gimv_thumb_win_menu_items[0]) - 1;
   tw->menubar = menubar_create (GTK_WIDGET (tw), gimv_thumb_win_menu_items,
                                 n_menu_items, "<ThumbWinMainMenu>", tw);

   gimv_box_pack_start (GTK_BOX (tw->menubar_handle), tw->menubar, TRUE, TRUE, 0);
   gtk_widget_set_visible (tw->menubar, TRUE);

   /* sub menu */
   n_menu_items = sizeof(gimv_thumb_win_view_items)
      / sizeof(gimv_thumb_win_view_items[0]) - 1;
   tw->view_menu = menu_create_items(GTK_WIDGET (tw), gimv_thumb_win_view_items,
                                     n_menu_items, "<ThumbWinViewSubMenu>", tw);
   n_menu_items = sizeof(gimv_thumb_win_sort_items)
      / sizeof(gimv_thumb_win_sort_items[0]) - 1;
   tw->sort_menu = menu_create_items(GTK_WIDGET (tw), gimv_thumb_win_sort_items,
                                     n_menu_items, "<ThumbWinSortSubMenu>", tw);
   tw->comp_menu = create_wincomp_sub_menu (tw);
   help = gimvhelp_create_menu (GTK_WIDGET (tw));

   /* attach sub menus to parent menu */
   menu_set_submenu (tw->menubar,   "/View", tw->view_menu);
   menu_set_submenu (tw->menubar,   "/Help", help);
   menu_set_submenu (tw->view_menu, "/Sort File List", tw->sort_menu);
   menu_set_submenu (tw->view_menu, "/Layout/Window Composition", tw->comp_menu);
   submenu = create_wallpaper_submenu (tw);
   if (submenu)
      menu_set_submenu (tw->menubar, "/Tools/Set as Wallpaper", submenu);

   ifactory = (tw->menubar);
   tw->menuitem.file = gimv_menu_get_item (ifactory, "/File");
   tw->menuitem.edit = gimv_menu_get_item (ifactory, "/Edit");
   tw->menuitem.view = gimv_menu_get_item (ifactory, "/View");
   tw->menuitem.tool = gimv_menu_get_item (ifactory, "/Tools");

   tw->menuitem.select     = gimv_menu_get_item (ifactory, "/Edit/Select All");
   tw->menuitem.unselect   = gimv_menu_get_item (ifactory, "/Edit/Unselect All");
   tw->menuitem.refresh    = gimv_menu_get_item (ifactory, "/Edit/Refresh List");
   tw->menuitem.reload     = gimv_menu_get_item (ifactory, "/Edit/Reload Cache");
   tw->menuitem.recreate   = gimv_menu_get_item (ifactory, "/Edit/Update All Thumbnails");

   tw->menuitem.rename     = gimv_menu_get_item (ifactory, "/Edit/Rename...");
   tw->menuitem.copy       = gimv_menu_get_item (ifactory, "/Edit/Copy Files To...");
   tw->menuitem.move       = gimv_menu_get_item (ifactory, "/Edit/Move Files To...");
   tw->menuitem.link       = gimv_menu_get_item (ifactory, "/Edit/Link Files To...");
   tw->menuitem.delete     = gimv_menu_get_item (ifactory, "/Edit/Remove Files...");

   tw->menuitem.find_sim   = gimv_menu_get_item (ifactory, "/Tools/Find Duplicates...");

   ifactory = (tw->view_menu);
   tw->menuitem.layout[0]   = gimv_menu_get_item (ifactory, "/Layout/Layout0");
   tw->menuitem.layout[1]   = gimv_menu_get_item (ifactory, "/Layout/Layout1");
   tw->menuitem.layout[2]   = gimv_menu_get_item (ifactory, "/Layout/Layout2");
   tw->menuitem.layout[3]   = gimv_menu_get_item (ifactory, "/Layout/Layout3");
   tw->menuitem.layout[4]   = gimv_menu_get_item (ifactory, "/Layout/Layout4");
   tw->menuitem.layout[5]   = gimv_menu_get_item (ifactory, "/Layout/Custom");
   layout_menu_set_icons (tw);
   tw->menuitem.dirview     = gimv_menu_get_item (ifactory, "/Directory View");
   tw->menuitem.preview     = gimv_menu_get_item (ifactory, "/Preview");
   tw->menuitem.menubar     = gimv_menu_get_item (ifactory, "/Menubar");
   tw->menuitem.toolbar     = gimv_menu_get_item (ifactory, "/Toolbar");
   tw->menuitem.dir_toolbar = gimv_menu_get_item (ifactory, "/DirView Toolbar");
   tw->menuitem.statusbar   = gimv_menu_get_item (ifactory, "/Statusbar");
   tw->menuitem.tab         = gimv_menu_get_item (ifactory, "/Tab");
   tw->menuitem.preview_tab = gimv_menu_get_item (ifactory, "/Tab (Preview)");
   tw->menuitem.preview_info = gimv_menu_get_item (ifactory, "/Information (Preview)");
#ifdef ENABLE_INDEX
#endif
   tw->menuitem.fullscr     = NULL;   /* "/Fullscreen" is disabled */

   ifactory = (tw->sort_menu);
   tw->menuitem.sort_name   = gimv_menu_get_item (ifactory, "/by Name");
   tw->menuitem.sort_access = gimv_menu_get_item (ifactory, "/by Access Time");
   tw->menuitem.sort_time   = gimv_menu_get_item (ifactory, "/by Modification Time");
   tw->menuitem.sort_change = gimv_menu_get_item (ifactory, "/by Change Time");
   tw->menuitem.sort_size   = gimv_menu_get_item (ifactory, "/by Size");
   tw->menuitem.sort_type   = gimv_menu_get_item (ifactory, "/by Type");
   tw->menuitem.sort_width  = gimv_menu_get_item (ifactory, "/by Image Width");
   tw->menuitem.sort_height = gimv_menu_get_item (ifactory, "/by Image Height");
   tw->menuitem.sort_area   = gimv_menu_get_item (ifactory, "/by Image Area");
   tw->menuitem.sort_date   = gimv_menu_get_item (ifactory, "/by Date Taken");
   tw->menuitem.sort_bookmark = gimv_menu_get_item (ifactory, "/by Bookmark");
   tw->menuitem.sort_rev    = gimv_menu_get_item (ifactory, "/Reverse Order");
   tw->menuitem.sort_case   = gimv_menu_get_item (ifactory, "/Case Insensitive");
   tw->menuitem.sort_dir    = gimv_menu_get_item (ifactory, "/Mix Directories and Files");
   tw->menuitem.sort_num    = gimv_menu_get_item (ifactory, "/Numbers by Value");

   /* GTK4: submenus of the menu bar are GtkPopoverMenus created by
      GtkPopoverMenuBar, connect "show"/"hide" to them */
   hook_menubar_popovers (tw);

   /* initialize check menu items */
   if (tw->layout_type < 0)
      layout = compose_type_num;
   else if (tw->layout_type >compose_type_num)
      layout = 0;
   else
      layout = tw->layout_type;
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.layout[layout]), TRUE);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.dirview), conf.thumbwin_show_dir_view);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.preview), conf.thumbwin_show_preview);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.menubar), conf.thumbwin_show_menubar);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.toolbar), conf.thumbwin_show_toolbar);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.dir_toolbar), conf.dirview_show_toolbar);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.statusbar), conf.thumbwin_show_statusbar);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.tab), conf.thumbwin_show_tab);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.preview_tab), conf.thumbwin_show_preview_tab);
   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.preview_info), conf.thumbwin_show_preview_info);

   switch (tw->player_visible) {
   case GimvImageViewPlayerVisibleShow:
      menu_check_item_set_active (tw->view_menu, "/Player/Show", TRUE);
      break;
   case GimvImageViewPlayerVisibleHide:
      menu_check_item_set_active (tw->view_menu, "/Player/Hide", TRUE);
      break;
   case GimvImageViewPlayerVisibleAuto:
   default:
      menu_check_item_set_active (tw->view_menu, "/Player/Auto", TRUE);
      break;
   }

   switch (tw->tab_pos) {
   case GTK_POS_LEFT:
      menu_check_item_set_active (tw->menubar, "/Tab/Tab Position/Left", TRUE);
      break;
   case GTK_POS_RIGHT:
      menu_check_item_set_active (tw->menubar, "/Tab/Tab Position/Right", TRUE);
      break;
   case GTK_POS_BOTTOM:
      menu_check_item_set_active (tw->menubar, "/Tab/Tab Position/Bottom", TRUE);
      break;
   case GTK_POS_TOP:
   default:
      menu_check_item_set_active (tw->menubar, "/Tab/Tab Position/Top", TRUE);
      break;
   }

   sort_menu_show (tw, tw->sortitem, tw->sortflags);
}


static void
sync_widget_state_to_menu (GimvThumbWin *tw)
{
   gimv_thumb_win_pane_set_visible (tw, GIMV_COM_DIR_VIEW);
   gimv_thumb_win_pane_set_visible (tw, GIMV_COM_IMAGE_VIEW);

   if (!gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.menubar)))
      gtk_widget_set_visible (tw->menubar_handle, FALSE);
   if (!gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.toolbar)))
      gtk_widget_set_visible (tw->toolbar_handle, FALSE);
   if (!gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.statusbar)))
      gtk_widget_set_visible (tw->status_bar_container, FALSE);
   thumb_win_update_show_tabs (tw);
   if (tw->cv)
      gtk_notebook_set_show_tabs (GTK_NOTEBOOK (tw->cv->notebook),
                                  gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.preview_tab)));
}


/*
 *  GTK4: replacement of gtk_toolbar_append_item () for the box based
 *  toolbar of gtkutil_create_toolbar ().
 */
static GtkWidget *
toolbar_append_button (GtkWidget *toolbar,
                       const gchar *text, const gchar *tooltip,
                       GtkWidget *icon,
                       GCallback callback, gpointer data)
{
   GtkWidget *button, *vbox, *label;

   button = gtk_button_new ();
   gtk_button_set_has_frame (GTK_BUTTON (button), FALSE);
   gtk_widget_set_focusable (button, FALSE);
   gimv_widget_set_tooltip (button, tooltip);

   vbox = gimv_vbox_new (FALSE, 0);
   gtk_button_set_child (GTK_BUTTON (button), vbox);

   if (icon) {
      if (GTK_IS_IMAGE (icon)
          && gtk_image_get_storage_type (GTK_IMAGE (icon)) == GTK_IMAGE_PAINTABLE)
      {
         GdkPaintable *paintable = gtk_image_get_paintable (GTK_IMAGE (icon));
         gint size = MAX (gdk_paintable_get_intrinsic_width (paintable),
                          gdk_paintable_get_intrinsic_height (paintable));
         if (size > 0)
            gtk_image_set_pixel_size (GTK_IMAGE (icon), size);
      }
      gimv_box_pack_start (GTK_BOX (vbox), icon, TRUE, TRUE, 0);
   }
   label = gtk_label_new (text);
   gimv_box_pack_start (GTK_BOX (vbox), label, FALSE, FALSE, 0);

   if (callback)
      g_signal_connect (button, "clicked", callback, data);

   gimv_box_pack_start (GTK_BOX (toolbar), button, FALSE, FALSE, 0);

   return button;
}


/* GTK4: replacement of gtk_toolbar_append_space () */
static void
toolbar_append_space (GtkWidget *toolbar)
{
   GtkWidget *space = gimv_hbox_new (FALSE, 0);

   gimv_widget_set_size (space, 5, -1);
   gimv_box_pack_start (GTK_BOX (toolbar), space, FALSE, FALSE, 0);
}


static GtkWidget *
create_toolbar (GimvThumbWin *tw, GtkWidget *container)
{
   GtkWidget *toolbar;
   GtkWidget *button;
   GtkWidget *iconw;   
   GtkAdjustment *adj;
   GtkWidget *spinner;

   toolbar = gtkutil_create_toolbar ();

   /* file open button */
   iconw = gimv_icon_stock_get_widget ("nfolder");
   button = toolbar_append_button (toolbar,
                                   _("Open"),
                                   _("Open File"),
                                   iconw,
                                   G_CALLBACK (cb_open_button),
                                   tw);
   tw->button.fileopen = button;

   /* preference button */
   iconw = gimv_icon_stock_get_widget ("prefs");
   button = toolbar_append_button (toolbar,
                                   _("Prefs"),
                                   _("Preferences"),
                                   iconw,
                                   G_CALLBACK (cb_prefs_button),
                                   tw);
   tw->button.prefs = button;

   toolbar_append_space (toolbar);

   /* previous button */
   iconw = gimv_icon_stock_get_widget ("leftarrow");
   button = toolbar_append_button (toolbar,
                                   _("Prev"),
                                   _("Go to previous page"),
                                   iconw,
                                   G_CALLBACK (cb_previous_button),
                                   tw);
   tw->button.prev = button;

   /* next button */
   iconw = gimv_icon_stock_get_widget ("rightarrow");
   button = toolbar_append_button (toolbar,
                                   _("Next"),
                                   _("Go to next page"),
                                   iconw,
                                   G_CALLBACK (cb_next_button),
                                   tw);
   tw->button.next = button;

   toolbar_append_space (toolbar);

   /* refresh button */
   iconw = gimv_icon_stock_get_widget ("refresh");
   button = toolbar_append_button (toolbar,
                                   _("Reload"),
                                   _("Reload Cache"),
                                   iconw,
                                   G_CALLBACK (cb_refresh_button),
                                   tw);
   tw->button.refresh = button;

   /* skip button */
   iconw = gimv_icon_stock_get_widget ("skip");
   button = toolbar_append_button (toolbar,
                                   _("Skip"),
                                   _("Skip creating the current thumbnail table"),
                                   iconw,
                                   G_CALLBACK (cb_skip_button),
                                   tw);
   gtk_widget_set_sensitive (button, FALSE);
   tw->button.skip = button;

   /* stop button */
   iconw = gimv_icon_stock_get_widget ("stop");
   button = toolbar_append_button (toolbar,
                                   _("Stop"),
                                   _("Stop creating thumbnails"),
                                   iconw,
                                   G_CALLBACK (cb_stop_button),
                                   tw);
   gtk_widget_set_sensitive (button, FALSE);
   tw->button.stop = button;

   /* thumbnail size spinner */
   adj = gtk_adjustment_new (conf.thumbwin_thumb_size,
                             GIMV_THUMB_WIN_MIN_THUMB_SIZE,
                             GIMV_THUMB_WIN_MAX_THUMB_SIZE,
                             1.0, 4.0, 0.0);
   spinner = gtkutil_create_spin_button (adj);
   gtk_widget_set_name (spinner, "ThumbnailSizeSpinner");
   gtk_widget_set_valign (spinner, GTK_ALIGN_CENTER);
   tw->button.size_spin = spinner;
   gimv_widget_set_tooltip (spinner, _("Thumbnail Size"));
   gimv_box_pack_start (GTK_BOX (toolbar), spinner, FALSE, FALSE, 0);
   gimv_event_connect (GTK_WIDGET (spinner), GIMV_EVENT_KEY_PRESS, G_CALLBACK(cb_size_spinner_key_press), tw);
   gtk_widget_set_visible (spinner, TRUE);

   toolbar_append_space (toolbar);

   /* quit button */
   iconw = gimv_icon_stock_get_widget ("close");
   button = toolbar_append_button (toolbar,
                                   _("Quit"),
                                   _("Exit this program"),
                                   iconw,
                                   G_CALLBACK (cb_quit_button),
                                   NULL);
   tw->button.quit = button;
   gtk_widget_set_visible (tw->button.quit, FALSE);

   return toolbar;
}


static void
gimv_thumb_win_get_layout (GimvThumbwinComposeType *compose, gint layout)
{
   gint i;

   if (layout >= compose_type_num)
      layout = 0;

   if (layout > -1) {
      *compose = compose_type[layout];
   } else {
      compose->pane1_horizontal = conf.thumbwin_pane1_horizontal;
      compose->pane2_horizontal = conf.thumbwin_pane2_horizontal;
      compose->pane2_attach_to_child1 = conf.thumbwin_pane2_attach_1;
      for (i = 0; i < 3; i++)
         compose->widget_type[i] = conf.thumbwin_widget[i];
   }
}


static void
gimv_thumb_win_pane_set_visible (GimvThumbWin *tw,  GimvComponentType item)
{
   GimvThumbwinComposeType compose;
   GimvComponentType type;
   GtkWidget *gpane;
   gint i, val = -1, *size, pane, child;
   gboolean show, *current_state;

   g_return_if_fail (tw);

   if (tw->layout_type >= compose_type_num) return;
   gimv_thumb_win_get_layout (&compose, tw->layout_type);

   if (item == GIMV_COM_DIR_VIEW) {
      type = GIMV_COM_DIR_VIEW;
      current_state = &tw->show_dirview;
      show = gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.dirview));
   } else if (item == GIMV_COM_IMAGE_VIEW) {
      type = GIMV_COM_IMAGE_VIEW;
      current_state = &tw->show_preview;
      show = gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.preview));
   } else {
      return;
   }

   /* find attached pane and child */
   for (i = 0; i < 3; i++) {
      if (compose.widget_type[i] == type)
         val = i;
   }
   if (val < 0) return;

   if (val == 0) {
      pane = 1;
      if (compose.pane2_attach_to_child1)
         child = 2;
      else
         child = 1;
   } else if (val == 1) {
      pane = 2;
      child = 1;
   } else if (val == 2) {
      pane = 2;
      child = 2;
   } else {
      goto FUNC_END;
   }

   if (pane == 1) {
      gpane = tw->pane1;
      size = &tw->pane_size1;
   } else {
      gint pane1_hide_item = gimv_paned_which_hidden (GIMV_PANED(tw->pane1));
      gint pane2_hide_item = gimv_paned_which_hidden (GIMV_PANED(tw->pane2));

      /*
       *  directory view and preview are attach to same pane,
       *  and one of them is hidden.
       */
      if (compose.widget_type[0] == GIMV_COM_THUMB_VIEW
          && gimv_paned_which_hidden (GIMV_PANED(tw->pane2)) != 0
          && ((pane1_hide_item == 0 && !show) || (pane1_hide_item != 0 && show)))
         {
            gpane = tw->pane1;
            size = &tw->pane_size1;
            if (gimv_paned_get_child1 (tw->pane1) == tw->pane2) {
               child = 1;
            } else if (gimv_paned_get_child2 (tw->pane1) == tw->pane2) {
               child = 2;
            } else {
               goto FUNC_END;
            }

            if (show && (val == pane2_hide_item)) {
               gimv_paned_split (GIMV_PANED(tw->pane2));
               if (pane2_hide_item == 1)
                  gimv_paned_hide_child2 (GIMV_PANED (tw->pane2));
               else if (pane2_hide_item == 2)
                  gimv_paned_hide_child1 (GIMV_PANED (tw->pane2));
            }

         } else {
            gpane = tw->pane2;
            size = &tw->pane_size2;
         }
   }

   if (show) {
      gimv_paned_split (GIMV_PANED (gpane));
      gimv_paned_set_position (GIMV_PANED (gpane), *size);
   } else {
      *size = gimv_paned_get_position (GIMV_PANED (gpane));
      if (child == 1)
         gimv_paned_hide_child1 (GIMV_PANED (gpane));
      else
         gimv_paned_hide_child2 (GIMV_PANED (gpane));
   }

 FUNC_END:
   *current_state = show;
}


static GtkWidget *
thumbnail_window_contents_new (GimvThumbWin *tw)
{
   GtkWidget *widget[3], *thumbview;
   GimvThumbwinComposeType compose;
   gchar *dirname;
   gint i;

   if (tw->layout_type >= compose_type_num)
      tw->layout_type = 0;

   gimv_thumb_win_get_layout (&compose, tw->layout_type);

   /* create each widget */
   dirname = g_get_current_dir ();
   tw->dv = dirview_create (dirname, GTK_WIDGET (tw), tw);
   tw->dirview = side_notebook_new (tw);
   thumbview = thumbnail_view_new (tw);
   tw->preview = image_preview_new (tw);
   g_free (dirname);

   for (i = 0; i < 3; i++) {
      switch (compose.widget_type[i]) {
      case GIMV_COM_DIR_VIEW:
         widget[i] = tw->dirview;
         break;
      case GIMV_COM_THUMB_VIEW:
         widget[i] = thumbview;
         break;
      case GIMV_COM_IMAGE_VIEW:
         widget[i] = tw->preview;
         break;
      default:
         break;
      }
   }

   /* compose */
   if (compose.pane2_horizontal)
      tw->pane2 = gimv_hpaned_new ();
   else
      tw->pane2 = gimv_vpaned_new ();
   if (compose.pane1_horizontal)
      tw->pane1 = gimv_hpaned_new ();
   else
      tw->pane1 = gimv_vpaned_new ();

   if (compose.pane2_attach_to_child1) {
      gimv_paned_add1 (GIMV_PANED (tw->pane1), tw->pane2);
      gimv_paned_add2 (GIMV_PANED (tw->pane1), widget[0]);
   } else {
      gimv_paned_add1 (GIMV_PANED (tw->pane1), widget[0]);
      gimv_paned_add2 (GIMV_PANED (tw->pane1), tw->pane2);
   }
   gimv_paned_add1 (GIMV_PANED (tw->pane2), widget[1]);
   gimv_paned_add2 (GIMV_PANED (tw->pane2), widget[2]);

   gimv_paned_set_position (GIMV_PANED (tw->pane1),
                            tw->pane_size1);
   gimv_paned_set_position (GIMV_PANED (tw->pane2),
                            tw->pane_size2);

   /* show widget */
   gtk_widget_set_visible (widget[0], TRUE);
   gtk_widget_set_visible (widget[1], TRUE);
   gtk_widget_set_visible (widget[2], TRUE);
   gtk_widget_set_visible (tw->pane2, TRUE);

   return tw->pane1;
}


/* the tabs of the thumbnail notebook: as the menu says, but not with no
 * page (the empty tab area of the theme asks a negative height: a
 * Gtk-WARNING "GtkGizmo (tabs) reported min height -3") */
static void
thumb_win_update_show_tabs (GimvThumbWin *tw)
{
   gboolean show = TRUE;

   if (!tw->notebook) return;
   if (tw->menuitem.tab)
      show = gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.tab));
   if (gtk_notebook_get_n_pages (GTK_NOTEBOOK (tw->notebook)) < 1)
      show = FALSE;
   if (gtk_notebook_get_show_tabs (GTK_NOTEBOOK (tw->notebook)) != show)
      gtk_notebook_set_show_tabs (GTK_NOTEBOOK (tw->notebook), show);
}


static void
cb_thumb_pages_changed (GtkNotebook *notebook, GtkWidget *child, guint num,
                        GimvThumbWin *tw)
{
   thumb_win_update_show_tabs (tw);
   thumb_tabs_update (notebook);
}


/* the tabs show only when there is more than the directory view */
static void
cb_side_pages_changed (GtkNotebook *notebook, GtkWidget *child, guint num,
                       GimvThumbWin *tw)
{
   gtk_notebook_set_show_tabs (notebook, gtk_notebook_get_n_pages (notebook) > 1);
}


/* where the directory view was: a notebook with it as "Folders", and the
 * "Date" and "Tag" tabs of the index next to it (as the side bar of
 * digiKam): the tree stays in view while the results are looked at */
static GtkWidget *
side_notebook_new (GimvThumbWin *tw)
{
   GtkWidget *notebook = gtk_notebook_new (), *label;

   gtk_widget_set_name (notebook, "SideNoteBook");
   /* not scrollable: the three short tabs are always all in view */
   gtk_notebook_set_show_border (GTK_NOTEBOOK (notebook), FALSE);
   label = gtkutil_icon_tab_label_new ("folder-symbolic", _("Folders"));
   gtk_notebook_append_page (GTK_NOTEBOOK (notebook), tw->dv->container, label);
   gtk_notebook_set_menu_label_text (GTK_NOTEBOOK (notebook), tw->dv->container, _("Folders"));
   gtk_notebook_set_tab_reorderable (GTK_NOTEBOOK (notebook), tw->dv->container, TRUE);
   gtk_notebook_set_show_tabs (GTK_NOTEBOOK (notebook), FALSE);
   g_signal_connect (notebook, "page-added", G_CALLBACK (cb_side_pages_changed), tw);
   g_signal_connect (notebook, "page-removed", G_CALLBACK (cb_side_pages_changed), tw);
   tw->side_notebook = notebook;
   return notebook;
}


static GtkWidget *
thumbnail_view_new (GimvThumbWin *tw)
{
   GtkWidget *notebook, *vbox;

   vbox = gimv_vbox_new (FALSE, 0);

   notebook = gtk_notebook_new ();
   gtk_widget_set_name (notebook, "ThumbViewNoteBook");
   gtk_widget_set_visible (notebook, TRUE);
   gimv_container_set_border_width (GTK_WIDGET (vbox), 2);
   gimv_box_pack_start (GTK_BOX (vbox), notebook, TRUE, TRUE, 0);

   gtk_notebook_set_tab_pos (GTK_NOTEBOOK (notebook),
                             tw->tab_pos);
   gtk_notebook_set_scrollable (GTK_NOTEBOOK (notebook), TRUE);
   gtk_notebook_popup_enable (GTK_NOTEBOOK (notebook));
   /* GTK4: gtk_notebook_set_tab_[hv]border () removed (use CSS) */
   g_signal_connect (G_OBJECT (notebook), "switch-page",
                       G_CALLBACK(cb_thumb_notebook_switch_page), tw);
   g_signal_connect_after (notebook, "switch-page",
                           G_CALLBACK (cb_thumb_notebook_switch_page_after), tw);
   g_signal_connect (G_OBJECT (notebook), "page-reordered",
                       G_CALLBACK(cb_thumb_notebook_page_reordered), tw);
   g_signal_connect (notebook, "page-added", G_CALLBACK (cb_thumb_pages_changed), tw);
   g_signal_connect (notebook, "page-removed", G_CALLBACK (cb_thumb_pages_changed), tw);

   g_object_set_data (G_OBJECT (notebook), "thumbwin", tw);
   dnd_src_set  (notebook, dnd_types_tab_component, dnd_types_tab_component_num);
   gimv_dnd_connect (GTK_WIDGET (notebook), GIMV_DND_DRAG_BEGIN, G_CALLBACK (cb_notebook_drag_begin), tw);
   gimv_dnd_connect (GTK_WIDGET (notebook), GIMV_DND_DRAG_DATA_GET, G_CALLBACK (cb_com_drag_data_get), tw);

   dnd_dest_set (notebook, dnd_types_all, dnd_types_all_num);
   g_object_set_data (G_OBJECT (notebook),
                        "gimv-component",
                        GINT_TO_POINTER (GIMV_COM_THUMB_VIEW));
   gimv_dnd_connect (GTK_WIDGET (notebook), GIMV_DND_DRAG_DATA_RECEIVED, G_CALLBACK (cb_notebook_drag_data_received), tw);

   dnd_dest_set (vbox, dnd_types_all, dnd_types_all_num);
   g_object_set_data (G_OBJECT (vbox),
                        "gimv-component",
                        GINT_TO_POINTER (GIMV_COM_THUMB_VIEW));
   gimv_dnd_connect (GTK_WIDGET (vbox), GIMV_DND_DRAG_DATA_RECEIVED, G_CALLBACK (cb_notebook_drag_data_received), tw);

   tw->notebook = notebook;

   return vbox;
}


static gint
image_preview_action (GimvImageView *iv, GimvEventButton *event, gint num)
{
   gint mx, my;

   /* option (Movie and Audio): a playing movie keeps the clicks from moving
      on to another file or
      zooming (the popup menu and the like still work) */
   if (conf.imgview_movie_lock_mouse && gimv_image_view_playable_is_busy (iv)) {
      switch (abs (num)) {
      case PREVIEW_NEXT: case PREVIEW_PREV:
      case PREVIEW_ZOOM_IN: case PREVIEW_ZOOM_OUT: case PREVIEW_FIT:
      case PREVIEW_ROTATE_CCW: case PREVIEW_ROTATE_CW: case PREVIEW_NAVWIN:
      case PREVIEW_UP: case PREVIEW_DOWN: case PREVIEW_LEFT: case PREVIEW_RIGHT:
         return TRUE;
      default:
         break;
      }
   }

   gimv_image_view_get_view_position (iv, &mx, &my);

   /* two pages: the side of the book clicked (the left button) */
   if ((abs (num) == PREVIEW_NEXT || abs (num) == PREVIEW_PREV)
       && event && event->button == 1 && gimv_image_view_spread_click (iv, event->x))
   {
      return TRUE;
   }

   switch (abs (num)) {
   case PREVIEW_NEXT:
      gimv_image_view_next (iv);
      break;
   case PREVIEW_PREV:
      gimv_image_view_prev (iv);
      break;
   case PREVIEW_SHAREDWIN:
      gimv_image_win_open_shared_window (iv->info);
      break;
   case PREVIEW_NEWWIN:
      if (iv->info)
         gimv_image_win_open_window (iv->info);
      break;
   case PREVIEW_POPUP:
      gimv_image_view_popup_menu (iv, event);
      break;
   case PREVIEW_ZOOM_IN:
      gimv_image_view_zoom_image (iv, GIMV_IMAGE_VIEW_ZOOM_IN, 0, 0);
      break;
   case PREVIEW_ZOOM_OUT:
      gimv_image_view_zoom_image (iv, GIMV_IMAGE_VIEW_ZOOM_OUT, 0, 0);
      break;
   case PREVIEW_FIT:
      gimv_image_view_zoom_image (iv, GIMV_IMAGE_VIEW_ZOOM_FIT, 0, 0);
      break;
   case PREVIEW_ROTATE_CCW:
      gimv_image_view_rotate_ccw (iv);
      break;
   case PREVIEW_ROTATE_CW:
      gimv_image_view_rotate_cw (iv);
      break;
   case PREVIEW_NAVWIN:
      gimv_image_view_open_navwin (iv, event->x_root, event->y_root);
      break;
   case PREVIEW_UP:
      my += 20;
      gimv_image_view_moveto (iv, mx, my);
      break;
   case PREVIEW_DOWN:
      my -= 20;
      gimv_image_view_moveto (iv, mx, my);
      break;
   case PREVIEW_LEFT:
      mx += 20;
      gimv_image_view_moveto (iv, mx, my);
      break;
   case PREVIEW_RIGHT:
      mx -= 20;
      gimv_image_view_moveto (iv, mx, my);
      break;
   case PREVIEW_OPEN_FOLDER:
      gimv_image_view_open_folder (iv);
      break;
   case PREVIEW_LOUPE:
      if (num > 0)
         gimv_image_view_loupe_begin (iv, event->x, event->y);
      break;
   default:
      break;
   }

   return TRUE;
}



/* the label of two pages: its text, at the width of the widest text of
   the book (see gimv_image_view_spread_status_widest ()) */
static void
spread_label_update (GtkWidget *label, GimvImageView *iv)
{
   gchar *text = gimv_image_view_spread_status (iv);
   gchar *widest = gimv_image_view_spread_status_widest (iv);
   gint w = -1;

   if (widest) {
      PangoLayout *layout = gtk_widget_create_pango_layout (label, widest);
      gint b = 0;
      pango_layout_get_pixel_size (layout, &w, &b);
      g_object_unref (layout);
      g_free (widest);
   }
   gtk_widget_set_size_request (label, w, -1);
   gtk_label_set_xalign (GTK_LABEL (label), 0.0);
   if (g_strcmp0 (gtk_label_get_text (GTK_LABEL (label)), text ? text : "")) {
      gtk_label_set_text (GTK_LABEL (label), text ? text : "");
      gimv_status_label_repaint (label);
   }
   gtk_widget_set_visible (label, text != NULL);
   g_free (text);
}


/* the preview: two pages or not, which, in the status bar */
static void
cb_preview_spread_changed (GimvImageView *iv, GimvThumbWin *tw)
{
   if (!g_list_find (ThumbWinList, tw) || !tw->priv) return;
   if (tw->priv->spread_label)
      spread_label_update (tw->priv->spread_label, iv);
}

static gint
cb_image_preview_pressed (GimvImageView *iv, GimvEventButton *event, gpointer data)
{
   gint num;

   g_return_val_if_fail (iv, TRUE);
   g_return_val_if_fail (event, TRUE);

   num = prefs_mouse_get_num_from_event (event, conf.preview_mouse_button);
   if (num > 0)
      return image_preview_action (iv, event, num);

   return TRUE;
}


static gint
cb_image_preview_clicked (GimvImageView *iv, GimvEventButton *event, gpointer data)
{
   gint num;

   g_return_val_if_fail (iv, TRUE);
   g_return_val_if_fail (event, TRUE);

   num = prefs_mouse_get_num_from_event (event, conf.preview_mouse_button);
   if (num < 0)
      return image_preview_action (iv, event, num);

   return TRUE;
}


static gboolean
cb_unset_com_dnd (GtkWidget *widget,
                  GimvEventButton *event,
                  GimvThumbWin *tw)
{
   g_return_val_if_fail (tw, FALSE);
   g_return_val_if_fail (tw->cv, FALSE);
   gimv_drag_source_unset (tw->cv->notebook);

   return FALSE;
}


static gboolean
cb_reset_com_dnd (GtkWidget *widget,
                  GimvEventButton *event,
                  GimvThumbWin *tw)
{
   g_return_val_if_fail (tw, FALSE);
   g_return_val_if_fail (tw->cv, FALSE);
   dnd_src_set  (tw->cv->notebook,
                 dnd_types_component,
                 dnd_types_component_num);
   return FALSE;
}


/* the width of the information kept for the next time */
static void
preview_info_keep_width (GimvThumbWin *tw)
{
   gint w;

   if (!tw->info_panel || !gtk_widget_get_visible (tw->info_panel)) return;
   w = gtk_widget_get_width (tw->info_panel);
   if (w > 50) conf.thumbwin_preview_info_width = w;
}


/* the information given its width when the paned has one */
static gboolean
idle_preview_info_width (gpointer data)
{
   GimvThumbWin *tw = data;
   gint w;

   if (tw->info_paned && tw->info_panel && gtk_widget_get_visible (tw->info_panel)) {
      w = gtk_widget_get_width (tw->info_paned);
      if (w <= 1) {
         /* not laid out yet (the preview hidden): when it is */
         return G_SOURCE_CONTINUE;
      }
      gtk_paned_set_position (GTK_PANED (tw->info_paned),
                              MAX (w / 3, w - MAX (conf.thumbwin_preview_info_width, 120)));
   }
   g_object_unref (tw);
   return G_SOURCE_REMOVE;
}


static void
preview_info_show (GimvThumbWin *tw, gboolean show)
{
   if (!tw->info_panel) return;
   if (show == gtk_widget_get_visible (tw->info_panel)) {
      if (show) gimv_info_panel_set_info (tw->info_panel, tw->iv ? tw->iv->info : NULL);
      return;
   }
   if (!show) preview_info_keep_width (tw);
   gtk_widget_set_visible (tw->info_panel, show);
   /* the panel follows the image only while it is shown */
   gimv_info_panel_set_info (tw->info_panel, show && tw->iv ? tw->iv->info : NULL);
   if (show) g_timeout_add (100, idle_preview_info_width, g_object_ref (tw));
   if (tw->iv) gimv_image_view_refit_when_resized (tw->iv);
}


static void
cb_preview_info_image_changed (GimvImageView *iv, GimvThumbWin *tw)
{
   if (tw->info_panel && gtk_widget_get_visible (tw->info_panel))
      gimv_info_panel_set_info (tw->info_panel, iv->info);
}


static GtkWidget *
image_preview_new (GimvThumbWin *tw)
{
   GimvCommentView *cv;
   GtkWidget *label;
   gboolean show_scrollbar;

   cv = tw->cv = gimv_comment_view_create ();
   /*
    *  GTK4: the comment view's accel group isn't added to this window any
    *  more (GtkAccelGroup is gone, the comment view handles its own
    *  shortcuts), so there is nothing to remove on "delete_event" either.
    */
   gimv_event_connect (GTK_WIDGET (cv->value_entry), GIMV_EVENT_FOCUS_IN, G_CALLBACK (cb_focus_in), tw);
   gimv_event_connect (GTK_WIDGET (cv->value_entry), GIMV_EVENT_FOCUS_OUT, G_CALLBACK (cb_focus_out), tw);
   gimv_event_connect (GTK_WIDGET (cv->note_box), GIMV_EVENT_FOCUS_IN, G_CALLBACK (cb_focus_in), tw);
   gimv_event_connect (GTK_WIDGET (cv->note_box), GIMV_EVENT_FOCUS_OUT, G_CALLBACK (cb_focus_out), tw);

   /* create image view and attach to comment view notebook */
   label = gtk_label_new (_("Preview"));
   gtk_widget_set_name (label, "TabLabel");

   tw->iv = GIMV_IMAGE_VIEW (gimv_image_view_new (NULL));

   g_signal_connect (G_OBJECT (tw->iv), "image_pressed",
                       G_CALLBACK (cb_image_preview_pressed), tw);
   g_signal_connect (G_OBJECT (tw->iv), "image_clicked",
                       G_CALLBACK (cb_image_preview_clicked), tw);
   g_signal_connect (G_OBJECT (tw->iv), "spread_changed",
                       G_CALLBACK (cb_preview_spread_changed), tw);

   /* override prefs */
   gimv_image_view_set_player_visible (tw->iv, tw->player_visible);
   g_object_set (G_OBJECT (tw->iv),
                  "x_scale",           conf.preview_scale,
                  "y_scale",           conf.preview_scale,
                  "default_zoom",      conf.preview_zoom,
                  "default_rotation",  conf.preview_rotation,
                  "keep_aspect",       conf.preview_keep_aspect,
                  "keep_buffer",       conf.preview_buffer,
                  "show_scrollbar",    conf.preview_scrollbar,
                  NULL);

   gimv_image_view_create_popup_menu (GTK_WIDGET (tw),
                                      tw->iv, "<ThumbWinPreviewPop>");

   /* set component DnD */
   /* FIXME!! image view and comment view shuold be seperated */
   dnd_src_set  (cv->notebook, dnd_types_component, dnd_types_component_num);
   g_object_set_data (G_OBJECT (cv->notebook),
                        "gimv-component",
                        GINT_TO_POINTER (GIMV_COM_IMAGE_VIEW));
   gimv_dnd_connect (GTK_WIDGET (cv->notebook), GIMV_DND_DRAG_BEGIN, G_CALLBACK (cb_com_drag_begin), tw);
   gimv_dnd_connect (GTK_WIDGET (cv->notebook), GIMV_DND_DRAG_DATA_GET, G_CALLBACK (cb_com_drag_data_get), tw);

   dnd_dest_set (cv->main_vbox, dnd_types_component, dnd_types_component_num);
   g_object_set_data (G_OBJECT (cv->main_vbox),
                        "gimv-component",
                        GINT_TO_POINTER (GIMV_COM_IMAGE_VIEW));
   gimv_dnd_connect (GTK_WIDGET (cv->main_vbox), GIMV_DND_DRAG_DATA_RECEIVED, G_CALLBACK (cb_com_swap_drag_data_received), tw);
   /* END FIXME!! */

   /* FIXME!! */
   /* for avoiding gtk's bug */
   gimv_event_connect (GTK_WIDGET (tw->iv), GIMV_EVENT_BUTTON_PRESS, G_CALLBACK (cb_unset_com_dnd), tw);
   gimv_event_connect (GTK_WIDGET (tw->iv), GIMV_EVENT_BUTTON_RELEASE, G_CALLBACK (cb_reset_com_dnd), tw);
   gimv_event_connect (GTK_WIDGET (gtk_widget_get_parent (tw->cv->comment_clist)), GIMV_EVENT_BUTTON_PRESS, G_CALLBACK (cb_unset_com_dnd), tw);
   gimv_event_connect (GTK_WIDGET (gtk_widget_get_parent (tw->cv->comment_clist)), GIMV_EVENT_BUTTON_RELEASE, G_CALLBACK (cb_reset_com_dnd), tw);
   gimv_event_connect (GTK_WIDGET (gtk_widget_get_parent (tw->cv->note_box)), GIMV_EVENT_BUTTON_PRESS, G_CALLBACK (cb_unset_com_dnd), tw);
   gimv_event_connect (GTK_WIDGET (gtk_widget_get_parent (tw->cv->note_box)), GIMV_EVENT_BUTTON_RELEASE, G_CALLBACK (cb_reset_com_dnd), tw);
   /* END FIXME!! */

   gtk_widget_set_visible (GTK_WIDGET (tw->iv), TRUE);
   g_object_get (G_OBJECT (tw->iv),
                   "show_scrollbar", &show_scrollbar,
                   NULL);
   if (!show_scrollbar)
      gimv_image_view_hide_scrollbar (tw->iv);
   /* the information (data, notes, EXIF) at the right of the preview, as
      in the image window: seen with the image, without going to the tabs */
   tw->info_paned = gtk_paned_new (GTK_ORIENTATION_HORIZONTAL);
   gtk_paned_set_wide_handle (GTK_PANED (tw->info_paned), TRUE);
#ifdef ENABLE_INDEX
   /* the faces of the image can be shown at the right of the preview */
   gtk_paned_set_start_child (GTK_PANED (tw->info_paned), gimv_face_panel_wrap (tw->iv));
#else
   gtk_paned_set_start_child (GTK_PANED (tw->info_paned), GTK_WIDGET (tw->iv));
#endif
   tw->info_panel = gimv_info_panel_new ();
   gtk_paned_set_end_child (GTK_PANED (tw->info_paned), tw->info_panel);
   gtk_paned_set_resize_end_child (GTK_PANED (tw->info_paned), FALSE);
   gtk_paned_set_shrink_end_child (GTK_PANED (tw->info_paned), FALSE);
   gtk_widget_set_visible (tw->info_panel, FALSE);
   g_signal_connect (G_OBJECT (tw->iv), "image_changed",
                     G_CALLBACK (cb_preview_info_image_changed), tw);
   gtk_notebook_prepend_page (GTK_NOTEBOOK(cv->notebook), tw->info_paned, label);
   if (conf.thumbwin_show_preview_info)
      preview_info_show (tw, TRUE);
   gtk_notebook_set_current_page (GTK_NOTEBOOK(cv->notebook), 0);

   return cv->main_vbox;
}


/*
 *  GTK4: the items of the display mode option menu (a GtkDropDown now) can't
 *  have accelerators.  The keys are installed as shortcuts of the window
 *  which select the corresponding display mode, like activating the item.
 */
static gboolean
cb_disp_mode_shortcut (GtkWidget *widget, gpointer data)
{
   GimvThumbWin *tw = GIMV_THUMB_WIN (widget);
   gint num = GPOINTER_TO_INT (data);

   if (!tw->summary_mode_menu) return FALSE;
   if (!gtk_widget_is_sensitive (tw->summary_mode_menu)) return FALSE;

   gtk_drop_down_set_selected (GTK_DROP_DOWN (tw->summary_mode_menu), num);

   return TRUE;
}


static void
add_accel_label_to_disp_mode_menu (GimvThumbWin *tw)
{
   GListModel *model;
   gint i, n_items, num = sizeof (akey.thumbwin_disp_mode) / sizeof (gchar *);

   g_return_if_fail (tw && tw->summary_mode_menu);
   g_return_if_fail (GTK_IS_DROP_DOWN (tw->summary_mode_menu));

   model = gtk_drop_down_get_model (GTK_DROP_DOWN (tw->summary_mode_menu));
   if (!model) return;
   n_items = g_list_model_get_n_items (model);

   for (i = 0; i < n_items && i < num; i++) {
      guint keyval = 0;
      GdkModifierType mod = 0;

      if (akey.thumbwin_disp_mode[i] && *akey.thumbwin_disp_mode[i]) {
         if (!gimv_accelerator_parse (akey.thumbwin_disp_mode[i], &keyval, &mod))
            continue;
         if (!keyval) continue;
         gimv_widget_add_shortcut (GTK_WIDGET (tw), keyval, mod,
                                   cb_disp_mode_shortcut, GINT_TO_POINTER (i));
      }
   }
}



/******************************************************************************
 *
 *   Callback functions for menubar.
 *
 ******************************************************************************/
/* the selected images of the current tab, else the preview */
static void
cb_print (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   GimvThumbView *tv;
   GList *thumblist = NULL, *node, *infos = NULL;

   g_return_if_fail (GIMV_IS_THUMB_WIN (tw));

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (tv)
      thumblist = gimv_thumb_view_get_selection_list (tv);

   if (!thumblist && tw->iv && tw->show_preview && tw->iv->info) {
      gimv_print_image_view (tw->iv, GTK_WINDOW (tw));
      return;
   }

   for (node = thumblist; node; node = g_list_next (node)) {
      GimvThumb *thumb = node->data;
      if (thumb && thumb->info)
         infos = g_list_append (infos, thumb->info);
   }
   g_list_free (thumblist);

   if (!infos) {
      gtkutil_message_dialog (_("Print"), _("Select images to print."),
                              GTK_WINDOW (tw));
      return;
   }

   gimv_print_images (infos, GTK_WINDOW (tw));
   g_list_free (infos);
}


static void
cb_shortcuts (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   gimv_shortcuts_win_open (GTK_WINDOW (tw));
}


static void
cb_open (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   switch (action) {
   case OPEN_FILE:
      /* GtkFileDialog can not be raised: do not open a second one */
      if (!tw->open_dialog)
         create_filebrowser (tw);
      break;
   case OPEN_IMAGEWIN:
      gimv_image_win_open_window (NULL);   
      break;
   case OPEN_THUMBWIN:
      gimv_thumb_win_open_window();
      break;
   case OPEN_THUMBTAB:
      gimv_thumb_win_create_new_tab (tw);
      break;
   case OPEN_PREFS:
      gimv_prefs_win_open_idle ("/Thumbnail Window", GTK_WINDOW (tw));
      break;
   case OPEN_GIMV_INFO:
      gimvhelp_open_info_window ();
      break;
   default:
      break;
   }
}


static void
cb_close (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   switch (action) {
   case CLOSE_THUMBWIN:
      if (g_list_length (ThumbWinList) == 1 && conf.thumbwin_save_win_state)
         gimv_thumb_win_save_state (tw);
      gimv_widget_destroy (GTK_WIDGET (tw));
      break;
   case CLOSE_THUMBTAB:
      gimv_thumb_win_close_tab (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
      break;
   case CLOSE_ALL:
      gimv_quit ();
      break;
   default:
      break;
   }
}


static void
cb_bookmark (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   GimvThumbView *tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (tv) gimv_thumb_view_bookmark_selection (tv);
}


#ifdef ENABLE_INDEX
static void
cb_edit_tags (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   GimvThumbView *tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (tv) gimv_thumb_view_edit_tags_selection (tv);
}
#endif


static void
cb_select_all (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   GimvThumbView *tv;

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (!tv) return;

   gimv_thumb_view_set_selection_all (tv, action);
}


static void
cb_refresh_list (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   GimvThumbView *tv;

   if (!tw) return;

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (!tv) return;

   gimv_thumb_view_refresh_list (tv);
}

static void
cb_reload (GimvThumbWin *tw, ThumbLoadType type, GimvMenuItem *widget)
{
   gimv_thumb_win_reload_thumbnail (tw, type);
}


#ifdef ENABLE_INDEX
static void
cb_search_images (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   gimv_index_search_open (tw);
}


static void
cb_missing_images (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   gimv_index_missing_open (GTK_WINDOW (tw), NULL);
}


/* the same files of all the indexed images */
static void
cb_find_dupl_index (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   gimv_dupl_win_open_index (GTK_WINDOW (tw), NULL, NULL);
}
#endif


static void
cb_clean_caches (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   gimv_thumb_clean_open (GTK_WINDOW (tw));
}


static void
cb_clear_cache (GimvThumbWin *tw, CacheClearType type, GimvMenuItem *widget)
{
   const gchar *path;

   if (gimv_thumb_cache_write_disabled ()) return;

   switch (type) {
   case CLEAR_CACHE_TAB:
   {
      GimvThumbView *tv;

      tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
      if (!tv) return;

      path = gimv_thumb_view_get_path (tv);
      gimv_thumb_cache_clear (path, conf.cache_write_type, 0, NULL);
      break;
   }
   case CLEAR_CACHE_ALL:
      /* GImageView's: asked once with the number and the size, in a thread */
      if (!strcmp (conf.cache_write_type, "GImageView"))
         gimv_thumb_clean_clear_all (GTK_WINDOW (tw));
      else
         gimv_thumb_cache_clear (NULL, conf.cache_write_type, 0, NULL);
      break;
   default:
      break;
   }
}


static void
cb_names_utf8 (GimvThumbWin *tw, guint action, GimvMenuItem *menuitem)
{
   GimvThumbView *tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (tv) gimv_thumb_view_names_to_utf8 (tv);
}


static void
cb_file_operate (GimvThumbWin *tw, guint action, GimvMenuItem *menuitem)
{
   GimvThumbView  *tv;

   g_return_if_fail (tw);
   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (!tv) return;

   switch (action) {
   case FILE_COPY:
      gimv_thumb_view_file_operate (tv, FILE_COPY);
      break;
   case FILE_MOVE:
      gimv_thumb_view_file_operate (tv, FILE_MOVE);
      break;
   case FILE_LINK:
      gimv_thumb_view_file_operate (tv, FILE_LINK);
      break;
   case FILE_RENAME:
      gimv_thumb_view_rename_file (tv);
      break;
   case FILE_REMOVE:
      gimv_thumb_view_delete_files (tv);
      break;
   default:
      break;
   }
}


/* the window comparing two images, A and B put in by a drop or [Open...]
   (the images selected, two at most, put in at first) */
static void
cb_compare_images (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   GimvThumbView *tv;
   GList *sel = NULL, *node, *paths = NULL;
   gint n = 0;

   g_return_if_fail (tw);

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (tv) sel = gimv_thumb_view_get_selection_list (tv);
   for (node = sel; node && n < 2; node = node->next) {
      GimvImageInfo *info = GIMV_THUMB (node->data)->info;
      if (!info || gimv_image_info_is_in_archive (info)) continue;
      paths = g_list_append (paths, (gpointer) gimv_image_info_get_path (info));
      n++;
   }
   gimv_dupl_compare_open_files (GTK_WINDOW (tw), paths);
   g_list_free (paths);
   g_list_free (sel);
}


static void
cb_find_similar (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   GimvThumbView *tv;

   g_return_if_fail (tw);

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (!tv) return;

   gimv_thumb_view_find_duplicates (tv);
}


static void
cb_move_tab (GimvThumbWin *tw, MoveTabItem item, GimvMenuItem *widget)
{
   GtkWidget *page_container;
   gint current_page;

   current_page = gtk_notebook_get_current_page (GTK_NOTEBOOK (tw->notebook));
   if (current_page < 0) return;

   page_container = gtk_notebook_get_nth_page (GTK_NOTEBOOK (tw->notebook),
                                               current_page);

   switch (item) {
   case LEFT:
      gtk_notebook_reorder_child (GTK_NOTEBOOK (tw->notebook),
                                  page_container, current_page - 1);
      break;
   case RIGHT:
      gtk_notebook_reorder_child (GTK_NOTEBOOK (tw->notebook),
                                  page_container, current_page + 1);
      break;
   default:
      break;
   }
}


static void
cb_cut_out_tab (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   GimvThumbWin *tw_new;
   GimvThumbView  *tv;

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (!tv) return;

   /* open new window */
   tw_new = gimv_thumb_win_open_window ();

   gimv_thumb_win_detach_tab (tw_new, tw, tv);
}


/* a sort chosen: for the tab shown only (each tab keeps its own).  Chosen
   in a folder or a collection, it is the default of the tabs opened after
   too (kept in gimvrc); an archive opens by name all the same. */
static void
sort_tab (GimvThumbWin *tw, GimvSortItem sortitem, GimvSortFlag sortflags)
{
   GimvThumbView *tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);

   if (!tv || tv->mode != GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      tw->sortitem = sortitem;
      tw->sortflags = sortflags;
   }
   if (!tv) return;

   gimv_thumb_view_set_sort (tv, sortitem, sortflags);
   g_object_set_data (G_OBJECT (tv), GIMV_THUMB_VIEW_KEEP_ORDER, NULL);
   gimv_thumb_view_set_widget (tv, tv->tw, tv->container, tv->summary_mode);
}


static void
cb_sort_item (GimvThumbWin *tw, GimvSortItem sortitem, GimvMenuItem *widget)
{
   GimvThumbView *tv;
   gint flags = 0;

   if (g_object_get_data (G_OBJECT (tw), SORT_SYNCING)) return;
   if (widget && !gimv_menu_item_get_active (GIMV_MENU_ITEM (widget))) return;

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (tv) gimv_thumb_view_peek_sort (tv, &flags);
   else    flags = tw->sortflags;
   sort_tab (tw, sortitem, flags);
}


static void
cb_sort_flag (GimvThumbWin *tw, GimvSortFlag sortflag, GimvMenuItem *widget)
{
   GimvThumbView *tv;
   gint item, flags = 0;

   if (g_object_get_data (G_OBJECT (tw), SORT_SYNCING)) return;

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (tv) {
      item = gimv_thumb_view_peek_sort (tv, &flags);
   } else {
      item = tw->sortitem;
      flags = tw->sortflags;
   }
   if (gimv_menu_item_get_active (GIMV_MENU_ITEM (widget)))
      flags |= sortflag;
   else
      flags &= ~sortflag;
   sort_tab (tw, item, flags);
}


static void
cb_switch_layout (GimvThumbWin *tw, gint action, GimvMenuItem *widget)
{
   gimv_thumb_win_change_layout (tw, action);
}


static void
cb_switch_tab_pos (GimvThumbWin *tw, GtkPositionType pos, GimvMenuItem *widget)
{
   g_return_if_fail (tw);

   tw->tab_pos = pos;
   gtk_notebook_set_tab_pos (GTK_NOTEBOOK (tw->notebook),
                             tw->tab_pos);
}


static void
g_list_randomize (GList **lix)
{
   GList *newlist = NULL;

   gint num_elements;
   while ((num_elements = g_list_length(*lix)) > 0) {
        GList *element = g_list_nth(*lix, g_random_int_range(0, num_elements));

        newlist = g_list_append(newlist, element->data);
        *lix = g_list_remove_link(*lix, element);
   }

   *lix = newlist;
}


static void
cb_slideshow (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   GimvThumbView *tv;
   GimvThumb *thumb;
   GimvSlideShow *slideshow;
   GList *filelist = NULL, *list, *selection, *node, *start = NULL;

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (!tv) return;
   if (!tv->priv) return;

   selection = gimv_thumb_view_get_selection_list (tv);

   if (tw->priv->slideshow_selected_only)
      list = selection;
   else
      list = tv->thumblist;

   for (node = list; node; node = g_list_next (node)) {
      thumb = node->data;

      if (gimv_image_info_is_dir (thumb->info)
          || gimv_image_info_is_archive (thumb->info))
      {
         continue;
      }

      if (gimv_image_info_is_movie (thumb->info)) {
         if (tw->priv->slideshow_file_type == SLIDESHOW_IMAGES_ONLY)
            continue;
      } else {
         if (tw->priv->slideshow_file_type == SLIDESHOW_MOVIES_ONLY)
            continue;
      }

      filelist = g_list_append (filelist, gimv_image_info_ref (thumb->info));

      if (!start) {
         if (tw->priv->slideshow_order == SLIDESHOW_START_FROM_SELECTED) {
            if (g_list_find (selection, thumb))
               start = g_list_find (filelist, thumb->info);
         } else {
            start = filelist;
         }
      }
   }

   if (filelist) {
      if (tw->priv->slideshow_order == SLIDESHOW_RANDOM_ORDER) {
         g_list_randomize(&filelist);
         start = filelist;
      }

      slideshow = gimv_slideshow_new_with_filelist (filelist, start);
      if (slideshow)
         gimv_slideshow_play (slideshow);
   }

   g_list_free (selection);
}


static void
cb_slideshow_order (GimvThumbWin  *tw, SlideShowOrder action, GimvMenuItem *widget)
{
   if (tw && tw->priv)
      tw->priv->slideshow_order = action;
}


static void
cb_slideshow_selected (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   if (tw && tw->priv)
      tw->priv->slideshow_selected_only
         = gimv_menu_item_get_active (GIMV_MENU_ITEM (widget));
}


static void
cb_slideshow_file_type (GimvThumbWin *tw, SlideShowFileType action,
                        GimvMenuItem *widget)
{
   if (tw && tw->priv)
      tw->priv->slideshow_file_type = action;
}


static void
cb_switch_page (GimvThumbWin *tw, SwitchPage action, GimvMenuItem *widget)
{
   switch (action) {
   case FIRST:
      gtk_notebook_set_current_page (GTK_NOTEBOOK (tw->notebook), 0);
      break;
   case LAST:
      gtk_notebook_set_current_page (GTK_NOTEBOOK (tw->notebook), -1);
      break;
   case NEXT:
      gtk_notebook_next_page (GTK_NOTEBOOK (tw->notebook));
      break;
   case PREV:
      gtk_notebook_prev_page (GTK_NOTEBOOK (tw->notebook));
      break;
   default:
      break;
   }
}


static void
cb_focus (GimvThumbWin *tw, FocusItem item, GimvMenuItem *menuitem)
{
   GtkWidget *widget;

   switch (item) {
   case DIR_VIEW:
      widget = tw->dv->dirtree;
      break;
   case THUMBNAIL_VIEW:
   {
      GimvThumbView *tv;

      tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
      if (tv)
         gimv_thumb_view_grab_focus (tv);
      return;
   }
   case PREVIEW:
      widget = tw->iv->draw_area;
      break;
   case LOCATION_ENTRY:
      widget = tw->location_entry;
      break;
   default:
      return;
   }

   if (GTK_IS_WIDGET (widget))
      gtk_widget_grab_focus (widget);
}


static void
cb_toggle_view (GimvThumbWin *tw, GimvComponentType item, GimvMenuItem *widget)
{
   g_return_if_fail (tw && (tw->layout_type < compose_type_num));
   gimv_thumb_win_pane_set_visible (tw, item);
}


static void
cb_toggle_show (GimvThumbWin *tw, ShowItem sitem, GimvMenuItem *widget)
{
   GtkWidget *item = NULL;

   switch (sitem) {
   case MENUBAR:
      item = tw->menubar_handle;
      break;
   case TOOLBAR:
      item = tw->toolbar_handle;
      break;
   case TAB:
      thumb_win_update_show_tabs (tw);
      break;
   case STATUSBAR:
      item = tw->status_bar_container;
      break;
   case DIR_TOOLBAR:
      if (!tw->dv) return;
      if (gimv_menu_item_get_active (GIMV_MENU_ITEM (widget))) {
         dirview_show_toolbar (tw->dv);
      } else {
         dirview_hide_toolbar (tw->dv);
      }
      return;
   case PREVIEW_TAB:
      if (tw->cv)
         gtk_notebook_set_show_tabs (GTK_NOTEBOOK(tw->cv->notebook), 
                                     gimv_menu_item_get_active (GIMV_MENU_ITEM (widget)));
      break;
   case PREVIEW_INFO:
      preview_info_show (tw, gimv_menu_item_get_active (GIMV_MENU_ITEM (widget)));
      return;
   default:
      return;
      break;
   }

   if (sitem == TAB || sitem == PREVIEW_TAB)
      return;

   if (gimv_menu_item_get_active (GIMV_MENU_ITEM (widget))) {
      gtk_widget_set_visible (item, TRUE);
   } else {
      gtk_widget_set_visible (item, FALSE);
   }
}


static void
cb_switch_player (GimvThumbWin *tw, GimvImageViewPlayerVisibleType visible, GimvMenuItem *widget)
{
   g_return_if_fail (tw);
   g_return_if_fail (GIMV_IS_IMAGE_VIEW (tw->iv));

   gimv_image_view_set_player_visible (tw->iv, visible);
   tw->player_visible = gimv_image_view_get_player_visible (tw->iv);
}


static void
cb_toggle_maximize (GimvThumbWin *tw, guint action, GimvMenuItem *widget)
{
   /*
    *  GTK4: windows can't be moved/resized to the screen size directly,
    *  ask the window manager to maximize the window instead.
    */
   if (gimv_menu_item_get_active (GIMV_MENU_ITEM (widget))) {
      /* GTK4: the default size follows the window size (the allocation is
         already gone while the window is destroyed) */
      gtk_window_get_default_size (GTK_WINDOW (tw), &tw->win_width, &tw->win_height);
      tw->win_x = 0;
      tw->win_y = 0;

      tw->fullscreen = TRUE;
      gtk_window_maximize (GTK_WINDOW (tw));

   } else {
      gtk_window_unmaximize (GTK_WINDOW (tw));
      tw->fullscreen = FALSE;
   }
}


static void
cb_win_composition_menu (GimvMenuItem *item, gpointer data)
{
   GimvThumbWin *tw = data;
   GimvMenuItem *menuitem;
   gpointer p;
   gint num, n_win_comps;
   gboolean active;

   g_return_if_fail (tw);

   p = g_object_get_data (G_OBJECT (item), "num");
   num = GPOINTER_TO_INT (p);
   n_win_comps = sizeof (win_comp) / sizeof (gboolean) / 3;
   if (num < 0 || num > n_win_comps) return;

   conf.thumbwin_pane1_horizontal = win_comp[num][0];
   conf.thumbwin_pane2_horizontal = win_comp[num][1];
   conf.thumbwin_pane2_attach_1   = win_comp[num][2];
   layout_menu_set_icons (tw);

   menuitem = tw->menuitem.layout[5];
   active = gimv_menu_item_get_active (menuitem);
   gimv_menu_item_set_active (menuitem, TRUE);
   /* GTK2 emitted "activate" to re-layout if the item was already active */
   if (active)
      cb_switch_layout (tw, -1, menuitem);
}



/******************************************************************************
 *
 *  Callback functions for toolbar buttons.
 *
 ******************************************************************************/
static void
cb_location_entry_enter (GtkEditable *entry, GimvThumbWin *tw)
{
   const gchar *path_internal;
   gchar *path, *dir;

   g_return_if_fail (tw);

   path_internal = gtk_editable_get_text (GTK_EDITABLE (entry));
   path = charset_internal_to_locale (path_internal);

   if (isdir (path)) {
      dir = add_slash (path);
      open_dir_images (dir, tw, NULL, LOAD_CACHE, conf.scan_dir_recursive);
      g_free (dir);
   } else if (file_exists (path)) {
      if (fr_archive_utils_get_file_name_ext (path)) {
         open_archive_images (path, tw, NULL, LOAD_CACHE);
      } else {
         GimvImageInfo *info = gimv_image_info_get (path);
         if (info)
            gimv_image_view_change_image (tw->iv, info);
      }
   }

   g_free (path);
}


static gboolean
cb_location_entry_key_press (GtkWidget *widget, 
                             GimvEventKey *event,
                             GimvThumbWin *tw)
{
   const gchar *path_internal;
   guint comp_key1 = 0, comp_key2 = 0;
   GdkModifierType comp_mods1 = 0, comp_mods2 = 0;

   g_return_val_if_fail (tw, FALSE);

   if (akey.common_auto_completion1)
      gtk_accelerator_parse (akey.common_auto_completion1,
                             &comp_key1, &comp_mods1);
   if (akey.common_auto_completion2)
      gtk_accelerator_parse (akey.common_auto_completion2,
                             &comp_key2, &comp_mods2);

   if (event->keyval == GDK_KEY_Return || event->keyval == GDK_KEY_KP_Enter) {
      gchar *path;

      path_internal = gtk_editable_get_text (GTK_EDITABLE (widget));
      path = charset_internal_to_locale (path_internal);

      if (isdir (path)) {
         gchar *dir = add_slash (path);
         open_dir_images (dir, tw, NULL, LOAD_CACHE, conf.scan_dir_recursive);
         g_free (dir);
      } else if (file_exists (path)) {
         if (fr_archive_utils_get_file_name_ext (path)) {
            open_archive_images (path, tw, NULL, LOAD_CACHE);
         } else {
            GimvImageInfo *info = gimv_image_info_get (path);
            if (info)
               gimv_image_view_change_image (tw->iv, info);
         }
      }

      g_free (path);

      return TRUE;

   } else if (event->keyval == GDK_KEY_Tab
              || (event->keyval == comp_key1 && (!comp_mods1 || (event->state & comp_mods1)))
              || (event->keyval == comp_key2 && (!comp_mods2 || (event->state & comp_mods2))))
      {
         gchar *text, *dirname;
         gint n;

         path_internal = gtk_editable_get_text (GTK_EDITABLE (widget));
         n = auto_compl_get_n_alternatives (path_internal);

         if (n < 1) return TRUE;

         text = auto_compl_get_common_prefix ();

         if (n == 1) {
            auto_compl_hide_alternatives ();
            gtk_editable_set_text (GTK_EDITABLE (widget), text);
            if (text[strlen(text) - 1] != '/') {
               gint pos = -1;
               gtk_editable_insert_text (GTK_EDITABLE (widget), "/", -1, &pos);
            }
            dirview_change_dir (tw->dv, text);
         } else {
            gtk_editable_set_text (GTK_EDITABLE (widget), text);
            dirname = g_path_get_dirname (text);
            if (tw->show_dirview)
               dirview_change_dir (tw->dv, dirname);
            g_free (dirname);
            auto_compl_show_alternatives (widget);
         }

         gtk_editable_set_position (GTK_EDITABLE (widget), -1);

         g_free (text);

         return TRUE;

      } else if (event->keyval == GDK_KEY_Escape) {
         gtk_window_set_focus (GTK_WINDOW (tw), NULL);
         return TRUE;

      } else if (event->keyval == GDK_KEY_Right || event->keyval == GDK_KEY_Left
                 || event->keyval == GDK_KEY_Up || event->keyval == GDK_KEY_Down)
         {
            return TRUE;
         }

   return TRUE;
}


static void
cb_location_entry_drag_data_received (GtkWidget *widget,
                                      GimvDragContext *context,
                                      gint x, gint y,
                                      GimvSelectionData *seldata,
                                      guint info,
                                      guint time,
                                      gpointer data)
{
   GimvThumbWin *tw = data;
   GList *list;

   switch (info) {
   case TARGET_URI_LIST:
      list = dnd_get_file_list ((const gchar *) seldata->data, seldata->length);
      gimv_thumb_win_location_entry_set_text (tw, list->data);
      g_list_foreach (list, (GFunc) g_free, NULL);
      g_list_free (list);
      break;

   default:
      break;
   }
}


static void
cb_open_button (GtkWidget *widget, GimvThumbWin *tw)
{
   /* GtkFileDialog can not be raised: do not open a second one */
   if (!tw->open_dialog)
      create_filebrowser (tw);
}


static void
cb_refresh_button (GtkWidget *widget, GimvThumbWin *tw)
{
   /* ThumbView *tv; */

   if (!tw) return;

   g_signal_handlers_block_by_func (G_OBJECT (widget),
                                     G_CALLBACK (cb_refresh_button),
                                     tw);

   gimv_thumb_win_reload_thumbnail (tw, LOAD_CACHE);

   g_signal_handlers_unblock_by_func (G_OBJECT (widget),
                                       G_CALLBACK (cb_refresh_button),
                                       tw);
}


static void
cb_previous_button (GtkWidget *widget, GimvThumbWin *tw)
{
   gtk_notebook_prev_page (GTK_NOTEBOOK (tw->notebook));
}



static void
cb_next_button (GtkWidget *widget, GimvThumbWin *tw)
{
   gtk_notebook_next_page (GTK_NOTEBOOK (tw->notebook));
}


static void
cb_skip_button (GtkWidget *widget, GimvThumbWin *tw)
{
   GimvThumbView *tv;

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);

   if (tv && tv->progress) {
      tv->progress->status = CANCEL;
   }
}


static gboolean
cb_size_spinner_key_press (GtkWidget *widget, 
                           GimvEventKey *event,
                           GimvThumbWin *tw)
{
   g_return_val_if_fail (tw, FALSE);

   switch (event->keyval) {
   case GDK_KEY_Return:
   case GDK_KEY_KP_Enter:
      /* the size typed in is taken, and the keys go to the window again
         (Shift+R, Ctrl+R to load the thumbnails in that size) */
      gtk_spin_button_update (GTK_SPIN_BUTTON (widget));
      gtk_window_set_focus (GTK_WINDOW (tw), NULL);
      return TRUE;
   case GDK_KEY_Escape:
      gtk_window_set_focus (GTK_WINDOW (tw), NULL);
      return TRUE;
   }

   /* the other keys to the entry: a size can be typed in */
   return FALSE;
}


static void
cb_stop_button (GtkWidget *widget, GimvThumbWin *tw)
{
   g_return_if_fail (tw);

   /*
   for (i = 0; i < tw->pagenum; i++) {
      tv = gimv_thumb_win_find_thumbtable (tw, i);

      if (tv && tv->thumb_window == tw && tv->progress) {
         tv->progress->status = STOP;
      }
   }
   */

   files_loader_stop ();

   /* "Update All Thumbnails" goes on in the background: stopped too */
   {
      GList *node;
      for (node = gimv_thumb_view_get_list (); node; node = g_list_next (node)) {
         GimvThumbView *tv = node->data;
         if (GIMV_IS_THUMB_VIEW (tv) && tv->tw == tw)
            gimv_thumb_view_recreate_stop (tv);
      }
   }
}


static void
cb_prefs_button (GtkWidget *widget, GimvThumbWin *tw)
{
   gimv_prefs_win_open_idle ("/Thumbnail Window", GTK_WINDOW (tw));
}


static void
cb_quit_button (GtkWidget *widget, GimvThumbWin *tw)
{
   gimv_quit ();
}


static void
cb_display_mode_menu (GtkWidget *widget, GimvThumbWin *tw)
{
   GimvThumbView *tv;
   gint summary_mode;

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (!tv) return;

   summary_mode = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (widget), "num"));
   tw->thumbview_summary_mode = gimv_thumb_view_num_to_label (summary_mode);

   g_signal_handlers_block_by_func (G_OBJECT (widget),
                                     G_CALLBACK (cb_display_mode_menu),
                                     tw);

   gimv_thumb_view_change_summary_mode (
      tv, gimv_thumb_view_num_to_label (summary_mode));
   gimv_option_menu_set_history (GTK_WIDGET (tw->summary_mode_menu), summary_mode);

   g_signal_handlers_unblock_by_func (G_OBJECT (widget),
                                       G_CALLBACK(cb_display_mode_menu),
                                       tw);
}



/******************************************************************************
 *
 *   other collback functions for thumbnail window.
 *
 ******************************************************************************/
/* GTK4: the page number shown in the status bar must follow reordering
   (tabs can be moved with the Tab menu and by dragging them) */
static void
cb_thumb_notebook_page_reordered (GtkNotebook *notebook, GtkWidget *page,
                                  guint pagenum, GimvThumbWin *tw)
{
   gint current;

   g_return_if_fail (notebook && tw);
   if (!g_list_find (ThumbWinList, tw)) return;

   current = gtk_notebook_get_current_page (notebook);
   if (current >= 0)
      gimv_thumb_win_set_statusbar_page_info (tw, current);
}


/* GtkNotebook moves the focus into the page it switches to when the tabs
   had it (a click on a tab), and a list (the detail view) given the focus
   that way scrolls to its focused row, the first one unless a row was
   focused by a key: the view went to the top at every switch.  Back to
   where it was. */
static void
restore_switch_scroll (GimvThumbView *tv)
{
   gdouble *value = g_object_get_data (G_OBJECT (tv), "gimv-switch-scroll");
   GtkAdjustment *vadj;

   if (!value || !GTK_IS_SCROLLED_WINDOW (tv->container)) return;
   vadj = gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (tv->container));
   /* set again even when the value is the same: a list hidden behind
      another page may show its top while its adjustment keeps the value
      (the list view lays itself out again when it is shown) */
   if (gtk_adjustment_get_value (vadj) == *value && *value > 0)
      gtk_adjustment_set_value (vadj, *value - 1);
   gtk_adjustment_set_value (vadj, *value);
}


static void
cb_switch_cursor_after_paint (GdkFrameClock *clock, GimvThumbView *tv)
{
   g_signal_handlers_disconnect_by_func (clock, cb_switch_cursor_after_paint, tv);
   /* tv is still referenced by the closure until here: g_list_find before */
   if (!g_list_find (gimv_thumb_view_get_list (), tv)) return;
   gimv_thumb_view_set_cursor_in_view
      (tv, g_object_get_data (G_OBJECT (tv), "gimv-switch-cursor"));
}


static gboolean
idle_restore_switch_scroll (gpointer data)
{
   GimvThumbView *tv = data;

   if (g_list_find (gimv_thumb_view_get_list (), tv)) {
      GtkRoot *root = gtk_widget_get_root (tv->container);
      GtkWidget *focus = root ? gtk_root_get_focus (root) : NULL;

      restore_switch_scroll (tv);
      g_object_set_data (G_OBJECT (tv), "gimv-switch-scroll", NULL);

      /* the focus went into the list, on its first row: the cursor where
         it was if it is in view, on the first row in view otherwise.  What
         is in view is known after the list is laid out at the place set
         back: after the next frame. */
      if (focus && gtk_widget_is_ancestor (focus, tv->container)) {
         GdkFrameClock *clock = gtk_widget_get_frame_clock (tv->container);
         if (clock) {
            g_signal_connect_data (clock, "after-paint",
                                   G_CALLBACK (cb_switch_cursor_after_paint),
                                   g_object_ref (tv),
                                   (GClosureNotify) (void (*) (void)) g_object_unref, 0);
            gtk_widget_queue_draw (tv->container);
         }
      }
   }
   return G_SOURCE_REMOVE;
}


static void
cb_thumb_notebook_switch_page_after (GtkNotebook *notebook, GtkWidget *page,
                                     gint pagenum, GimvThumbWin *tw)
{
   GimvThumbView *tv;

   if (!g_list_find (ThumbWinList, tw)) return;
   thumb_tabs_update (notebook);
   tv = gimv_thumb_win_find_thumbtable (tw, pagenum);
   /* the sort menu shows the sort of the tab */
   sort_menu_show_tab (tw, tv);
   if (!tv || !g_object_get_data (G_OBJECT (tv), "gimv-switch-scroll")) return;

   restore_switch_scroll (tv);
   /* the list scrolls at its next layout too */
   g_idle_add_full (G_PRIORITY_LOW, idle_restore_switch_scroll,
                    g_object_ref (tv), g_object_unref);
}


static void
cb_thumb_notebook_switch_page (GtkNotebook *notebook, GtkWidget *page,
                               gint pagenum, GimvThumbWin *tw)
{
   GimvThumbView *tv = NULL;
   gint summary_mode
      = gimv_thumb_view_label_to_num (GIMV_THUMB_VIEW_DEFAULT_SUMMARY_MODE);
   GList *node;

   g_return_if_fail (notebook && tw);
   node = g_list_find (ThumbWinList, tw);
   if (!node) return;

   /* the cursor of the page left, to put it back when it is switched to
      again (see the _after () handler) */
   {
      gint cur = gtk_notebook_get_current_page (notebook);
      GimvThumbView *old = cur >= 0 && cur != pagenum
         ? gimv_thumb_win_find_thumbtable (tw, cur) : NULL;
      GimvThumb *focus = old ? gimv_thumb_view_get_focus (old) : NULL;

      if (old)
         g_object_set_data_full (G_OBJECT (old), "gimv-switch-cursor",
                                 focus && focus->info
                                 ? g_strdup (gimv_image_info_get_path (focus->info))
                                 : NULL,
                                 g_free);

      /* where its list was, taken as it is left: a page hidden behind
         another (an archive opened from it, then closed) may come back
         scrolled to the top (see the _after () handler) */
      if (old && GTK_IS_SCROLLED_WINDOW (old->container)) {
         GtkAdjustment *vadj
            = gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (old->container));
               g_object_set_data_full (G_OBJECT (old), "gimv-switch-scroll",
                                 g_memdup2 ((gdouble[]) { gtk_adjustment_get_value (vadj) },
                                            sizeof (gdouble)),
                                 g_free);
      }
   }

   tv = gimv_thumb_win_find_thumbtable (tw, pagenum);

   if (files_loader_query_loading ()) {
      gimv_thumb_win_set_sensitive (tw, GIMV_THUMB_WIN_STATUS_LOADING);
      /*
      if (tv && tv->progress)
         tw->status = THUMB_WIN_STATUS_LOADING;
      else
         tw->status = THUMB_WIN_STATUS_LOADING_BG;
      */
   }

   gimv_thumb_win_set_statusbar_page_info (tw, pagenum);

   if (tv) {
      location_entry_set_text (tw, tv, NULL);

      gtk_spin_button_set_value (GTK_SPIN_BUTTON (tw->button.size_spin),
                                 tv->thumb_size);
      gimv_option_menu_set_history (GTK_WIDGET (tw->summary_mode_menu), gimv_thumb_view_label_to_num (tv->summary_mode));
      summary_mode = gimv_thumb_view_label_to_num (tv->summary_mode);

      if (tw->status == GIMV_THUMB_WIN_STATUS_LOADING
          || tw->status == GIMV_THUMB_WIN_STATUS_LOADING_BG
          || files_loader_query_loading ())
         {
            if (tv->progress)
               gimv_thumb_win_set_sensitive (tw, GIMV_THUMB_WIN_STATUS_LOADING);
            else
               gimv_thumb_win_set_sensitive (tw, GIMV_THUMB_WIN_STATUS_LOADING_BG);
         }

      if (tw->show_dirview) {
         const gchar *path;

         path = gimv_thumb_view_get_path (tv);
         if (path && isdir (path)) {
            dirview_change_dir (tw->dv, path);
         } else if (path && isfile (path)) {
            gchar *dirname = g_path_get_dirname (path);
            dirview_change_dir (tw->dv, dirname);
            g_free(dirname);
         }
      }

   } else {   /* if empty page */
      if (tw->location_entry)
         gimv_thumb_win_location_entry_set_text (tw, g_getenv("HOME"));

      if (tw->button.size_spin)
         gtk_spin_button_set_value (GTK_SPIN_BUTTON (tw->button.size_spin),
                                    conf.thumbwin_thumb_size);
      if (tw->summary_mode_menu) {
         summary_mode = gimv_thumb_view_label_to_num (tw->thumbview_summary_mode);
         if (summary_mode < 0)
            summary_mode
               = gimv_thumb_view_label_to_num (
                     GIMV_THUMB_VIEW_DEFAULT_SUMMARY_MODE);
         gimv_option_menu_set_history (GTK_WIDGET (tw->summary_mode_menu), summary_mode);
      }

      if (tw->status == GIMV_THUMB_WIN_STATUS_LOADING
          || tw->status == GIMV_THUMB_WIN_STATUS_LOADING_BG)
         {
            gimv_thumb_win_set_sensitive (tw, GIMV_THUMB_WIN_STATUS_LOADING_BG);
         }
   }

   tw->thumbview_summary_mode = gimv_thumb_view_num_to_label (summary_mode);
}


static void
cb_tab_close_button_clicked (GtkWidget *button, GimvThumbWin *tw)
{
   GtkWidget *container;
   gint num;

   container = g_object_get_data (G_OBJECT (button), "page-container");
   num = gtk_notebook_page_num (GTK_NOTEBOOK (tw->notebook), container);

   gimv_thumb_win_close_tab (tw, num);
   gimv_thumb_win_set_statusbar_page_info (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
}


static void
cb_com_drag_begin (GtkWidget *widget,
                   GimvDragContext *context,
                   gpointer data)
{
   GimvIcon *icon;

   icon = gimv_icon_stock_get_icon ("paper");
   if (icon && icon->pixmap)
      gimv_drag_set_icon_texture (context, icon->pixmap, 0, 0);
}


/*
 *  GTK4: GtkNotebook switches to the tab under the pointer while something
 *  is dragged over it, so the current page at drop time is not the dragged
 *  one any more.  Remember the page the drag started from.
 */
#define DRAG_SRC_PAGE_KEY "gimv-drag-src-page"

static void
cb_notebook_drag_begin (GtkWidget *widget,
                        GimvDragContext *context,
                        gpointer data)
{
   GtkNotebook *notebook = GTK_NOTEBOOK (widget);
   gint page = gtk_notebook_get_current_page (notebook);

   g_object_set_data (G_OBJECT (widget), DRAG_SRC_PAGE_KEY,
                      page >= 0 ? gtk_notebook_get_nth_page (notebook, page) : NULL);

   cb_com_drag_begin (widget, context, data);
}


static GtkWidget *
notebook_drag_src_page (GtkNotebook *notebook)
{
   GtkWidget *page = g_object_get_data (G_OBJECT (notebook), DRAG_SRC_PAGE_KEY);
   gint current;

   if (page && gtk_notebook_page_num (notebook, page) >= 0)
      return page;

   current = gtk_notebook_get_current_page (notebook);
   return current >= 0 ? gtk_notebook_get_nth_page (notebook, current) : NULL;
}


static void
cb_com_drag_data_get (GtkWidget *widget,
                      GimvDragContext *context,
                      GimvSelectionData *seldata,
                      guint info,
                      guint time,
                      gpointer data)
{
   switch (info) {
   case TARGET_GIMV_TAB:
   case TARGET_GIMV_COMPONENT:
      gimv_selection_data_set(seldata, seldata->target,
                             8, (const guchar *) "dummy", strlen("dummy"));
      break;
   }
}


typedef struct SwapCom_Tag
{
   GimvThumbWin *tw;
   gint src;
   gint dest;
} SwapCom;


static gint
idle_gimv_thumb_win_swap_component (gpointer data)
{
   SwapCom *swap = data;
   gimv_thumb_win_swap_component (swap->tw, swap->src, swap->dest);
   return FALSE;
}


static void
cb_notebook_drag_data_received (GtkWidget *widget,
                                GimvDragContext *context,
                                gint x, gint y,
                                GimvSelectionData *seldata,
                                guint info,
                                guint time,
                                gpointer data)
{
   GimvThumbWin *tw = data;
   GimvThumbView *tv;
   GtkWidget *src_widget;
   GList *list;
   gpointer p;
   gint src, dest;

   switch (info) {
   case TARGET_URI_LIST:
      list = dnd_get_file_list ((const gchar *) seldata->data, seldata->length);
      open_images_dirs (list, tw, LOAD_CACHE, FALSE);
      g_list_foreach (list, (GFunc) g_free, NULL);
      g_list_free (list);
      break;

   case TARGET_GIMV_TAB:
      src_widget = gimv_drag_get_source_widget (context);
      if (src_widget && GTK_IS_NOTEBOOK (src_widget)) {
         GimvThumbWin *tw_src, *tw_dest = tw;

         tw_src = g_object_get_data (G_OBJECT (src_widget), "thumbwin");
         if (!tw_src) return;

         /* if deferent window, detach tab */
         if (tw_src != tw_dest) {
            tv = gimv_thumb_win_find_thumbtable (tw_src, GIMV_THUMB_WIN_CURRENT_PAGE);
            if (!tv) return;

            gimv_thumb_win_detach_tab (tw_dest, tw_src, tv);
         }
      }
      break;

   case TARGET_GIMV_COMPONENT:
      src_widget = gimv_drag_get_source_widget (context);
      if (!src_widget) return;
      if (gtk_widget_get_root (src_widget)
          != gtk_widget_get_root (widget))
         {
            return;
         }

      p = g_object_get_data (G_OBJECT (src_widget), "gimv-component");
      src = GPOINTER_TO_INT (p);
      if (!src) return;

      p = g_object_get_data (G_OBJECT (widget), "gimv-component");
      dest = GPOINTER_TO_INT (p);
      if (!dest) return;

      /* to avoid gtk's bug, exec redraw after exit this callback function */
      {
         SwapCom *swap = g_new0 (SwapCom, 1);
         swap->tw = tw;
         swap->src = src;
         swap->dest = dest;
         g_idle_add_full (GDK_PRIORITY_REDRAW,
                          idle_gimv_thumb_win_swap_component, swap,
                          (GDestroyNotify) g_free);
      }

      break;
   }
}


static void
cb_tab_drag_data_received (GtkWidget *widget,
                           GimvDragContext *context,
                           gint x, gint y,
                           GimvSelectionData *seldata,
                           guint info,
                           guint time,
                           gpointer data)
{
   GimvThumbWin *tw = data;
   GimvThumbView *tv;
   GtkWidget *page_container;
   GtkWidget *src_widget;
   gint pagenum;
   gpointer p;
   gint src, dest;

   g_return_if_fail (widget && tw);

   page_container = g_object_get_data (G_OBJECT (widget), "page-container");
   if (!page_container) return;

   switch (info) {
   case TARGET_URI_LIST:
      pagenum = gtk_notebook_page_num (GTK_NOTEBOOK (tw->notebook),
                                       page_container);

      tv = gimv_thumb_win_find_thumbtable (tw, pagenum);
      if (!tv) return;

      gimv_thumb_view_drag_data_received_cb (widget, context, x, y,
                                             seldata, info, time, tv);
      break;

   case TARGET_GIMV_TAB:
      src_widget = gimv_drag_get_source_widget (context);
      if (src_widget && GTK_IS_NOTEBOOK (src_widget)) {
         GtkNotebook *notebook = GTK_NOTEBOOK (src_widget);
         GtkWidget *src_page, *newtab;
         GimvThumbWin *tw_src, *tw_dest = tw;
         gint src_pagenum, dest_pagenum;

         tw_src = g_object_get_data (G_OBJECT (src_widget), "thumbwin");
         if (!tw_src) return;

         dest_pagenum = gtk_notebook_page_num (GTK_NOTEBOOK (tw_dest->notebook),
                                               page_container);

         /* if same window, reorder pages */
         if (tw_src == tw_dest) {
            src_page = notebook_drag_src_page (notebook);
            if (!src_page) return;
            src_pagenum = gtk_notebook_page_num (notebook, src_page);
            if (src_pagenum < 0) return;

            gtk_notebook_reorder_child (notebook, src_page, dest_pagenum);
            gtk_notebook_set_current_page (notebook, dest_pagenum);

            /* if deferent window, detach tab */
         } else {
            tv = gimv_thumb_win_find_thumbtable (tw_src, GIMV_THUMB_WIN_CURRENT_PAGE);
            if (!tv) return;

            if (dest_pagenum < 0) return;

            newtab = gimv_thumb_win_detach_tab (tw_dest, tw_src, tv);
            gtk_notebook_reorder_child (GTK_NOTEBOOK (tw_dest->notebook),
                                        newtab, dest_pagenum);	    
         }
      }
      break;

   case TARGET_GIMV_COMPONENT:
      src_widget = gimv_drag_get_source_widget (context);
      if (!src_widget) return;
      if (gtk_widget_get_root (src_widget)
          != gtk_widget_get_root (widget))
         {
            return;
         }

      p = g_object_get_data (G_OBJECT (src_widget), "gimv-component");
      src = GPOINTER_TO_INT (p);
      if (!src) return;

      p = g_object_get_data (G_OBJECT (widget), "gimv-component");
      dest = GPOINTER_TO_INT (p);
      if (!dest) return;

      {
         SwapCom *swap = g_new0 (SwapCom, 1);
         swap->tw = tw;
         swap->src = src;
         swap->dest = dest;
         g_idle_add_full (GDK_PRIORITY_REDRAW,
                          idle_gimv_thumb_win_swap_component, swap,
                          (GDestroyNotify) g_free);
      }

      break;
   }
}


static void
cb_com_swap_drag_data_received (GtkWidget *widget,
                                GimvDragContext *context,
                                gint x, gint y,
                                GimvSelectionData *seldata,
                                guint info,
                                guint time,
                                gpointer data)
{
   GimvThumbWin *tw = data;
   GtkWidget *src_widget;
   gpointer p;
   gint src, dest;

   switch (info) {
   case TARGET_GIMV_COMPONENT:
      src_widget = gimv_drag_get_source_widget (context);
      if (!src_widget) return;
      if (gtk_widget_get_root (src_widget)
          != gtk_widget_get_root (widget))
         {
            return;
         }

      p = g_object_get_data (G_OBJECT (src_widget), "gimv-component");
      src = GPOINTER_TO_INT (p);
      if (!src) return;

      p = g_object_get_data (G_OBJECT (widget), "gimv-component");
      dest = GPOINTER_TO_INT (p);
      if (!dest) return;

      {
         SwapCom *swap = g_new0 (SwapCom, 1);
         swap->tw = tw;
         swap->src = src;
         swap->dest = dest;
         g_idle_add_full (GDK_PRIORITY_REDRAW,
                          idle_gimv_thumb_win_swap_component, swap,
                          (GDestroyNotify) g_free);
      }

      break;

   default:
      break;
   }
}


void
gimv_thumb_win_remove_key_accel (GimvThumbWin *tw)
{
   g_return_if_fail (GIMV_IS_THUMB_WIN (tw));
   if (!tw->priv) return;

   tw->priv->key_accel_removed = TRUE;
   update_shortcut_state (tw);
}


void
gimv_thumb_win_reset_key_accel (GimvThumbWin *tw)
{
   g_return_if_fail (GIMV_IS_THUMB_WIN (tw));
   if (!tw->priv) return;

   tw->priv->key_accel_removed = FALSE;
   update_shortcut_state (tw);
}


static gboolean
cb_focus_in (GtkWidget *widget, gpointer event, GimvThumbWin *tw)
{
   gimv_thumb_win_remove_key_accel (tw);
   return FALSE;
}


static gboolean
cb_focus_out (GtkWidget *widget, gpointer event, GimvThumbWin *tw)
{
   gimv_thumb_win_reset_key_accel (tw);
   return FALSE;
}



/******************************************************************************
 *
 *   Utility.
 *
 ******************************************************************************/
GList *
gimv_thumb_win_get_list (void)
{
   return ThumbWinList;
}


GimvThumbView *
gimv_thumb_win_find_thumbtable (GimvThumbWin *tw, gint pagenum)
{
   GimvThumbView *tv;
   GtkWidget *tab;
   GList *node;
   gint i, num;

   g_return_val_if_fail (tw, NULL);
   node = g_list_find (ThumbWinList, tw);
   if (!node) return NULL;

   if (pagenum == GIMV_THUMB_WIN_CURRENT_PAGE)
      pagenum = gtk_notebook_get_current_page (GTK_NOTEBOOK(tw->notebook));
   tab = gtk_notebook_get_nth_page (GTK_NOTEBOOK(tw->notebook), pagenum);
   node = gimv_thumb_view_get_list();
   num = g_list_length (gimv_thumb_view_get_list());
   for (i = 0; i < num; i++) {
      tv = node->data;
      if (tv->container == tab) {
         return tv;
      }
      node = g_list_next (node);
   }
   return NULL;
}


void
gimv_thumb_win_set_statusbar_page_info (GimvThumbWin *tw, gint pagenum)
{
   GimvThumbView *tv;
   gint page, tv_filenum;
   gulong tv_filesize;
   gchar buf[BUF_SIZE];
   gfloat progress = 0.0;
   GList *node;
   gboolean update_statusbar1 = FALSE;

   g_return_if_fail (tw);
   node = g_list_find (ThumbWinList, tw);
   if (!node) return;

   if (pagenum == GIMV_THUMB_WIN_CURRENT_PAGE)
      page = gtk_notebook_get_current_page (GTK_NOTEBOOK(tw->notebook));
   else
      page = pagenum;

   tv = gimv_thumb_win_find_thumbtable (tw, page);

   if (!tv) {
      gtk_progress_bar_set_show_text (GTK_PROGRESS_BAR (tw->progressbar), FALSE);
      g_snprintf (buf, BUF_SIZE, _("Empty"));
      tv_filenum = 0;
      tv_filesize = 0;
      progress = 0.0;
   } else if (tv->progress){
      if (conf.thumbwin_show_progress_detail) {
         gtk_progress_bar_set_show_text (GTK_PROGRESS_BAR (tw->progressbar), TRUE);
         g_snprintf (buf, BUF_SIZE, _("%'d/%'d files"),
                     tv->progress->pos, tv->progress->num);

         gtk_progress_bar_set_text (GTK_PROGRESS_BAR (tw->progressbar), buf);
         if (tv->progress->now_file) {
            gchar *tmpstr;

            tmpstr = charset_to_internal (tv->progress->now_file,
                                          conf.charset_filename,
                                          conf.charset_auto_detect_fn,
                                          conf.charset_filename_mode);
            g_snprintf (buf, BUF_SIZE, "%s", tmpstr);
            g_free (tmpstr);
            update_statusbar1 = TRUE;
         } else {
            gtk_progress_bar_set_show_text (GTK_PROGRESS_BAR (tw->progressbar), FALSE);
         }
      }
      progress = (gfloat) tv->progress->pos / (gfloat) tv->progress->num;
      tv_filenum = tv->filenum;
      tv_filesize = tv->filesize;
   } else {
      const gchar *real_path;

      gtk_progress_bar_set_show_text (GTK_PROGRESS_BAR (tw->progressbar), FALSE);
      tv_filenum = tv->filenum;
      tv_filesize = tv->filesize;

      real_path = gimv_thumb_view_get_path (tv);
      if (real_path) {
         const gchar *format_str = NULL;
         gchar *path, *tmpstr;

         if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR)
            format_str = _("Dir View: %s");
         else if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE)
            format_str = _("Archive View: %s");

         if (format_str) {
            path = fileutil_home2tilde (real_path);
            tmpstr = charset_to_internal (path,
                                          conf.charset_filename,
                                          conf.charset_auto_detect_fn,
                                          conf.charset_filename_mode);

            g_snprintf (buf, BUF_SIZE, format_str, tmpstr);

            g_free (tmpstr);
            g_free (path);
         }
      } else {
         g_snprintf (buf, BUF_SIZE, _("Collection View"));
      }

      progress = 0.0;
      update_statusbar1 = TRUE;
   }

   if ((!tv || !tv->progress) && tw->status == GIMV_THUMB_WIN_STATUS_LOADING_BG) {
      gtk_progress_bar_set_show_text (GTK_PROGRESS_BAR (tw->progressbar), TRUE);
      gtk_progress_bar_set_text (GTK_PROGRESS_BAR (tw->progressbar),
                                     _("Loading in another tab..."));
   }

   /* update status bar */
   if (update_statusbar1) {
      gimv_statusbar_set_text (tw->status_bar1, buf);
   }
   (void) tv_filenum;
   (void) tv_filesize;
   /* update progress bar */
   gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR(tw->progressbar), progress);

   /* like the rest of the status bar, for the page given (on "switch-page"
      it is not the current page yet) */
   gimv_thumb_win_show_file_path (tw, tv);
}


#define STATUS_FILE_PATH 2   /* context of the status bar: the file path */

/*
 * The status bar is about the file in hand (2026-11, with the user):
 * at the left the path of the focused file (over the place shown: the
 * folder, or "Collection View" for the dates and tags of the index, whose
 * files come from many folders); next to it which one it is of the tab
 * and its size ("12 / 33  5.6 MB"), or the files selected and their size
 * ("5 selected  812 kB"), or the number of files when none is focused.
 * (Before: the tab of the tabs, and the files and kB of the tab and of the
 * whole window.)
 */
static void
show_file_info (GimvThumbWin *tw, GimvThumbView *tv, GimvThumb *focus)
{
   GList *node;
   guint n = 0, n_sel = 0, pos = 0;
   guint64 sel_size = 0;
   GimvThumb *one = NULL;
   gchar *text = NULL, *size;

   gimv_statusbar_pop (tw->status_bar2, 1);
   if (!tv) return;

   for (node = tv->thumblist; node; node = g_list_next (node)) {
      GimvThumb *t = node->data;
      n++;
      if (t == focus) pos = n;
      if (GIMV_IS_THUMB (t) && t->selected) {
         n_sel++;
         one = t;
         if (t->info) sel_size += t->info->st.st_size;
      }
   }
   if (n_sel >= 2) {
      size = g_format_size (sel_size);
      text = g_strdup_printf (_("%'u selected  %s"), n_sel, size);
      g_free (size);
   } else {
      GimvThumb *t = pos ? focus : one;
      if (t && !pos) pos = (guint) gimv_thumb_view_get_thumb_index (tv, t) + 1;
      if (t && t->info && pos) {
         size = g_format_size (t->info->st.st_size);
         text = g_strdup_printf (_("%'u / %'u  %s"), pos, n, size);
         g_free (size);
      } else if (n) {
         text = g_strdup_printf (ngettext ("%'u file", "%'u files", n), n);
      }
   }
   if (text)
      gimv_statusbar_push (tw->status_bar2, 1, text);
   g_free (text);
}


/* a note in the place of the path of the file in focus, till that is
   shown again (another file or tab) */
void
gimv_thumb_win_show_note (GimvThumbWin *tw, const gchar *text)
{
   g_return_if_fail (tw);
   gimv_statusbar_push (tw->status_bar1, STATUS_FILE_PATH, text);
}


void
gimv_thumb_win_show_file_path (GimvThumbWin *tw, GimvThumbView *tv)
{
   GimvThumb *thumb;
   const gchar *path;
   gchar *tilde, *text;

   g_return_if_fail (tw);
   gimv_statusbar_pop (tw->status_bar1, STATUS_FILE_PATH);
   if (!tv || tv->progress) {
      gimv_statusbar_pop (tw->status_bar2, 1);
      return;
   }

   thumb = gimv_thumb_view_get_focus (tv);
   if (!GIMV_IS_THUMB (thumb)) thumb = NULL;
   show_file_info (tw, tv, thumb);
   if (!thumb || !thumb->info) return;
   path = gimv_image_info_get_path (thumb->info);
   if (!path || !*path) return;

   tilde = fileutil_home2tilde (path);
   text = charset_to_internal (tilde, conf.charset_filename,
                               conf.charset_auto_detect_fn,
                               conf.charset_filename_mode);
   /* a name not in UTF-8: how it was read (the first line of the note) */
   {
      gchar *note = NULL, *nl;
      gimv_image_info_get_name_note (thumb->info, &note);
      if (note) {
         gchar *t;
         if ((nl = strchr (note, '\n'))) *nl = '\0';
         t = g_strconcat (text, "    \u26a0 ", note, NULL);
         g_free (text);
         text = t;
         g_free (note);
      }
   }
   gimv_statusbar_push (tw->status_bar1, STATUS_FILE_PATH, text);
   g_free (text);
   g_free (tilde);
}


void
gimv_thumb_win_loading_update_progress (GimvThumbWin *tw, gint pagenum)
{
   GimvThumbView *tv;
   gint page;
   gchar buf[BUF_SIZE], *tmpstr;
   gfloat progress = 0.0;
   GList *node;

   g_return_if_fail (tw);
   node = g_list_find (ThumbWinList, tw);
   if (!node) return;

   if (pagenum == GIMV_THUMB_WIN_CURRENT_PAGE)
      page = gtk_notebook_get_current_page (GTK_NOTEBOOK(tw->notebook));
   else
      page = pagenum;

   tv = gimv_thumb_win_find_thumbtable (tw, page);
   if (!tv) return;
   if (!tv->progress) return;

   if (conf.thumbwin_show_progress_detail) {
      gtk_progress_bar_set_show_text (GTK_PROGRESS_BAR (tw->progressbar), TRUE);
      g_snprintf (buf, BUF_SIZE, _("%'d/%'d files"),
                  tv->progress->pos, tv->progress->num);
      gtk_progress_bar_set_text (GTK_PROGRESS_BAR (tw->progressbar), buf);
      tmpstr = charset_to_internal (tv->progress->now_file,
                                    conf.charset_filename,
                                    conf.charset_auto_detect_fn,
                                    conf.charset_filename_mode);
      g_snprintf (buf, BUF_SIZE, "%s", tmpstr);
      g_free (tmpstr);
      gimv_statusbar_set_text (tw->status_bar1, buf);
   }
   progress = (gfloat) tv->progress->pos / (gfloat) tv->progress->num;

   /* update progress bar */
   gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR(tw->progressbar), progress);
}


#define SET_SENSITIVE_WIDGETS_NUM 23

void
gimv_thumb_win_set_sensitive (GimvThumbWin *tw, GimvThumbwinStatus status)
{
   gboolean gimv_thumb_win_status [][SET_SENSITIVE_WIDGETS_NUM] =
      {
         /* status: normal */
         {TRUE,  TRUE,  TRUE,  TRUE,  TRUE,  TRUE,  TRUE,  TRUE,  TRUE,  TRUE,
          TRUE,  TRUE,  TRUE,  TRUE,  TRUE,  TRUE,  TRUE,  TRUE,  FALSE, FALSE,
          TRUE,  TRUE,  TRUE},
         /* status: loading */
         {TRUE,  FALSE, FALSE, TRUE,  FALSE, FALSE, FALSE, FALSE, FALSE, FALSE,
          FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, TRUE,  TRUE,
          FALSE, FALSE, FALSE},
         /* status: loading on BG */
         {TRUE,  FALSE, FALSE, TRUE,  FALSE, FALSE, FALSE, FALSE, FALSE, FALSE,
          FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, TRUE,  TRUE,
          FALSE, FALSE, TRUE},
         /* status: checking duplicate images */
         {TRUE,  FALSE, FALSE, TRUE,  FALSE, FALSE, FALSE, FALSE, FALSE, FALSE,
          FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, TRUE,
          FALSE, FALSE, TRUE},
         /* status: take all sensitive */
         {FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE,
          FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE,
          FALSE, FALSE, FALSE},
      };
   GimvMenuItem *items[SET_SENSITIVE_WIDGETS_NUM];
   GtkWidget *widget[SET_SENSITIVE_WIDGETS_NUM];
   guint i, num, summary_mode_menu_num;

   num = sizeof (gimv_thumb_win_status) / sizeof (gimv_thumb_win_status[0]);
   if (status > num - 1 || status < 0)
      status = 0;

   /*
    *  GTK4: menu items aren't widgets any more.  Entries of "items" are menu
    *  items, entries of "widget" are widgets (only one of them is set).
    */
   for (i = 0; i < SET_SENSITIVE_WIDGETS_NUM; i++) {
      items[i]  = NULL;
      widget[i] = NULL;
   }

   widget[0] = tw->menubar;
   /* 1: File menu, 2: Edit menu, 3: View menu (see below) */
   items[4] = tw->menuitem.sort_name;
   items[5] = tw->menuitem.sort_access;
   items[6] = tw->menuitem.sort_time;
   items[7] = tw->menuitem.sort_change;
   items[8] = tw->menuitem.sort_size;
   items[9] = tw->menuitem.sort_type;

   items[10] = tw->menuitem.sort_width;
   items[11] = tw->menuitem.sort_height;
   items[12] = tw->menuitem.sort_area;
   items[13] = tw->menuitem.sort_rev;
   items[14] = tw->menuitem.sort_case;
   items[15] = tw->menuitem.sort_dir;
   widget[16] = tw->button.fileopen;
   widget[17] = tw->button.refresh;
   widget[18] = tw->button.skip;
   widget[19] = tw->button.stop;

   widget[20] = tw->button.prefs;
   widget[21] = tw->button.quit;

   summary_mode_menu_num = 22;
   widget[summary_mode_menu_num] = tw->summary_mode_menu;

   for (i = 0; i < SET_SENSITIVE_WIDGETS_NUM; i++) {
      if (widget[i])
         gtk_widget_set_sensitive (widget[i], gimv_thumb_win_status[status][i]);
      else if (items[i])
         gimv_menu_item_set_sensitive (items[i], gimv_thumb_win_status[status][i]);
   }
   /* as the other sort items */
   if (tw->menuitem.sort_date)
      gimv_menu_item_set_sensitive (tw->menuitem.sort_date, gimv_thumb_win_status[status][12]);
   if (tw->menuitem.sort_bookmark)
      gimv_menu_item_set_sensitive (tw->menuitem.sort_bookmark, gimv_thumb_win_status[status][12]);
   if (tw->menuitem.sort_num)
      gimv_menu_item_set_sensitive (tw->menuitem.sort_num, gimv_thumb_win_status[status][15]);

   /*
    *  GTK2 made the File/Edit/View menus insensitive, which also disabled
    *  the accelerators of their items.  With GMenuModel based menus the
    *  items (actions) themselves have to be switched.
    */
   menu_entries_set_sensitive (tw->menubar, gimv_thumb_win_menu_items,
                               "/_File/", gimv_thumb_win_status[status][1]);
   menu_entries_set_sensitive (tw->menubar, gimv_thumb_win_menu_items,
                               "/_Edit/", gimv_thumb_win_status[status][2]);
   menu_entries_set_sensitive (tw->view_menu, gimv_thumb_win_view_items,
                               NULL, gimv_thumb_win_status[status][3]);
   menu_items_set_sensitive (tw->comp_menu, gimv_thumb_win_status[status][3]);
   /* the items of the sort sub menu are handled above (4 - 15) */

   /* an insensitive menu bar disabled all its accelerators in GTK2 */
   if (tw->priv) {
      tw->priv->file_menu_sensitive = gimv_thumb_win_status[status][1];
      tw->priv->edit_menu_sensitive = gimv_thumb_win_status[status][2];
      tw->priv->menubar_sensitive = gimv_thumb_win_status[status][0];
      update_shortcut_state (tw);
   }

   /*
    *  GTK2 set the sensitivity of the option menu items here, a GtkDropDown
    *  can't disable single items (and the whole widget is handled above).
    */

   tw->status = status;
}

#undef SET_SENSITIVE_WIDGETS_NUM


/* the text of a tab for its title without "Show full path": a folder or an
   archive (a path) by its own name, other titles (a collection) as they are */
static gchar *
tab_title_shown (const gchar *title)
{
   gsize len;
   const gchar *p;

   if (!title) return g_strdup ("");
   if (!(title[0] == '/' || (title[0] == '~' && (title[1] == '/' || !title[1]))))
      return g_strdup (title);
   len = strlen (title);
   while (len > 1 && title[len - 1] == '/') len--;
   if (len == 1) return g_strndup (title, 1);            /* "/" or "~" */
   for (p = title + len - 1; p > title && p[-1] != '/'; p--);
   return g_strndup (p, title + len - p);
}


/* the width of text in chars of the label (a wide char is 2) */
static gint
tab_text_width (const gchar *text)
{
   gint w = 0;
   for (; text && *text; text = g_utf8_next_char (text))
      w += g_unichar_iswide (g_utf8_get_char (text)) ? 2 : 1;
   return w;
}


/* the tabs of the thumbnails in a narrow place: the current tab keeps a
   width its name can be read in, the others a few chars (a tab's
   least width was "…" only, all of them were "…"); the close button only
   on the current tab; and it is lighter (see gimv.css) */
#define TAB_CURRENT_CHARS 16
#define TAB_OTHER_CHARS    5

static void
thumb_tabs_update (GtkNotebook *notebook)
{
   gint i, n = gtk_notebook_get_n_pages (notebook);
   gint cur = gtk_notebook_get_current_page (notebook);

   for (i = 0; i < n; i++) {
      GtkWidget *page = gtk_notebook_get_nth_page (notebook, i);
      GtkWidget *label = g_object_get_data (G_OBJECT (page), "tab-label");
      GtkWidget *button;
      gint w;

      if (!label) continue;
      w = tab_text_width (gtk_label_get_text (GTK_LABEL (label)));
      gtk_label_set_width_chars (GTK_LABEL (label),
                                 MIN (w, i == cur ? TAB_CURRENT_CHARS
                                                  : TAB_OTHER_CHARS));
      button = g_object_get_data (G_OBJECT (label), "close-button");
      if (button)
         gtk_widget_set_visible (button,
                                 conf.thumbwin_show_tab_close && i == cur);
   }
}


/* the middle button on a tab closes it (the close button is on the
   current tab only) */
static void
cb_tab_middle_click (GtkGestureClick *gesture, gint n_press,
                     gdouble x, gdouble y, GimvThumbWin *tw)
{
   GtkWidget *hbox = gtk_event_controller_get_widget (GTK_EVENT_CONTROLLER (gesture));
   GtkWidget *container = g_object_get_data (G_OBJECT (hbox), "page-container");
   gint num;

   if (!container || !g_list_find (ThumbWinList, tw)) return;
   num = gtk_notebook_page_num (GTK_NOTEBOOK (tw->notebook), container);
   if (num < 0) return;
   gtk_gesture_set_state (GTK_GESTURE (gesture), GTK_EVENT_SEQUENCE_CLAIMED);
   gimv_thumb_win_close_tab (tw, num);
   gimv_thumb_win_set_statusbar_page_info (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
}


void
gimv_thumb_win_set_tab_label_text (GtkWidget *page_container,
                                   const gchar *title)
{
   GtkWidget *tablabel, *button;

   tablabel = g_object_get_data (G_OBJECT (page_container), "tab-label");

   if (tablabel) {
      button =   g_object_get_data (G_OBJECT (tablabel), "close-button");
      /* a full path: cut at the start (the folder's own name at the end
       * stays); the name only (of a folder or of an archive): cut at the
       * end, its beginning stays */
      gboolean full = conf.thumbwin_tab_fullpath;
      gchar *shown = full ? g_strdup (title ? title : "") : tab_title_shown (title);

      /* a full path is cut at the start (the folder's own name at the end
         stays), a name at the end (its beginning stays); the whole title
         is in the tooltip */
      gtk_label_set_ellipsize (GTK_LABEL (tablabel),
                               full && title && strchr (title, '/')
                               ? PANGO_ELLIPSIZE_START : PANGO_ELLIPSIZE_END);
      gtk_label_set_text (GTK_LABEL (tablabel), shown);
      gtk_widget_set_tooltip_text (tablabel, title);
      g_free (shown);

      (void) button;
      {
         GtkWidget *nb = gtk_widget_get_ancestor (page_container, GTK_TYPE_NOTEBOOK);
         if (nb) thumb_tabs_update (GTK_NOTEBOOK (nb));
      }
   }

   {
      GtkWidget *notebook = gtk_widget_get_ancestor (page_container,
                                                     GTK_TYPE_NOTEBOOK);
      if (notebook)
         gtk_notebook_set_menu_label_text (GTK_NOTEBOOK (notebook),
                                           page_container, title);
   }
}


/*
 *  GTK4: GTK2 set the widget state (GTK_STATE_SELECTED while loading) which
 *  was styled by gtkrc.  The CSS class "loading" is used instead
 *  (see gimv.css: ".gimv-tab-label.loading").
 */
void
gimv_thumb_win_set_tab_label_state (GtkWidget *page_container,
                                    gint state)
{
   GtkWidget *tablabel;

   tablabel = g_object_get_data (G_OBJECT (page_container), "tab-label");

   if (tablabel) {
      if (state == GIMV_TAB_STATE_LOADING)
         gtk_widget_add_css_class (tablabel, "loading");
      else
         gtk_widget_remove_css_class (tablabel, "loading");
   }
}


/* GTK4: return a value, these are event handlers */
static gboolean
cb_pagecontainer_button_press (GtkWidget *widget,
                               GimvEventButton *event,
                               GimvThumbWin *tw)
{
   g_return_val_if_fail (tw, FALSE);

   gimv_thumb_win_notebook_drag_src_unset (tw);   /* FIXMEEEEEEEE!! */

   return FALSE;
}


/* GTK4: return a value, these are event handlers */
static gboolean
cb_pagecontainer_thumb_button_release (GtkWidget *widget,
                                       GimvEventButton *event,
                                       GimvThumbWin *tw)
{
   g_return_val_if_fail (tw, FALSE);

   gimv_thumb_win_notebook_drag_src_reset (tw);   /* FIXMEEEEEEEEE!!! */

   return FALSE;
}


static GtkWidget *
gimv_thumb_win_create_tab_container (GimvThumbWin *tw)
{
   GtkWidget *hbox, *pixmap, *button;
   GtkWidget *tablabel;
   GtkWidget *scrolled_window;
   GtkScrolledWindow *scrollwin;
   GtkWidget *scrollbar;
   gint pagenum;
   gchar buf[BUF_SIZE];

   /* page container */
   scrolled_window = gimv_scrolled_window_new (NULL, NULL);
   scrollwin = GTK_SCROLLED_WINDOW (scrolled_window);
   gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW(scrolled_window),
                                   GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
   gtk_widget_set_visible (scrolled_window, TRUE);
   gimv_event_connect_after (GTK_WIDGET (scrolled_window), GIMV_EVENT_BUTTON_PRESS, G_CALLBACK(cb_pagecontainer_button_press), tw);
   gimv_event_connect_after (GTK_WIDGET (scrolled_window), GIMV_EVENT_BUTTON_RELEASE, G_CALLBACK(cb_pagecontainer_thumb_button_release), tw);
   scrollbar = gtk_scrolled_window_get_hscrollbar (scrollwin);
   gimv_event_connect_after (scrollbar, GIMV_EVENT_BUTTON_PRESS, G_CALLBACK(cb_pagecontainer_button_press), tw);
   gimv_event_connect_after (scrollbar, GIMV_EVENT_BUTTON_RELEASE, G_CALLBACK(cb_pagecontainer_thumb_button_release), tw);
   scrollbar = gtk_scrolled_window_get_vscrollbar (scrollwin);
   gimv_event_connect_after (scrollbar, GIMV_EVENT_BUTTON_PRESS, G_CALLBACK(cb_pagecontainer_button_press), tw);
   gimv_event_connect_after (scrollbar, GIMV_EVENT_BUTTON_RELEASE, G_CALLBACK(cb_pagecontainer_thumb_button_release), tw);

   /* page label widget */
   hbox = gimv_hbox_new (FALSE, 0);
   g_object_set_data (G_OBJECT (hbox), "page-container", scrolled_window);

   tablabel = gtk_label_new (_("New Tab"));
   gtk_widget_set_name (tablabel, "TabLabel");
   gtk_widget_add_css_class (tablabel, "gimv-tab-label");
   gimv_misc_set_alignment (tablabel, 0.00, 0.5);
   gimv_misc_set_padding (tablabel, 4, 0);
   /* a long title (a folder's full path) must not make the notebook wider
    * than its place, which pushed the right side of the thumbnails (and
    * the scroll bar) out of the window: cut at the start, the folder's
    * own name at the end stays; the whole title is in the tooltip */
   gtk_label_set_ellipsize (GTK_LABEL (tablabel), PANGO_ELLIPSIZE_END);
   gtk_label_set_max_width_chars (GTK_LABEL (tablabel), 30);
   gimv_box_pack_start(GTK_BOX(hbox), tablabel, TRUE, TRUE, 0);

   button = gtk_button_new();
   gimv_container_set_border_width (GTK_WIDGET (button), 1);
   gimv_widget_set_size (button, 16, 16);
   gtk_button_set_has_frame (GTK_BUTTON (button), FALSE);
   pixmap = gimv_icon_stock_get_widget ("small_close");
   g_object_set_data (G_OBJECT (button), "page-container", scrolled_window);
   g_object_set_data (G_OBJECT (tablabel), "close-button", button);
   g_signal_connect (G_OBJECT (button), "clicked",
                       G_CALLBACK (cb_tab_close_button_clicked), tw);

   gimv_container_add (GTK_WIDGET (button), pixmap);
   gimv_box_pack_start(GTK_BOX(hbox), button, FALSE, FALSE, 0);

   gimv_widget_show_all (hbox);

   gtk_widget_set_visible (button, FALSE);   /* see thumb_tabs_update () */
   {
      GtkGesture *middle = gtk_gesture_click_new ();
      gtk_gesture_single_set_button (GTK_GESTURE_SINGLE (middle), GDK_BUTTON_MIDDLE);
      g_signal_connect (middle, "pressed", G_CALLBACK (cb_tab_middle_click), tw);
      gtk_widget_add_controller (hbox, GTK_EVENT_CONTROLLER (middle));
   }

   dnd_dest_set (hbox, dnd_types_all, dnd_types_all_num);
   g_object_set_data (G_OBJECT (hbox),
                        "gimv-component",
                        GINT_TO_POINTER (GIMV_COM_THUMB_VIEW));
   gimv_dnd_connect (GTK_WIDGET (hbox), GIMV_DND_DRAG_DATA_RECEIVED, G_CALLBACK (cb_tab_drag_data_received), tw);

   /* create page */
   gtk_notebook_append_page (GTK_NOTEBOOK(tw->notebook), scrolled_window, hbox);
   g_object_set_data (G_OBJECT (scrolled_window), "tab-label", tablabel);

   tw->pagenum++;

   /* set label text */
   pagenum = gtk_notebook_page_num (GTK_NOTEBOOK (tw->notebook), scrolled_window);
   g_snprintf (buf, BUF_SIZE, _("New Tab %d"), tw->newpage_count++);
   gtk_label_set_text (GTK_LABEL (tablabel), buf);
   gtk_notebook_set_menu_label_text (GTK_NOTEBOOK (tw->notebook),
                                     scrolled_window, buf);
   thumb_tabs_update (GTK_NOTEBOOK (tw->notebook));

   /* switch to this page */
   if (conf.thumbwin_move_to_newtab || tw->pagenum == 1)
      gtk_notebook_set_current_page (GTK_NOTEBOOK(tw->notebook), pagenum);

   return scrolled_window;
}


GimvThumbView *
gimv_thumb_win_create_new_tab (GimvThumbWin *tw)
{
   GtkWidget *scrolled_window;
   GimvThumbView *tv;
   FilesLoader *files;

   scrolled_window = gimv_thumb_win_create_tab_container (tw);

   /* create new collection */
   files = files_loader_new ();
   tv = gimv_thumb_view_new ();
   gimv_thumb_view_set_widget (tv, tw, scrolled_window,
                               tw->thumbview_summary_mode);
   gimv_thumb_win_set_statusbar_page_info (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   files_loader_delete (files);

   return tv;
}


GtkWidget *
gimv_thumb_win_detach_tab (GimvThumbWin *tw_dest, GimvThumbWin *tw_src,
                           GimvThumbView *tv)
{
   GtkWidget *newtab;
   const gchar *path;

   g_return_val_if_fail (tw_dest && tw_src && tv, FALSE);
   g_return_val_if_fail (tw_dest != tw_src, FALSE);
   g_return_val_if_fail (tw_src == tv->tw, FALSE);

   newtab = gimv_thumb_win_create_tab_container (tw_dest);
   gimv_thumb_win_set_tab_label_text (newtab, tv->tabtitle);

   /* move the table to new window */
   gimv_thumb_view_set_widget (tv, tw_dest, newtab, tv->summary_mode);

   /* reset widget */
   gtk_spin_button_set_value (GTK_SPIN_BUTTON (tw_dest->button.size_spin),
                              tv->thumb_size);
   gimv_option_menu_set_history (GTK_WIDGET (tw_dest->summary_mode_menu), gimv_thumb_view_label_to_num (tv->summary_mode));

   /* update struct data */
   tw_src->filenum -= tv->filenum;
   tw_src->filesize -= tv->filesize;
   tw_dest->filenum += tv->filenum;
   tw_dest->filesize += tv->filesize;

   gimv_thumb_win_close_tab (tw_src, GIMV_THUMB_WIN_CURRENT_PAGE);

   gimv_thumb_win_set_statusbar_page_info (tw_dest, GIMV_THUMB_WIN_CURRENT_PAGE);

   /* change current directory of dirview */
   path = gimv_thumb_view_get_path (tv);
   if (tv && tw_dest->show_dirview && path)
   {
      if (isdir(path)) {
         dirview_change_dir (tw_dest->dv, path);
      } else if (isfile(path)) {
         gchar *dirname = g_path_get_dirname (path);
         dirview_change_dir (tw_dest->dv, dirname);
         g_free(dirname);
      }
   }

   return newtab;
}


void
gimv_thumb_win_close_tab (GimvThumbWin *tw, gint page)
{
   gint page_tmp;
   GimvThumbView *tv;

   tv = gimv_thumb_win_find_thumbtable (tw, page);

   if (tv && tv->progress) return;
   if (tv && (tv->status == GIMV_THUMB_VIEW_STATUS_LOADING)) return;
   if (tv && (tv->status == GIMV_THUMB_VIEW_STATUS_CHECK_DUPLICATE)) return;

   /* the preview and the data/notes of a member of the archive of the tab:
      let go of, or the archive (and the files taken out of it) would stay
      until gimv ends */
   if (tv && gimv_thumb_view_get_archive (tv)) {
      FRArchive *archive = gimv_thumb_view_get_archive (tv);

      if (tw->iv && tw->iv->info
          && gimv_image_info_get_archive (tw->iv->info) == archive)
         gimv_image_view_change_image (tw->iv, NULL);
      if (tw->cv && tw->cv->comment && tw->cv->comment->info
          && gimv_image_info_get_archive (tw->cv->comment->info) == archive)
         gimv_comment_view_release (tw->cv);
      if (tw->info_panel && tw->iv && !tw->iv->info)
         gimv_info_panel_set_info (tw->info_panel, NULL);
   }

   if (tv)
      g_object_unref (G_OBJECT (tv));

   if (page == GIMV_THUMB_WIN_CURRENT_PAGE)
      page_tmp = gtk_notebook_get_current_page (GTK_NOTEBOOK(tw->notebook));
   else
      page_tmp = page;

   gtk_notebook_remove_page (GTK_NOTEBOOK(tw->notebook), page_tmp);

   if (tw->pagenum > 0)
      tw->pagenum--;

   gimv_thumb_win_set_statusbar_page_info (tw, page);
}


void
gimv_thumb_win_reload_thumbnail (GimvThumbWin *tw, ThumbLoadType type)
{
   GimvThumbView *tv;
   gchar *path = NULL, *anchor;

   tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   if (!tv) return;

   path = g_strdup (gimv_thumb_view_get_path (tv));
   /* where the view is: shown (and loaded) first again */
   anchor = gimv_thumb_view_first_in_view (tv);

   if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR) {
      open_dir_images (path, tw, tv, type, conf.scan_dir_recursive);

   } else if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      open_archive_images (path, tw, tv, type);

   } else if (tv->mode == GIMV_THUMB_VIEW_MODE_COLLECTION) {
      FilesLoader *files = files_loader_new ();
      GList *node;

      for (node = tv->thumblist; node; node = g_list_next (node)) {
         GimvThumb  *thumb;
         gchar *filename;

         thumb = GIMV_THUMB (node->data);
         filename = g_strdup (gimv_image_info_get_path (thumb->info));
         files->filelist = g_list_append (files->filelist, filename);
      }
      files->status = END;
      files->thumb_load_type = type;

      open_image_files_in_thumbnail_view (files, tw, tv);
      files_loader_delete (files);
   }

   if (anchor && g_list_find (gimv_thumb_view_get_list (), tv))
      gimv_thumb_view_set_anchor (tv, anchor);
   g_free (anchor);
   g_free (path);
}

void
gimv_thumb_win_open_dirview (GimvThumbWin *tw)
{
   g_return_if_fail (tw);

   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.dirview), TRUE);
}


void
gimv_thumb_win_close_dirview (GimvThumbWin *tw)
{
   g_return_if_fail (tw);

   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.dirview), FALSE);
}


void
gimv_thumb_win_open_preview (GimvThumbWin *tw)
{
   g_return_if_fail (tw);

   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.preview), TRUE);
}


void
gimv_thumb_win_close_preview (GimvThumbWin *tw)
{
   g_return_if_fail (tw);

   gimv_menu_item_set_active (GIMV_MENU_ITEM (tw->menuitem.preview), FALSE);
}


static void
location_entry_set_text (GimvThumbWin  *tw,
                         GimvThumbView *tv,
                         const gchar   *location)
{
   gchar *text;
   gchar *internal_str;

   g_return_if_fail (tw);

   if (!location) {
      if (tv) {
         const gchar *path = gimv_thumb_view_get_path (tv);
         if (path && isdir (path))
            text = g_strdup (path);
         else if (path && isfile (path))
            text = g_path_get_dirname (path);
         else
            text = g_strdup (g_getenv ("HOME"));
      } else {
         text = g_strdup (g_getenv ("HOME"));
      }
   } else {
      text = g_strdup (location);
   }

   internal_str = charset_to_internal (text,
                                       conf.charset_filename,
                                       conf.charset_auto_detect_fn,
                                       conf.charset_filename_mode);

   gtk_editable_set_text (GTK_EDITABLE (tw->location_entry), internal_str);

   g_free (internal_str);

   gtk_editable_set_position (GTK_EDITABLE (tw->location_entry), -1);

   g_free (text);
}


void
gimv_thumb_win_location_entry_set_text (GimvThumbWin *tw, const gchar *location)
{
   GimvThumbView *tv;

   g_return_if_fail (tw);

   if (!location) {
      tv = gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   } else {
      tv = NULL;
   }

   location_entry_set_text (tw, tv, location);
}


GimvSortItem
gimv_thumb_win_get_sort_type (GimvThumbWin *tw, GimvSortFlag *flags_ret)
{
   g_return_val_if_fail (tw, GIMV_SORT_NONE);
   if (flags_ret)
      *flags_ret = tw->sortflags;
   return tw->sortitem;
}


void
gimv_thumb_win_sort_thumbnail (GimvThumbWin *tw,
                               GimvSortItem item, GimvSortFlag flags,
                               gint page)
{
   GimvThumbView *tv;
   gint now_flags = 0;

   g_return_if_fail (tw);

   tv = gimv_thumb_win_find_thumbtable (tw, page);
   if (!tv) return;

   /* sorted so already: a tab in the order it was given (the bookmarks,
      the dates) is sorted by it all the same */
   if (gimv_thumb_view_peek_sort (tv, &now_flags) == (gint) item
       && now_flags == (gint) flags
       && !g_object_get_data (G_OBJECT (tv), GIMV_THUMB_VIEW_KEEP_ORDER))
      return;

   gimv_thumb_view_set_sort (tv, item, flags);
   if (tv->mode != GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      tw->sortitem = item;
      tw->sortflags = flags;
   }
   g_object_set_data (G_OBJECT (tv), GIMV_THUMB_VIEW_KEEP_ORDER, NULL);
   gimv_thumb_view_set_widget (tv, tv->tw, tv->container, tv->summary_mode);
   if (tv == gimv_thumb_win_find_thumbtable (tw, GIMV_THUMB_WIN_CURRENT_PAGE))
      sort_menu_show_tab (tw, tv);
}


void
gimv_thumb_win_change_layout (GimvThumbWin *tw, gint layout)
{
   GimvThumbView *tv;
   GimvImageInfo *info = NULL;
   GtkWidget *tab, *new_main_contents;
   GList *pages_list = NULL, *node;
   gint i, pagenum, current_page;
   gfloat progress;
   G_GNUC_UNUSED gboolean date_tab_open = FALSE, tag_tab_open = FALSE;

   if (tw->layout_type > -1 && tw->layout_type == layout) return;

   if (tw->changing_layout) return;
   tw->changing_layout = TRUE;

   gimv_thumb_win_set_sensitive (tw, GIMV_THUMB_WIN_STATUS_NO_SENSITIVE);

   if (tw->iv->info)
      info = gimv_image_info_ref (tw->iv->info);

   if (layout >= compose_type_num)
      tw->layout_type = 0;
   else
      tw->layout_type = layout;

#ifdef ENABLE_INDEX
   /* the "Date" and "Tag" tabs are in the side notebook, made again with
    * the directory view: take them out and open them again */
   date_tab_open = gimv_index_tab_get_page (tw, GIMV_INDEX_TAB_DATE) != NULL;
   tag_tab_open  = gimv_index_tab_get_page (tw, GIMV_INDEX_TAB_TAG) != NULL;
   gimv_index_tab_close (tw, GIMV_INDEX_TAB_DATE);
   gimv_index_tab_close (tw, GIMV_INDEX_TAB_TAG);
   gimv_index_tab_close (tw, GIMV_INDEX_TAB_PERSON);
   gimv_index_tab_close (tw, GIMV_INDEX_TAB_BOOKMARK);
#endif

   /* get pages list in this window */
   for (i = 0; i < tw->pagenum; i++) {
      tv = gimv_thumb_win_find_thumbtable (tw, i);
      pages_list = g_list_append (pages_list, tv);
   }

   current_page = gtk_notebook_get_current_page (GTK_NOTEBOOK(tw->notebook));
   pagenum = tw->pagenum;

   /* create new main contents */
   if (tw->iv) {
      preview_info_keep_width (tw);
      if (tw->info_panel) gimv_info_panel_shutdown (tw->info_panel);
      tw->info_panel = NULL;
      tw->info_paned = NULL;
      tw->iv = NULL;
      tw->preview = NULL;
      /* a new preview: one page */
      if (tw->priv->spread_label)
         gtk_widget_set_visible (tw->priv->spread_label, FALSE);
   }
   if (tw->dv) {
      tw->dv = NULL;
      tw->dirview = NULL;
      tw->side_notebook = NULL;
   }
   new_main_contents = thumbnail_window_contents_new (tw);

   /* move pages */
   if (pages_list) {
      node = g_list_first (pages_list);

      for (i = 0; i < pagenum; i++) {
         tv = node->data;
         tab = gimv_thumb_win_create_tab_container (tw);
         if (tv && tab) {
            /* move to new tab */ 
            gimv_thumb_view_set_widget (tv, tv->tw, tab, tv->summary_mode);
            gimv_thumb_win_set_tab_label_text (tv->container, tv->tabtitle);
         }
         node = g_list_next (node);
         if (pagenum > 4) {
            progress = (gfloat) i / (gfloat) pagenum;
            gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR(tw->progressbar), progress);
            gimv_flush_events ();
         }
      }
      gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR(tw->progressbar), 0.0);
   }

   gimv_widget_destroy (tw->main_contents);

   /* attach new main contents */
   gimv_box_pack_start (GTK_BOX (tw->main_vbox), new_main_contents, TRUE, TRUE, 0);
   sync_widget_state_to_menu (tw);  /* reset widget state */
   gtk_widget_set_visible (new_main_contents, TRUE);
   tw->main_contents = new_main_contents;
   tw->pagenum = pagenum;

#ifdef ENABLE_INDEX
   if (date_tab_open)
      gimv_index_tab_open (tw, GIMV_INDEX_TAB_DATE);
   if (tag_tab_open)
      gimv_index_tab_open (tw, GIMV_INDEX_TAB_TAG);
   gimv_index_tabs_sync (tw);
#endif

   gtk_notebook_set_current_page (GTK_NOTEBOOK (tw->notebook), current_page);
   gimv_thumb_win_set_statusbar_page_info (tw, GIMV_THUMB_WIN_CURRENT_PAGE);

   tv = gimv_thumb_win_find_thumbtable (tw, current_page);
   if (tv) {
      tw->thumbview_summary_mode = tv->summary_mode;
      gimv_option_menu_set_history (GTK_WIDGET (tw->summary_mode_menu), gimv_thumb_view_label_to_num (tw->thumbview_summary_mode));
   }

   /* reset preview image */
   if (tw->show_preview && info)
      gimv_image_view_change_image (tw->iv, info);

   if (info) {
      gimv_image_info_unref (info);
      info = NULL;
   }

   gimv_flush_events ();

   if (!GIMV_IS_THUMB_WIN (tw)) return;

   if (GIMV_IS_THUMB_VIEW (tv)) {
      const gchar *path = gimv_thumb_view_get_path (tv);

      /* adjust dirview */
      if (tw->show_dirview && path) {
         if (path && isdir (path)) {
            dirview_change_dir (tw->dv, path);
         } else if (path && isfile (path)) {
            gchar *dirname = g_path_get_dirname (path);
            dirview_change_dir (tw->dv, dirname);
            g_free (dirname);
         }
      }
   }

   gimv_thumb_win_set_sensitive (tw, GIMV_THUMB_WIN_STATUS_NORMAL);

   tw->changing_layout = FALSE;
}


void
gimv_thumb_win_swap_component (GimvThumbWin *tw,
                               GimvComponentType com1,
                               GimvComponentType com2)
{
   GimvThumbwinComposeType compose;
   GimvMenuItem *menuitem;
   gboolean active;
   gint tmp = 0, *p1 = NULL, *p2 = NULL, i;

   g_return_if_fail (tw);
   g_return_if_fail (com1 > 0 && com1 < 4);
   g_return_if_fail (com2 > 0 && com2 < 4);

   if (com1 == com2) return;

   gimv_thumb_win_get_layout (&compose, tw->layout_type);

   for (i = 0; i < 3; i++) {
      if (compose.widget_type[i] == com1) {
         tmp = compose.widget_type[i];
         p1 = &conf.thumbwin_widget[i];
      } else if (compose.widget_type[i] == com2) {
         p2 = &conf.thumbwin_widget[i];
      }
   }

   g_return_if_fail (p1 && p2 && p1 != p2);

   conf.thumbwin_pane1_horizontal = compose.pane1_horizontal;
   conf.thumbwin_pane2_horizontal = compose.pane2_horizontal;
   conf.thumbwin_pane2_attach_1 = compose.pane2_attach_to_child1;
   for (i = 0; i < 3; i++)
      conf.thumbwin_widget[i] = compose.widget_type[i];

   *p1 = *p2;
   *p2 = tmp;

   menuitem = tw->menuitem.layout[5];
   active = gimv_menu_item_get_active (menuitem);
   gimv_menu_item_set_active (menuitem, TRUE);
   /* GTK2 emitted "activate" to re-layout if the item was already active */
   if (active)
      cb_switch_layout (tw, -1, menuitem);
}


void
gimv_thumb_win_save_state (GimvThumbWin *tw)
{
   g_return_if_fail (GIMV_IS_THUMB_WIN (tw));

   if (!tw->fullscreen) {
      /* GTK4: the default size follows the window size (the allocation is
         already gone while the window is destroyed) */
      gtk_window_get_default_size (GTK_WINDOW (tw), &conf.thumbwin_width, &conf.thumbwin_height);
   } else {
      conf.thumbwin_width  = tw->win_width;
      conf.thumbwin_height = tw->win_height;
   }

   if (tw->show_preview)
      conf.thumbwin_pane_size2
         = gimv_paned_get_position (GIMV_PANED (tw->pane2));
   if (tw->show_dirview)
      conf.thumbwin_pane_size1
         = gimv_paned_get_position (GIMV_PANED (tw->pane1));

   conf.thumbwin_show_preview  = tw->show_preview;
   conf.thumbwin_show_dir_view = tw->show_dirview;

   conf.thumbwin_show_menubar
      = gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.menubar));
   conf.thumbwin_show_toolbar
      = gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.toolbar));
   conf.thumbwin_show_statusbar
      = gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.statusbar));
   conf.thumbwin_show_tab
      = gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.tab));
   conf.thumbwin_show_preview_tab
      = gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.preview_tab));
   conf.thumbwin_show_preview_info
      = gimv_menu_item_get_active (GIMV_MENU_ITEM (tw->menuitem.preview_info));
   preview_info_keep_width (tw);

   g_object_get (G_OBJECT (tw->iv),
                   "show_scrollbar",   &conf.preview_scrollbar,
                   "continuance_play", &conf.imgview_movie_continuance,
                   NULL);
   conf.preview_player_visible = tw->player_visible;

   conf.thumbwin_layout_type = tw->layout_type;
   conf.thumbwin_tab_pos = tw->tab_pos;

   conf.thumbwin_thumb_size =
      gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON(tw->button.size_spin));

   conf.thumbwin_sort_type        = tw->sortitem;
   conf.thumbwin_sort_reverse     = tw->sortflags & GIMV_SORT_REVERSE;
   conf.thumbwin_sort_ignore_case = tw->sortflags & GIMV_SORT_CASE_INSENSITIVE;
   conf.thumbwin_sort_ignore_dir  = tw->sortflags & GIMV_SORT_DIR_INSENSITIVE;
   conf.thumbwin_sort_numeric     = tw->sortflags & GIMV_SORT_NUMERIC;

   if (!gimv_prefs_win_is_opened ())
      g_free (conf.thumbwin_disp_mode);
   conf.thumbwin_disp_mode = g_strdup (tw->thumbview_summary_mode);
}


/* FIXMEEEEEEEEEEE!!! (TOT */
void
gimv_thumb_win_notebook_drag_src_unset (GimvThumbWin *tw)
{
   g_return_if_fail (tw);

   gimv_drag_source_unset (tw->notebook);
}


void
gimv_thumb_win_notebook_drag_src_reset (GimvThumbWin *tw)
{
   g_return_if_fail (tw);

   dnd_src_set  (tw->notebook,
                 dnd_types_tab_component,
                 dnd_types_tab_component_num);
}
/* END FIXMEEEEEEEEEEE!!! (TOT */
