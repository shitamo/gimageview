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
 * $Id: prefs.c,v 1.81 2004/09/29 06:13:50 makeinu Exp $
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "gimageview.h"

#include "gimv_icon_stock.h"
#include "menu.h"
#include "gimv_image_win.h"
#include "gimv_plugin.h"
#include "gimv_thumb_win.h"
#include "prefs.h"

/* the mouse buttons of the image window and the preview: Ctrl and the left
 * button, the loupe while it is pressed (14 and 17 of the lists of
 * prefs_ui_imagewin.c and prefs_ui_thumbwin.c).  Settings made before:
 * given it once (mouse_loupe_added), when Ctrl and the left button do
 * nothing */
#define IMGVIEW_MOUSE_LOUPE 14
#define PREVIEW_MOUSE_LOUPE 17
#define IMGVIEW_MOUSE_BUTTON_DEFAULT \
   "0,0,0,0; -1,-2,14,0; -2,0,0,0; 3,0,0,0; 2,0,0,0; 1,0,0,0; 0,0,0,0; 0,0,0,0"
#define PREVIEW_MOUSE_BUTTON_DEFAULT \
   "0,0,0,0; -1,-2,17,0; -4,0,0,0; 5,0,0,0; 2,0,0,0; 1,0,0,0; 0,0,0,0; 0,0,0,0"

Config conf;
KeyConf akey;


typedef enum {
   D_NULL,
   D_STRING,
   D_INT,
   D_FLOAT,
   D_BOOL,
   D_ENUM
} DataType;


typedef struct _ConfParm
{
   gchar    *keyname;
   DataType  data_type;
   gchar    *default_val;
   gpointer  data;
} ConfParam;


typedef struct _KeyBindIfactory
{
   gpointer keyconf;
   GimvMenuEntry *ifactory;
   gchar   *path;
} KeyBindIfactory;


typedef struct _PrefsSection
{
   gchar     *section_name;
   ConfParam *param;
} PrefsSection;


typedef struct _PrefsFile
{
   gchar        *filename;
   PrefsSection *sections;
} PrefsFile;


/***************************
 * default config value
 ***************************/
static ConfParam param_common [] = {
   {"default_file_open_window", D_ENUM, "0",     &conf.default_file_open_window},
   {"default_dir_open_window",  D_ENUM, "1",     &conf.default_dir_open_window},
   {"default_arc_open_window",  D_ENUM, "1",     &conf.default_arc_open_window},
   {"scan_dir_recursive",       D_BOOL, "FALSE", &conf.scan_dir_recursive},
   {"recursive_follow_link",    D_BOOL, "FALSE", &conf.recursive_follow_link},
   {"recursive_follow_parent",  D_BOOL, "FALSE", &conf.recursive_follow_parent},
   {"read_dotfile",             D_BOOL, "FALSE", &conf.read_dotfile},
   {"index_enable",             D_BOOL, "FALSE", &conf.index_enable},
   {"index_dirs",               D_STRING, "",    &conf.index_dirs},
   {"index_notify",             D_BOOL,   "TRUE", &conf.index_notify},
   {"index_notify_wait",        D_INT,    "30",   &conf.index_notify_wait},
   {"index_notify_interval",    D_INT,    "30",   &conf.index_notify_interval},
   {"index_notify_timeout",     D_INT,    "0",    &conf.index_notify_timeout},
   {"index_notify_exclude",     D_STRING, "",     &conf.index_notify_exclude},
   {"index_people_closed",      D_STRING, "",     &conf.index_people_closed},
   {"index_log_keep",           D_INT,    "10",   &conf.index_log_keep},
   {"index_auto_folder",        D_BOOL,   "TRUE", &conf.index_auto_folder},
   {"index_auto_camera",        D_BOOL,   "TRUE", &conf.index_auto_camera},
   {"index_auto_shape",         D_BOOL,   "TRUE", &conf.index_auto_shape},
   {"index_auto_keyword",       D_BOOL,   "TRUE", &conf.index_auto_keyword},
   {"index_duplicates",         D_BOOL,   "TRUE", &conf.index_duplicates},
   {"index_face_dirs",          D_STRING, "",     &conf.index_face_dirs},
   {"index_auto_folder_exclude", D_STRING, "",    &conf.index_auto_folder_exclude},

   {"detect_filetype_by_ext",   D_BOOL,   "TRUE",  &conf.detect_filetype_by_ext},
   {"disp_filename_stdout",     D_BOOL,   "TRUE",  &conf.disp_filename_stdout},
   {"interpolation",            D_ENUM,   "1",     &conf.interpolation},
   {"fast_scale_down",          D_BOOL,   "FALSE", &conf.fast_scale_down},
   {"conv_rel_path_to_abs",     D_BOOL,   "TRUE", &conf.conv_rel_path_to_abs},
   {"iconset",                  D_STRING, DEFAULT_ICONSET, &conf.iconset},
   {"use_theme_icons",          D_BOOL,   "TRUE",  &conf.use_theme_icons},
   {"color_scheme",             D_ENUM,   "0",     &conf.color_scheme},
   {"scrollbars_always",        D_BOOL,   "TRUE",  &conf.scrollbars_always},
   {"renderer",                 D_ENUM,   "0",     &conf.renderer},
   {"textentry_font",           D_STRING,
    "-alias-fixed-medium-r-normal--14-*-*-*-*-*-*-*", &conf.textentry_font},

   /* charset */
   {"charset_locale",           D_STRING, "default", &conf.charset_locale},
   {"charset_internal",         D_STRING, "default", &conf.charset_internal},
   {"charset_auto_detect_lang", D_ENUM,   "0",       &conf.charset_auto_detect_lang},
   {"charset_filename_mode",    D_ENUM,   "1",       &conf.charset_filename_mode},
   {"charset_filename",         D_STRING, "default", &conf.charset_filename},

   /* filter */
   {"imgtype_disables",         D_STRING, NULL,  &conf.imgtype_disables},
   {"imgtype_user_defs",        D_STRING, NULL,  &conf.imgtype_user_defs},

   {NULL, D_NULL, NULL, NULL}
};

static ConfParam param_startup [] = {
   {"startup_read_dir",           D_BOOL, "FALSE", &conf.startup_read_dir},
   {"startup_open_thumbwin",      D_BOOL, "FALSE", &conf.startup_open_thumbwin},
   {"startup_no_warning",         D_BOOL, "FALSE", &conf.startup_no_warning},
   {"startup_show_splash",        D_BOOL, "TRUE",  &conf.startup_show_splash},
   {NULL, D_NULL, NULL, NULL}
};

static ConfParam param_imageview [] = {
   {"imgwin_save_win_state",      D_BOOL, "TRUE",  &conf.imgwin_save_win_state},
   {"imgwin_width",               D_INT,  "600",   &conf.imgwin_width},
   {"imgwin_height",              D_INT,  "450",   &conf.imgwin_height},
   {"imgwin_fit_to_image",        D_BOOL, "FALSE", &conf.imgwin_fit_to_image},
   {"imgwin_open_new_win",        D_BOOL, "FALSE", &conf.imgwin_open_new_win},
   {"imgwin_raise_window",        D_BOOL, "TRUE",  &conf.imgwin_raise_window},

   {"imgwin_show_menubar",        D_BOOL, "TRUE",  &conf.imgwin_show_menubar},
   {"imgwin_show_toolbar",        D_BOOL, "TRUE",  &conf.imgwin_show_toolbar},
   {"imgwin_show_player",         D_BOOL, "FALSE", &conf.imgwin_show_player},
   {"imgwin_show_statusbar",      D_BOOL, "TRUE",  &conf.imgwin_show_statusbar},
   {"imgwin_show_info",           D_BOOL, "FALSE", &conf.imgwin_show_info},
   {"imgwin_info_width",          D_INT,  "320",   &conf.imgwin_info_width},
   {"imgwin_toolbar_style",       D_ENUM, "0",     &conf.imgwin_toolbar_style},
   {"imgwin_set_bg",              D_BOOL, "FALSE", &conf.imgwin_set_bg},
   {"imgwin_bg_red",              D_INT,  "0",     &conf.imgwin_bg_color[0]},
   {"imgwin_bg_green",            D_INT,  "0",     &conf.imgwin_bg_color[1]},
   {"imgwin_bg_blue",             D_INT,  "0",     &conf.imgwin_bg_color[2]},
   {"imgwin_fullscreen_set_bg",   D_BOOL, "FALSE", &conf.imgwin_fullscreen_set_bg},
   {"imgwin_fullscreen_bg_red",   D_INT,  "0",     &conf.imgwin_fullscreen_bg_color[0]},
   {"imgwin_fullscreen_bg_green", D_INT,  "0",     &conf.imgwin_fullscreen_bg_color[1]},
   {"imgwin_fullscreen_bg_blue",  D_INT,  "0",     &conf.imgwin_fullscreen_bg_color[2]},

   {"imgview_default_zoom",       D_ENUM,   "3",       &conf.imgview_default_zoom},
   {"imgview_default_rotation",   D_ENUM,   "0",       &conf.imgview_default_rotation},
   {"imgview_remember_rotation",  D_BOOL,   "TRUE",    &conf.imgview_remember_rotation},
   {"imgview_keep_aspect",        D_BOOL,   "TRUE",    &conf.imgview_keep_aspect},
   {"imgview_alpha_checker",      D_BOOL,   "TRUE",    &conf.imgview_alpha_checker},
   {"imgview_spread_rtl",         D_BOOL,   "TRUE",    &conf.imgview_spread_rtl},
   {"imgview_spread_first_alone", D_BOOL,   "TRUE",    &conf.imgview_spread_first_alone},
   {"imgview_page_layouts",       D_STRING, "",        &conf.imgview_page_layouts},
   {"imgview_page_layout",        D_INT,    "0",       &conf.imgview_page_layout},
   {"imgview_scale",              D_FLOAT,  "100.0",   &conf.imgview_scale},
   {"imgview_buffer",             D_BOOL,   "FALSE",   &conf.imgview_buffer},
   {"imgview_scrollbar",          D_BOOL,   "TRUE",    &conf.imgview_scrollbar},
   {"imgview_player_visible",     D_ENUM,   "2",       &conf.imgview_player_visible},
   {"imgview_scroll_nolimit",     D_BOOL,   "FALSE",   &conf.imgview_scroll_nolimit},
   {"imgview_movie_continuance",  D_BOOL,   "FALSE",   &conf.imgview_movie_continuance},
   {"imgview_movie_volume",       D_INT,    "100",     &conf.imgview_movie_volume},
   {"imgview_movie_mute",         D_BOOL,   "FALSE",   &conf.imgview_movie_mute},

   /* Save Smaller (gimv_resize_dialog.c) */
   {"resize_mode",                D_INT,    "0",       &conf.resize_mode},
   {"resize_size",                D_INT,    "800",     &conf.resize_size},
   {"resize_quality",             D_INT,    "85",      &conf.resize_quality},
   {"resize_suffix",              D_STRING, "_resized", &conf.resize_suffix},
   {"resize_metadata",            D_BOOL,   "TRUE",    &conf.resize_metadata},
   {"resize_no_gps",              D_BOOL,   "FALSE",   &conf.resize_no_gps},
   {"resize_comment",             D_BOOL,   "FALSE",   &conf.resize_comment},
   /* Crop (gimv_crop.c) */
   {"crop_aspect",                D_INT,    "0",       &conf.crop_aspect},
   {"crop_tolerance",             D_INT,    "40",      &conf.crop_tolerance},
   {"crop_margin",                D_INT,    "8",       &conf.crop_margin},
   {"crop_quality",               D_INT,    "90",      &conf.crop_quality},
   {"crop_metadata",              D_BOOL,   "TRUE",    &conf.crop_metadata},
   {"crop_comment",               D_BOOL,   "FALSE",   &conf.crop_comment},
   /* Join Images (gimv_join_dialog.c) */
   {"join_mode",                  D_INT,    "0",       &conf.join_mode},
   {"join_cols",                  D_INT,    "2",       &conf.join_cols},
   {"join_fit",                   D_INT,    "0",       &conf.join_fit},
   {"join_auto",                  D_BOOL,   "TRUE",    &conf.join_auto},
   {"join_quality",               D_INT,    "90",      &conf.join_quality},
   {"join_metadata",              D_BOOL,   "TRUE",    &conf.join_metadata},
   {"join_comment",               D_BOOL,   "FALSE",   &conf.join_comment},
   {"imgview_movie_lock_mouse",   D_BOOL,   "FALSE",   &conf.imgview_movie_lock_mouse},
   {"imgview_loupe_zoom",         D_INT,    "100",     &conf.imgview_loupe_zoom},
   {"mouse_loupe_added",          D_BOOL,   "FALSE",   &conf.mouse_loupe_added},
   {"movie_default_view_mode",    D_STRING, NULL,      &conf.movie_default_view_mode},
   {"imgview_mouse_button",       D_STRING,
    IMGVIEW_MOUSE_BUTTON_DEFAULT,
    &conf.imgview_mouse_button},
   {NULL, D_NULL, NULL, NULL}
};


static ConfParam param_thumbview [] = {
   {"thumbwin_save_win_state",  D_BOOL,   "TRUE",  &conf.thumbwin_save_win_state},
   {"thumbwin_width",           D_INT,    "600",   &conf.thumbwin_width},
   {"thumbwin_height",          D_INT,    "450",   &conf.thumbwin_height},
   {"thumbwin_layout_type",     D_INT,    "0",     &conf.thumbwin_layout_type},
   {"thumbwin_pane1_horizontal",D_BOOL,   "TRUE",  &conf.thumbwin_pane1_horizontal},
   {"thumbwin_pane2_horizontal",D_BOOL,   "TRUE",  &conf.thumbwin_pane2_horizontal},
   {"thumbwin_pane2_attach_1",  D_BOOL,   "FALSE", &conf.thumbwin_pane2_attach_1},
   {"thumbwin_widget[0]",       D_INT,    "1",     &conf.thumbwin_widget[0]},
   {"thumbwin_widget[1]",       D_INT,    "2",     &conf.thumbwin_widget[1]},
   {"thumbwin_widget[2]",       D_INT,    "3",     &conf.thumbwin_widget[2]},
   {"thumbwin_pane_size1",      D_INT,    "200",   &conf.thumbwin_pane_size1},
   {"thumbwin_pane_size2",      D_INT,    "200",   &conf.thumbwin_pane_size2},

   {"thumbwin_show_dir_view",   D_BOOL,   "TRUE",  &conf.thumbwin_show_dir_view},
   {"thumbwin_show_preview",    D_BOOL,   "FALSE", &conf.thumbwin_show_preview},
   {"thumbwin_show_menubar",    D_BOOL,   "TRUE",  &conf.thumbwin_show_menubar},
   {"thumbwin_show_toolbar",    D_BOOL,   "TRUE",  &conf.thumbwin_show_toolbar},
   {"thumbwin_show_statusbar",  D_BOOL,   "TRUE",  &conf.thumbwin_show_statusbar},
   {"thumbwin_show_tab",        D_BOOL,   "TRUE",  &conf.thumbwin_show_tab},
   {"thumbwin_show_preview_tab",D_BOOL,   "TRUE",  &conf.thumbwin_show_preview_tab},
   {"thumbwin_show_preview_info",D_BOOL,  "FALSE", &conf.thumbwin_show_preview_info},
   {"thumbwin_preview_info_width",D_INT,  "300",   &conf.thumbwin_preview_info_width},

   {"thumbwin_raise_window",    D_BOOL,   "TRUE",  &conf.thumbwin_raise_window},
   {"thumbwin_toolbar_style",   D_ENUM,   "0",     &conf.thumbwin_toolbar_style},

   {"thumbwin_disp_mode",       D_STRING, GIMV_THUMB_VIEW_DEFAULT_SUMMARY_MODE, &conf.thumbwin_disp_mode},
   {"thumbwin_tab_pos",         D_ENUM,   "2",     &conf.thumbwin_tab_pos},
   {"thumbwin_move_to_newtab",  D_BOOL,   "TRUE",  &conf.thumbwin_move_to_newtab},
   {"thumbwin_show_tab_close",  D_BOOL,   "TRUE",  &conf.thumbwin_show_tab_close},
   {"thumbwin_tab_fullpath",    D_BOOL,   "FALSE", &conf.thumbwin_tab_fullpath},
   {"thumbwin_force_open_tab",  D_BOOL,   "FALSE", &conf.thumbwin_force_open_tab},

   {"thumbwin_thumb_size",      D_INT,    "96",    &conf.thumbwin_thumb_size},
   {"thumbwin_show_progress_detail", D_BOOL, "TRUE", &conf.thumbwin_show_progress_detail},

   {"thumbwin_sort_type",       D_ENUM,   "0",     &conf.thumbwin_sort_type},
   {"thumbwin_sort_reverse",    D_ENUM,   "FALSE", &conf.thumbwin_sort_reverse},
   {"thumbwin_sort_ignore_case",D_ENUM,   "FALSE", &conf.thumbwin_sort_ignore_case},
   {"thumbwin_sort_ignore_dir", D_ENUM,   "FALSE", &conf.thumbwin_sort_ignore_dir},
   {"thumbwin_sort_numeric",    D_BOOL,   "TRUE",  &conf.thumbwin_sort_numeric},

   {"thumbview_show_dir",       D_BOOL,   "FALSE", &conf.thumbview_show_dir},
   {"thumbview_show_archive",   D_BOOL,   "TRUE",  &conf.thumbview_show_archive},

   {"thumbview_mouse_button", D_STRING,
    "3,0,0,0; -2,0,0,0; -3,0,0,0; 1,0,0,0; 0,0,0,0; 0,0,0,0; 0,0,0,0; 0,0,0,0",
    &conf.thumbview_mouse_button},
   {NULL, D_NULL, NULL, NULL}
};

static ConfParam param_thumbalbum [] = {
   {"thumbalbum_row_space",     D_INT,    "8",     &conf.thumbalbum_row_space},
   {"thumbalbum_col_space",     D_INT,    "8",     &conf.thumbalbum_col_space},
   {NULL, D_NULL, NULL, NULL}
};

static ConfParam param_preview [] = {
   {"preview_zoom",               D_ENUM, "3",     &conf.preview_zoom},
   {"preview_rotation",           D_ENUM, "0",     &conf.preview_rotation},
   {"preview_keep_aspect",        D_BOOL, "TRUE",  &conf.preview_keep_aspect},
   {"preview_scale",              D_FLOAT,"100.0", &conf.preview_scale},
   {"preview_scrollbar",          D_BOOL, "TRUE",  &conf.preview_scrollbar},
   {"preview_player_visible",     D_ENUM, "2",     &conf.preview_player_visible},
   {"preview_buffer",             D_BOOL, "FALSE", &conf.preview_buffer},
   {"preview_mouse_button",       D_STRING,
    PREVIEW_MOUSE_BUTTON_DEFAULT,
    &conf.preview_mouse_button},
   {NULL, D_NULL, NULL, NULL}
};

static ConfParam param_dirview [] = {
   {"dirview_show_toolbar",     D_BOOL,   "TRUE",   &conf.dirview_show_toolbar},
   {"dirview_show_dotfile",     D_BOOL,   "FALSE",  &conf.dirview_show_dotfile},
   {"dirview_show_current_dir", D_BOOL,   "FALSE",  &conf.dirview_show_current_dir},
   {"dirview_show_parent_dir",  D_BOOL,   "FALSE",  &conf.dirview_show_parent_dir},
   {"dirview_line_style",       D_ENUM,   "2",      &conf.dirview_line_style},
   {"dirview_expander_style",   D_ENUM,   "1",      &conf.dirview_expander_style},
   {"dirview_auto_scroll",      D_BOOL,   "TRUE",   &conf.dirview_auto_scroll},
   {"dirview_auto_scroll_time", D_INT,    "50",     &conf.dirview_auto_scroll_time},
   {"dirview_auto_expand",      D_BOOL,   "FALSE",  &conf.dirview_auto_expand},
   {"dirview_auto_expand_time", D_INT,    "500",    &conf.dirview_auto_expand_time},
   {"dirview_mouse_button",     D_STRING,
    "1,0,0,0; 0,0,0,0; 1,0,0,0; 3,0,0,0; 0,0,0,0; 0,0,0,0; 0,0,0,0; 0,0,0,0",
    &conf.dirview_mouse_button},
   {NULL, D_NULL, NULL, NULL}
};

static ConfParam param_cache [] = {
   {"cache_read_list",          D_STRING,
    "GImageView,Nautilus,Nautilus-2.0,"
    "Konqueror (Large),Konqueror (Medium),Konqueror (Small),"
    "GQview,Electric Eyes (Preview),Electric Eyes (Icon),XV thumbnail",
    &conf.cache_read_list},
   {"cache_write_type",         D_STRING, "GImageView", &conf.cache_write_type},
   {"thumbnail_use_exif",       D_BOOL,   "TRUE",  &conf.thumbnail_use_exif},
   {NULL, D_NULL, NULL, NULL}
};

static ConfParam param_comment [] = {
   {"comment_key_list",           D_STRING, NULL,      &conf.comment_key_list},
   {"comment_charset_read_mode",  D_ENUM,   "3",       &conf.comment_charset_read_mode},
   {"comment_charset_write_mode", D_ENUM,   "3",       &conf.comment_charset_write_mode},
   {"comment_charset",            D_STRING, "default", &conf.comment_charset},
   {NULL, D_NULL, NULL, NULL}
};

static ConfParam param_slideshow [] = {
   {"slideshow_zoom",             D_ENUM, "3",     &conf.slideshow_zoom},
   {"slideshow_rotation",         D_ENUM, "0",     &conf.slideshow_rotation},
   {"slideshow_img_scale",        D_FLOAT,"100.0", &conf.slideshow_img_scale},
   {"slideshow_screen_mode",      D_ENUM, "0",     &conf.slideshow_screen_mode},
   {"slideshow_menubar",          D_BOOL, "FALSE", &conf.slideshow_menubar},
   {"slideshow_toolbar",          D_BOOL, "FALSE", &conf.slideshow_toolbar},
   {"slideshow_player",           D_BOOL, "FALSE", &conf.slideshow_player},
   {"slideshow_statusbar",        D_BOOL, "FALSE", &conf.slideshow_statusbar},
   {"slideshow_scrollbar",        D_BOOL, "FALSE", &conf.slideshow_scrollbar},
   {"slideshow_keep_aspcet",      D_BOOL, "TRUE",  &conf.slideshow_keep_aspect},
   {"slideshow_interval",         D_FLOAT,"5.00",  &conf.slideshow_interval},
   {"slideshow_repeat",           D_BOOL, "FALSE", &conf.slideshow_repeat},
   {"slideshow_set_bg",           D_BOOL, "FALSE", &conf.slideshow_set_bg},
   {"slideshow_bg_red",           D_INT,  "0",     &conf.slideshow_bg_color[0]},
   {"slideshow_bg_green",         D_INT,  "0",     &conf.slideshow_bg_color[1]},
   {"slideshow_bg_blue",          D_INT,  "0",     &conf.slideshow_bg_color[2]},
   {NULL, D_NULL, NULL, NULL}
};

static ConfParam param_search [] = {
   {"search_similar_accuracy",         D_FLOAT, "0.97",  &conf.search_similar_accuracy},
   {"search_similar_open_collectiony", D_BOOL,  "TRUE",  &conf.search_similar_open_collection},
   {"simwin_sel_thumbview",            D_BOOL,  "TRUE",  &conf.simwin_sel_thumbview},
   {"simwin_sel_preview",              D_BOOL,  "TRUE",  &conf.simwin_sel_preview},
   {"simwin_sel_new_win",              D_BOOL,  "FALSE", &conf.simwin_sel_new_win},
   {"simwin_sel_shared_win",           D_BOOL,  "FALSE", &conf.simwin_sel_shared_win},
   {NULL, D_NULL, NULL, NULL}
};

static ConfParam param_dnd [] = {
   {"dnd_enable_to_external",   D_BOOL, "TRUE",   &conf.dnd_enable_to_external},
   {"dnd_enable_from_external", D_BOOL, "TRUE",   &conf.dnd_enable_from_external},
   {"dnd_refresh_list_always",  D_BOOL, "FALSE",  &conf.dnd_refresh_list_always},
   {NULL, D_NULL, NULL, NULL}
};


static ConfParam param_wallpaper [] = {
   {"wallpaper_menu", D_STRING,
    WALLPAPER_MENU_DEFAULT,
    &conf.wallpaper_menu},
   {NULL, D_NULL, NULL, NULL}
};

static ConfParam param_progs [] = {
   {"progs[0]",    D_STRING, "Gimp,gimp-remote -n,FALSE", &conf.progs[0]},
   {"progs[1]",    D_STRING, "XPaint,xpaint,FALSE",       &conf.progs[1]},
   {"progs[2]",    D_STRING, "ElectricEyes,ee,FALSE",     &conf.progs[2]},
   {"progs[3]",    D_STRING, "animate,animate,FALSE",     &conf.progs[3]},
   {"progs[4]",    D_STRING, "enfle,enfle,FALSE",         &conf.progs[4]},
   {"progs[5]",    D_STRING, NULL,                        &conf.progs[5]},
   {"progs[6]",    D_STRING, NULL,                        &conf.progs[6]},
   {"progs[7]",    D_STRING, NULL,                        &conf.progs[7]},
   {"progs[8]",    D_STRING, NULL,                        &conf.progs[8]},
   {"progs[9]",    D_STRING, NULL,                        &conf.progs[9]},
   {"progs[10]",   D_STRING, NULL,                        &conf.progs[10]},
   {"progs[11]",   D_STRING, NULL,                        &conf.progs[11]},
   {"progs[12]",   D_STRING, NULL,                        &conf.progs[12]},
   {"progs[13]",   D_STRING, NULL,                        &conf.progs[13]},
   {"progs[14]",   D_STRING, NULL,                        &conf.progs[14]},
   {"progs[15]",   D_STRING, NULL,                        &conf.progs[15]},
   {"web_browser", D_STRING, "xdg-open %s",               &conf.web_browser},
   {"text_viewer", D_STRING, "emacs",                     &conf.text_viewer},
   {"use_internal_text_viewer",  D_BOOL, "TRUE", &conf.text_viewer_use_internal},
   {"scripts_use_default_search_dir_list", D_BOOL,
    "TRUE", &conf.scripts_use_default_search_dir_list},
   {"scripts_search_dir_list", D_STRING,
    SCRIPTS_DEFAULT_SEARCH_DIR_LIST, &conf.scripts_search_dir_list},
   {"scripts_show_dialog",     D_BOOL,   "FALSE",   &conf.scripts_show_dialog},
   {NULL, D_NULL, NULL, NULL}
};


static ConfParam param_plugin [] = {
   {"plugin_use_default_search_dir_list", D_BOOL,
    "TRUE", &conf.plugin_use_default_search_dir_list},
   {"plugin_search_dir_list", D_STRING,
    PLUGIN_DEFAULT_SEARCH_DIR_LIST, &conf.plugin_search_dir_list},

   {NULL, D_NULL, NULL, NULL}
};



/******************
 *  Key Config
 ******************/
ConfParam keyprefs_common[] = {
   {"common_auto_completion1",  D_STRING, "<control>I", &akey.common_auto_completion1},
   {"common_auto_completion2",  D_STRING, NULL,         &akey.common_auto_completion2},
   {"common_popup_menu",        D_STRING, "<shift>F10", &akey.common_popup_menu},
   {NULL, D_NULL, NULL, NULL}
};

ConfParam keyprefs_imgwin[] = {
   {"imgwin_zoomin",              D_STRING, "S",          &akey.imgwin_zoomin},
   {"imgwin_zoomout",             D_STRING, "A",          &akey.imgwin_zoomout},
   {"imgwin_fit_img",             D_STRING, "W",          &akey.imgwin_fit_img},
   {"imgwin_zoom10",              D_STRING, "1",          &akey.imgwin_zoom10},
   {"imgwin_zoom25",              D_STRING, "2",          &akey.imgwin_zoom25},
   {"imgwin_zoom50",              D_STRING, "3",          &akey.imgwin_zoom50},
   {"imgwin_zoom75",              D_STRING, "4",          &akey.imgwin_zoom75},
   {"imgwin_zoom100",             D_STRING, "5",          &akey.imgwin_zoom100},
   {"imgwin_zoom125",             D_STRING, "6",          &akey.imgwin_zoom125},
   {"imgwin_zoom150",             D_STRING, "7",          &akey.imgwin_zoom150},
   {"imgwin_zoom175",             D_STRING, "8",          &akey.imgwin_zoom175},
   {"imgwin_zoom200",             D_STRING, "9",          &akey.imgwin_zoom200},
   {NULL, D_NULL, NULL, NULL}
};

ConfParam keyprefs_thumbwin[] = {
   {"thumbwin_disp_mode[0]",      D_STRING, "<alt>1",     &akey.thumbwin_disp_mode[0]},
   {"thumbwin_disp_mode[1]",      D_STRING, "<alt>2",     &akey.thumbwin_disp_mode[1]},
   {"thumbwin_disp_mode[2]",      D_STRING, "<alt>3",     &akey.thumbwin_disp_mode[2]},
   {"thumbwin_disp_mode[3]",      D_STRING, "<alt>4",     &akey.thumbwin_disp_mode[3]},
   {"thumbwin_disp_mode[4]",      D_STRING, "<alt>5",     &akey.thumbwin_disp_mode[4]},
   {"thumbwin_disp_mode[5]",      D_STRING, "<alt>6",     &akey.thumbwin_disp_mode[5]},
   {"thumbwin_disp_mode[6]",      D_STRING, "<alt>7",     &akey.thumbwin_disp_mode[6]},
   {"thumbwin_disp_mode[7]",      D_STRING, "<alt>8",     &akey.thumbwin_disp_mode[7]},
   {"thumbwin_disp_mode[8]",      D_STRING, "<alt>9",     &akey.thumbwin_disp_mode[8]},
   {"thumbwin_disp_mode[9]",      D_STRING, "<alt>0",     &akey.thumbwin_disp_mode[9]},
   {"thumbwin_disp_mode[10]",     D_STRING, NULL,         &akey.thumbwin_disp_mode[10]},
   {"thumbwin_disp_mode[11]",     D_STRING, NULL,         &akey.thumbwin_disp_mode[11]},
   {"thumbwin_disp_mode[12]",     D_STRING, NULL,         &akey.thumbwin_disp_mode[12]},
   {"thumbwin_disp_mode[13]",     D_STRING, NULL,         &akey.thumbwin_disp_mode[13]},
   {"thumbwin_disp_mode[14]",     D_STRING, NULL,         &akey.thumbwin_disp_mode[14]},
   {"thumbwin_disp_mode[15]",     D_STRING, NULL,         &akey.thumbwin_disp_mode[15]},

   {NULL, D_NULL, NULL, NULL}
};


static PrefsSection conf_sections [] = {
   {"Common",           param_common},
   {"Startup",          param_startup},
   {"Image View",       param_imageview},
   {"Thumbnail View",   param_thumbview},
   {"Thumbnail Album",  param_thumbalbum},
   {"Directory View",   param_dirview},
   {"Preview",          param_preview},
   {"Cache",            param_cache},
   {"Comment",          param_comment},
   {"Slide Show",       param_slideshow},
   {"Search",           param_search},
   {"Drag and Drop",    param_dnd},
   {"Wallpaper",        param_wallpaper},
   {"External Program", param_progs},
   {"Plugin",           param_plugin},
   {NULL, NULL},
};


static PrefsSection keyconf_sections [] = {
   {"Common",           keyprefs_common},
   {"Image Window",     keyprefs_imgwin},
   {"Thumbnail Window", keyprefs_thumbwin},
   {NULL, NULL},
};


static PrefsFile conf_files [] = {
   {GIMV_RC,         conf_sections},
   {GIMV_KEYCONF_RC, keyconf_sections},
   {NULL, NULL},
};


/* the default of a key of ~/.gimv/keyconf (field: &akey.xxx); NULL for
 * none */
const gchar *
prefs_key_default (gchar **field)
{
   gint i, j;

   for (i = 0; keyconf_sections[i].section_name; i++) {
      ConfParam *param = keyconf_sections[i].param;
      for (j = 0; param[j].keyname; j++)
         if (param[j].data == (gpointer) field) return param[j].default_val;
   }
   return NULL;
}


/*
 *  store_config:
 *     @ Convert config data string to eache data type and store to memory.
 *
 *  data   : Pointer to memory chunk to store data.
 *  val    : Data value string.
 *  type   : Data type to convert.
 */
static void
store_config (gpointer data, gchar *val, DataType type)
{
   switch (type) {
   case D_STRING:
      g_free (*((gchar **)data));
      if (!val)
         *((gchar **) data) = NULL;
      else
         *((gchar **) data) = g_strdup(val);
      break;
   case D_INT:
      if (!val) break;
      *((gint *) data) =  atoi(val);
      break;
   case D_FLOAT:
      if (!val) break;
      *((gfloat *) data) =  atof(val);
      break;
   case D_BOOL:
      if (!val) break;
      if (!g_ascii_strcasecmp (val, "TRUE"))
         *((gboolean *) data) = TRUE;
      else
         *((gboolean *) data) = FALSE;
      break;
   case D_ENUM:
      if (!val) break;
      *((gint *) data) =  atoi(val);
      break;
   default:
      break;
   }
}


/*
 *  prefs_load_config_default:
 *     @ Load default config.
 */
static void
prefs_load_config_default (PrefsSection *sections)
{
   gint i, j;

   for (j = 0; sections[j].section_name; j++) {
      ConfParam *param = sections[j].param;
      for (i = 0; param[i].keyname; i++)
         store_config (param[i].data, param[i].default_val, param[i].data_type);
   }
   return;
}


/*
 *  prefs_load_rc:
 *     @ Load config from disk.
 */
static void
prefs_load_rc (gchar *filename, PrefsSection *sections)
{
   gchar rcfile[MAX_PATH_LEN];
   FILE *gimvrc;
   gchar buf[BUF_SIZE];
   gchar **pair;
   gint i, j;

   prefs_load_config_default (sections);

   g_snprintf (rcfile, MAX_PATH_LEN, "%s/%s/%s",
               getenv("HOME"), GIMV_RC_DIR, filename);

   gimvrc = fopen(rcfile, "r");
   if (!gimvrc) {
      gchar *tmpstr;

      g_warning (_("Can't open rc file: %s\n"
                   "Using the default settings..."), rcfile);

      tmpstr = conf.scripts_search_dir_list;
      conf.scripts_search_dir_list
         = g_strconcat (conf.scripts_search_dir_list,
                        ",", getenv("HOME"), "/",  GIMV_RC_DIR, "/scripts",
                        NULL);
      g_free (tmpstr);

      return;
   }

   while (fgets (buf, sizeof(buf), gimvrc)) {
      if (buf[0] == '[' || buf[0] == '\n')
         continue;

      g_strstrip (buf);

      pair = g_strsplit (buf, "=", 2);
      if (pair[0]) g_strstrip(pair[0]);
      if (pair[1]) g_strstrip(pair[1]);

      for (j = 0; sections[j].section_name; j++) {
         ConfParam *param = sections[j].param;
         for (i = 0; param[i].keyname; i++) {
            if (!g_ascii_strcasecmp (param[i].keyname, pair[0])) {
               store_config (param[i].data, pair[1], param[i].data_type);
               break;
            }
         }
      }
      g_strfreev (pair);
   }

   fclose (gimvrc);
}


/* a button (button_id) with a modifier (mod_id) of the string of the mouse
 * buttons given num when it does nothing (0) */
static void
prefs_mouse_set_if_none (gchar **string, gint button_id, gint mod_id, gint num)
{
   gchar **buttons, **mods;
   gint i;

   if (!string || !*string) return;
   if (prefs_mouse_get_num (button_id, mod_id, *string) != 0) return;

   buttons = g_strsplit (*string, ";", -1);
   if ((gint) g_strv_length (buttons) > button_id) {
      GString *b = g_string_new (NULL);

      mods = g_strsplit (buttons[button_id], ",", -1);
      for (i = 0; i < 4; i++) {
         gint v = 0;
         if (i < (gint) g_strv_length (mods)) v = atoi (g_strstrip (mods[i]));
         if (i == mod_id) v = num;
         g_string_append_printf (b, "%s%d", i ? "," : (button_id ? " " : ""), v);
      }
      g_strfreev (mods);
      g_free (buttons[button_id]);
      buttons[button_id] = g_string_free (b, FALSE);
      g_free (*string);
      *string = g_strjoinv (";", buttons);
   }
   g_strfreev (buttons);
}


void
prefs_load_config (void)
{
   gint i;

   for (i = 0; conf_files[i].filename; i++)
      prefs_load_rc (conf_files[i].filename, conf_files[i].sections);

   /* GTK4 port: the old default "mozilla %s" -> the desktop's browser */
   if (conf.web_browser && !strcmp (conf.web_browser, "mozilla %s")) {
      g_free (conf.web_browser);
      conf.web_browser = g_strdup ("xdg-open %s");
   }

   /* GTK4 port: the old wallpaper menu launched programs that are gone */
   if (conf.wallpaper_menu
       && !strcmp (conf.wallpaper_menu, WALLPAPER_MENU_OLD_DEFAULT))
   {
      g_free (conf.wallpaper_menu);
      conf.wallpaper_menu = g_strdup (WALLPAPER_MENU_DEFAULT);
   }

   /* the loupe: Ctrl and the left button, once, where they do nothing */
   if (!conf.mouse_loupe_added) {
      prefs_mouse_set_if_none (&conf.imgview_mouse_button, 1, 2, IMGVIEW_MOUSE_LOUPE);
      prefs_mouse_set_if_none (&conf.preview_mouse_button, 1, 2, PREVIEW_MOUSE_LOUPE);
      conf.mouse_loupe_added = TRUE;
   }

   gimv_plugin_prefs_read_files ();
}


/*
 *  prefs_save_rc:
 *     @ Save config to disk.
 */
static void
prefs_save_rc (gchar *filename, PrefsSection *sections)
{
   gchar dir[MAX_PATH_LEN], rcfile[MAX_PATH_LEN];
   FILE *gimvrc;
   gint i, j;
   gchar *bool_str;
   struct stat st;

   g_snprintf (dir, MAX_PATH_LEN, "%s/%s", getenv("HOME"), GIMV_RC_DIR);

   if (stat(dir, &st)) {
      mkdir(dir, S_IRWXU);
      g_warning (_("Directory \"%s\" not found. Creating it..."), dir);
   } else {
      if (!S_ISDIR(st.st_mode)) {
         g_warning (_("\"%s\" found, but it's not a directory. Not creating it."), dir);
         return;
      }
   }

   g_snprintf (rcfile, MAX_PATH_LEN, "%s/%s/%s", getenv("HOME"),
               GIMV_RC_DIR, filename);
   gimvrc = fopen (rcfile, "w");
   if (!gimvrc) {
      g_warning (_("Can't open rc file for writing."));
      return;
   }

   for (j = 0; sections[j].section_name; j++) {
      ConfParam *param = sections[j].param;
      fprintf (gimvrc, "[%s]\n", sections[j].section_name);
      for (i = 0; param[i].keyname; i++) {
         switch (param[i].data_type) {
         case D_STRING:
            if (!*(gchar **) param[i].data)
               fprintf (gimvrc, "%s=\n", param[i].keyname);
            else
               fprintf (gimvrc, "%s=%s\n", param[i].keyname,
                        *(gchar **) param[i].data);
            break;
         case D_INT:
            fprintf (gimvrc, "%s=%d\n", param[i].keyname,
                     *((gint *) param[i].data));
            break;
         case D_FLOAT:
            fprintf (gimvrc, "%s=%f\n", param[i].keyname,
                     *((gfloat *) param[i].data));
            break;
         case D_BOOL:
            if (*((gboolean *)param[i].data))
               bool_str = "TRUE";
            else
               bool_str = "FALSE";
            fprintf (gimvrc, "%s=%s\n", param[i].keyname, bool_str);
            break;
         case D_ENUM:
            fprintf (gimvrc, "%s=%d\n", param[i].keyname,
                     *((gint *) param[i].data));
            break;
         default:
            break;
         }
      }
      fprintf (gimvrc, "\n");
   }

   fclose (gimvrc);
}


void
prefs_save_config (void)
{
   gint i;

   for (i = 0; conf_files[i].filename; i++)
      prefs_save_rc (conf_files[i].filename, conf_files[i].sections);

   gimv_plugin_prefs_write_files ();
}


/*
 *  The mouse button settings are groups separated by ';' (double click of
 *  button 1, buttons 1 to 5, button 8 and button 9; settings saved by older
 *  versions have only the first six), each with the action numbers for no
 *  modifier, Shift, Control and Alt (negative: on release).
 */
gint
prefs_mouse_get_num (gint button_id, gint mod_id, const gchar *string)
{
   gint num = 0;
   gchar **buttons, **mods;

   g_return_val_if_fail (button_id >= 0 && button_id < PREFS_MOUSE_BUTTON_IDS, 0);
   g_return_val_if_fail (mod_id >= 0 && mod_id < 4, 0);
   g_return_val_if_fail (string, 0);

   buttons = g_strsplit (string, ";", PREFS_MOUSE_BUTTON_IDS);
   if (!buttons) return 0;

   if ((gint) g_strv_length (buttons) > button_id) {
      mods = g_strsplit (buttons[button_id], ",", 4);
      if (mods && (gint) g_strv_length (mods) > mod_id) {
         g_strstrip (mods[mod_id]);
         num = atoi (mods[mod_id]);
      }
      g_strfreev (mods);
   }

   g_strfreev (buttons);

   return num;
}


gint
prefs_mouse_get_num_from_event (GimvEventButton *event, const gchar *string)
{
   gint bid = 1, mid = 0;
   g_return_val_if_fail (event, 0);

   /* get button id */
   if(event->type == GIMV_2BUTTON_PRESS && event->button == 1)
      bid = 0;
   else if (event->button >= 1 && event->button <= 5)
      bid = event->button;
   else if (event->button == 8)   /* side button "back" */
      bid = 6;
   else if (event->button == 9)   /* side button "forward" */
      bid = 7;
   else
      return 0;

   /* get modifier id */
   if (event->state & GDK_SHIFT_MASK)
      mid = 1;
   else if (event->state & GDK_CONTROL_MASK)
      mid = 2;
   else if (event->state & GDK_ALT_MASK)
      mid = 3;
   else
      mid = 0;

   return prefs_mouse_get_num (bid, mid, string);
}


/*
 *  The renderer of GTK chosen in the preferences: GSK_RENDERER, before the
 *  first window is drawn (GTK reads it once).  A GSK_RENDERER given when
 *  gimv starts is kept.  With the GL renderer, in some environments a part
 *  of a text changed was left from the one before until it was drawn again
 *  (the tops of the letters); cairo draws it right.
 */
/* the renderer made (a window realized): GSK_RENDERER taken away again, not
   to be given to the programs gimv starts */
static gboolean
renderer_env_unset (gpointer data)
{
   GListModel *toplevels = gtk_window_get_toplevels ();
   guint i, n = g_list_model_get_n_items (toplevels);
   gboolean made = FALSE;

   for (i = 0; i < n && !made; i++) {
      GtkWidget *w = g_list_model_get_item (toplevels, i);
      made = gtk_widget_get_realized (w);
      g_object_unref (w);
   }
   if (!made) return G_SOURCE_CONTINUE;
   g_unsetenv ("GSK_RENDERER");
   return G_SOURCE_REMOVE;
}


void
prefs_apply_renderer (void)
{
   const gchar *name = NULL;

   if (g_getenv ("GSK_RENDERER")) return;     /* given: it comes first */
   switch (conf.renderer) {
   case GIMV_RENDERER_CAIRO: name = "cairo"; break;
   case GIMV_RENDERER_GL:    name = "gl";    break;   /* the GL renderer (what X11 gets by itself) */
   default:                  return;
   }
   g_setenv ("GSK_RENDERER", name, TRUE);
   g_timeout_add (200, renderer_env_unset, NULL);
}
