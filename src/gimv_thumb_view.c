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
 * $Id: gimv_thumb_view.c,v 1.17 2004/12/20 11:07:31 makeinu Exp $
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gimv_bookmark.h"
#include "gimageview.h"

#include "charset.h"
#include "dirview.h"
#include "dnd.h"
#include "fileload.h"
#include "fileutil.h"
#include "gfileutil.h"
#include "gtk2-compat.h"
#include "gtk_prop.h"
#include "gtkutils.h"
#include "gimv_comment_view.h"
#include "gimv_dupl_win.h"
#include "gimv_image.h"
#include "gimv_image_win.h"
#include "gimv_scrolled.h"
#include "gimv_thumb.h"
#include "gimv_thumb_async.h"
#include "gimv_thumb_cache.h"
#include "gimv_bookmark_edit.h"
#include "gimv_thumb_view.h"
#include "gimv_tiff_pages.h"
#include "gimv_rename_files.h"
#include "gimv_books.h"
#ifdef ENABLE_INDEX
#include "gimv_index_tags.h"
#endif
#include "gimv_thumb_win.h"
#include "menu.h"
#include "gimv_print.h"
#include "gimv_resize_dialog.h"
#include "gimv_join_dialog.h"
#include "prefs.h"

#ifdef ENABLE_EXIF
#   include "exif_view.h"
#endif /* ENABLE_EXIF */


typedef enum
{
   ACTION_NONE,
   ACTION_POPUP,
   ACTION_OPEN_AUTO,
   ACTION_OPEN_AUTO_FORCE,
   ACTION_OPEN_IN_PREVIEW,
   ACTION_OPEN_IN_PREVIEW_FORCE,
   ACTION_OPEN_IN_NEW_WIN,
   ACTION_OPEN_IN_SHARED_WIN,
   ACTION_OPEN_IN_SHARED_WIN_FORCE,
   ACTION_OPEN_FOLDER                /* a collection: the folder of the image */
} ButtonActionType;


struct GimvThumbViewPriv_Tag
{
   gchar               *dirname;   /* store dir name if mode is dirmode */

   /* how this tab is sorted (gimv_thumb_view_tab_sort ()) */
   gboolean             sort_set;
   gboolean             sort_chosen;   /* in this tab (not the default) */
   GimvSortItem         sort_item;
   GimvSortFlag         sort_flags;

   /* the thumbnails whose stat is read later (info -> thumb): a folder
      listed in a thread, the names first */
   GHashTable          *stat_later;
   FRArchive           *archive;

   /* list of relation to other object */
   GList               *related_image_view;
   GList               *related_dupl_win;

   /* for mouse event */
   gint                 button_2pressed_queue; /* attach an action to
                                                  button release event */

   /* position of each thumbnail in thumblist (built when asked, dropped
    * when the list changes): with tens of thousands of thumbnails the
    * views must not walk the list for every one of them */
   GPtrArray           *index_array;   /* position -> GimvThumb */
   GHashTable          *index_table;   /* GimvThumb -> position + 1 */
   gboolean             clearing;      /* in gimv_thumb_view_clear () */

   /* windowed: only the thumbnails near the visible part are loaded, the
    * ones far from it are dropped (large collections from the image
    * index) */
   gboolean             windowed;
   guint                focus_idle;     /* gimv_thumb_view_focus_changed () */
   ThumbLoadType        load_type;
   gboolean             window_started; /* load_type is set: the list is
                                            being (or was) loaded */
   GHashTable          *loaded;        /* GimvThumb (loaded) */
   guint                window_timeout;
   guint                window_idle;
   gint                 win_first, win_last, win_lo, win_hi, win_step;
   gint                 win_head, win_tail;   /* the ends of the list */
   gboolean             async_wait;  /* too many made in threads: wait for them */

   /* "Update All Thumbnails": made again from the images, those near the
    * view first (by the window), then the rest in the background, which
    * are not kept (the cache is written) */
   GHashTable          *recreate;      /* GimvThumb still to make again */
   gchar               *resumed;       /* the book gone on with (once a tab) */
   gint                 resume_waits;
   gchar               *anchor;        /* after a reload, the image to show
                                          again where the view was (path) */
   gint64               anchor_until;  /* given up then (monotonic) */
   gboolean             anchor_whole;  /* the anchor all on screen at the end
                                          (not only a part of it) */
   guint                recreate_total;
   gint                 recreate_pos;  /* the background's place in the list */
};


static void gimv_thumb_view_destroy    (GimvObject     *object);
static void window_request             (GimvThumbView  *tv,
                                        guint           delay_ms);
static void window_stop                (GimvThumbView  *tv);


/* callback functions */
static void   cb_open_image            (GimvThumbView  *tv,
                                        GimvThumbViewOpenImageType action,
                                        GimvMenuItem      *menuitem);
static void       cb_open_folder         (GimvThumbView  *tv,
                                          guint           action,
                                          GimvMenuItem   *menuitem);
static void   cb_open_image_by_external(GimvMenuItem   *menuitem,
                                        GimvThumbView  *tv);
static void   cb_open_image_by_script  (GimvMenuItem   *menuitem,
                                        GimvThumbView  *tv);
static void   cb_recreate_thumbnail    (GimvThumbView  *tv,
                                        guint           action,
                                        GimvMenuItem      *menuitem);
static void   cb_remove_thumbnail      (GimvThumbView  *tv,
                                        guint           action,
                                        GimvMenuItem      *menuitem);
static void   cb_file_property         (GimvThumbView  *tv,
                                        guint           action,
                                        GimvMenuItem      *menuitem);
#ifdef ENABLE_EXIF
static void   cb_exif                  (GimvThumbView  *tv,
                                        guint           action,
                                        GimvMenuItem      *menuitem);
#endif /* ENABLE_EXIF */
static void   cb_edit_comment          (GimvThumbView  *tv,
                                        guint           action,
                                        GimvMenuItem      *menuitem);
#ifdef ENABLE_INDEX
static void   cb_edit_tags             (GimvThumbView  *tv,
                                        guint           action,
                                        GimvMenuItem   *menuitem);
static void   cb_find_same             (GimvThumbView  *tv,
                                        guint           action,
                                        GimvMenuItem   *menuitem);
#endif
static void   cb_print                 (GimvThumbView  *tv,
                                        guint           action,
                                        GimvMenuItem      *menuitem);
static void   cb_file_operate          (GimvThumbView  *tv,
                                        FileOperateType type,
                                        GimvMenuItem      *widget);
static void   cb_names_utf8            (GimvThumbView  *tv,
                                        guint           action,
                                        GimvMenuItem   *menuitem);
static void   cb_rename_file           (GimvThumbView  *tv,
                                        guint           action,
                                        GimvMenuItem      *menuitem);
static void   cb_remove_file           (GimvThumbView  *tv,
                                        guint           action,
                                        GimvMenuItem      *menuitem);
static void   cb_dupl_win_destroy      (GtkWidget      *window,
                                        GimvThumbView  *tv);
static void   cb_thumbview_scrollbar_value_changed
                                       (GtkWidget      *widget,
                                        GimvThumbView  *tv);


/* compare functions */
static int comp_func_spel  (gconstpointer data1,
                            gconstpointer data2);
static int comp_func_size  (gconstpointer data1,
                            gconstpointer data2);
static int comp_func_atime (gconstpointer data1,
                            gconstpointer data2);
static int comp_func_mtime (gconstpointer data1,
                            gconstpointer data2);
static int comp_func_ctime (gconstpointer data1,
                            gconstpointer data2);
static int comp_func_type  (gconstpointer data1,
                            gconstpointer data2);
static int comp_func_width (gconstpointer data1,
                            gconstpointer data2);
static int comp_func_height(gconstpointer data1,
                            gconstpointer data2);
static int comp_func_date  (gconstpointer data1,
                             gconstpointer data2);
static int comp_func_area  (gconstpointer data1,
                            gconstpointer data2);

/* other private functions */
static void       gimv_thumb_view_append_thumb_data(GimvThumbView  *tv,
                                                    GimvThumb      *thumb);
static void       gimv_thumb_view_remove_thumb_data(GimvThumbView  *tv,
                                                    GimvThumb      *thumb);
static gchar     *get_uri_list                     (GList          *thumblist);
static void       gimv_thumb_view_button_action    (GimvThumbView  *tv,
                                                    GimvThumb      *thumb,
                                                    GimvEventButton *event,
                                                    gint            num);
static GtkWidget *create_progs_submenu             (GimvThumbView  *tv);
static GtkWidget *create_scripts_submenu           (GimvThumbView  *tv);
static void       gimv_thumb_view_reset_load_priority
                                                   (GimvThumbView  *tv);
static void       gimv_thumb_view_set_scrollbar_callback
                                                   (GimvThumbView *tv);
static void       gimv_thumb_view_remove_scrollbar_callback
                                                   (GimvThumbView *tv);
static GCompareFunc
                  gimv_thumb_view_get_compare_func(GimvThumbView *tv,
                                                    gboolean      *reverse);


/* reference popup menu for each thumbnail */
static void cb_bookmark (GimvThumbView *tv, guint action, GimvMenuItem *menuitem);
static void cb_copy_path (GimvThumbView *tv, guint action, GimvMenuItem *menuitem);
static void cb_save_smaller (GimvThumbView *tv, guint action, GimvMenuItem *menuitem);
static void cb_join_images  (GimvThumbView *tv, guint action, GimvMenuItem *menuitem);

static GimvMenuEntry thumb_button_popup_items [] =
{
   {N_("/_Open"),                     NULL,  cb_open_image,    GIMV_THUMB_VIEW_OPEN_IMAGE_AUTO,        NULL},
   {N_("/Open in New _Window"),       NULL,  cb_open_image,    GIMV_THUMB_VIEW_OPEN_IMAGE_NEW_WIN,     NULL},
   {N_("/Open the _First Page in New Window"), NULL, cb_open_image, GIMV_THUMB_VIEW_OPEN_IMAGE_FIRST_PAGE, NULL},
   {N_("/Open in S_hared Window"),    NULL,  cb_open_image,    GIMV_THUMB_VIEW_OPEN_IMAGE_SHARED_WIN,  NULL},
   {N_("/Open the _Folder"),          NULL,  cb_open_folder,   0,           NULL},
#ifdef ENABLE_INDEX
   {N_("/Fin_d the Same Files"),      NULL,  cb_find_same,     0,           NULL},
#endif
   {N_("/Open in Ex_ternal Program"), NULL,  NULL,             0,           "<Branch>"},
   {N_("/_Scripts"),                  NULL,  NULL,             0,           "<Branch>"},
   {N_("/---"),                       NULL,  NULL,             0,           "<Separator>"},
   {N_("/_Update Thumbnail"),         NULL,  cb_recreate_thumbnail,  0,     NULL},
   {N_("/Remo_ve from List"),         NULL,  cb_remove_thumbnail,    0,     NULL},
   {N_("/---"),                       NULL,  NULL,             0,           "<Separator>"},
   {N_("/Pr_int..."),                 NULL,  cb_print,         0,           NULL},
   {N_("/_Properties..."),              NULL,  cb_file_property, 0,           NULL},
   {N_("/Copy P_ath"),                NULL,  cb_copy_path,     0,           NULL},
#ifdef ENABLE_EXIF
   {N_("/Show E_XIF Data..."),        NULL,  cb_exif,          0,           NULL},
#endif
   {N_("/_Edit Comment..."),          NULL,  cb_edit_comment,  0,           NULL},
#ifdef ENABLE_INDEX
   {N_("/Edit Ta_gs..."),             NULL,  cb_edit_tags,     0,           NULL},
#endif
   {N_("/Boo_kmark..."),              NULL,  cb_bookmark,      0,           NULL},
   {N_("/---"),                       NULL,  NULL,             0,           "<Separator>"},
   {N_("/Re_name..."),                NULL,  cb_rename_file,   0,           NULL},
   {N_("/File Names to _UTF-8..."),   NULL,  cb_names_utf8,    0,           NULL},
   {N_("/_Copy Files To..."),         NULL,  cb_file_operate,  FILE_COPY,   NULL},
   {N_("/_Move Files To..."),         NULL,  cb_file_operate,  FILE_MOVE,   NULL},
   {N_("/_Link Files To..."),         NULL,  cb_file_operate,  FILE_LINK,   NULL},
   {N_("/Save S_maller..."),          NULL,  cb_save_smaller,  0,           NULL},
   {N_("/_Join Images..."),           NULL,  cb_join_images,   0,           NULL},
   {N_("/_Remove Files..."),           NULL,  cb_remove_file,   0,           NULL},
   {NULL, NULL, NULL, 0, NULL},
};


static GList   *GimvThumbViewList = NULL;

static GimvObjectClass *parent_class = NULL;

static guint    total_tab_count = 0;

static guint    button = 0;
static gboolean pressed = FALSE;
static gboolean dragging = FALSE;
static gint     drag_start_x = 0;
static gint     drag_start_y = 0;



/****************************************************************************
 *
 *  Plugin Management
 *
 ****************************************************************************/
static GList                *plugin_list = NULL;
static GHashTable           *modes_table = NULL;
static gchar               **mode_labels = NULL;
extern GimvThumbViewPlugin   thumbalbum_modes[];
extern gint                  thumbalbum_modes_num;

gint
gimv_thumb_view_label_to_num(const gchar *label)
{
   GimvThumbViewPlugin *view, *default_view;
   gint pos;

   g_return_val_if_fail (modes_table, 0);

   if (!label || !*label) return 0;

   view = g_hash_table_lookup (modes_table, label);

   if (!view) {
      default_view = g_hash_table_lookup (modes_table,
                                          GIMV_THUMB_VIEW_DEFAULT_SUMMARY_MODE);
      g_return_val_if_fail (view && default_view, 0);
      pos = g_list_index (plugin_list, view);
   } else {
      pos = g_list_index (plugin_list, view);
   }

   if (pos < 0)
      return 0;
   else
      return pos;
}


const gchar *
gimv_thumb_view_num_to_label (gint num)
{
   GimvThumbViewPlugin *view;

   view = g_list_nth_data (plugin_list, num);
   g_return_val_if_fail (view, NULL);

   return view->label;
}


GList *
gimv_thumb_view_get_summary_mode_list (void)
{
   gint i;

   if (!modes_table)
      modes_table = g_hash_table_new (g_str_hash, g_str_equal);

   if (!plugin_list) {
      for (i = 0; i < thumbalbum_modes_num; i++) {
         g_hash_table_insert (modes_table,
                              (gpointer) thumbalbum_modes[i].label,
                              &thumbalbum_modes[i]);
         plugin_list = g_list_append (plugin_list, &thumbalbum_modes[i]);
      }
   }

   return plugin_list;
}


gchar **
gimv_thumb_view_get_summary_mode_labels (gint *length_ret)
{
   gint i, num;
   gchar **labels;
   GList *list;

   gimv_thumb_view_get_summary_mode_list ();
   g_return_val_if_fail (plugin_list, NULL);

   if (mode_labels) {
      *length_ret = g_strv_length (mode_labels);
      return mode_labels;
   }

   num = *length_ret = g_list_length (plugin_list);
   g_return_val_if_fail (num > 0, NULL);

   mode_labels = labels = g_new0 (gchar *, num + 1);
   list = plugin_list;
   for (i = 0; list && i < num; i++) {
      GimvThumbViewPlugin *view = list->data;
      if (!view) {
         g_free (labels);
         return NULL;
      }
      labels[i] = g_strdup (view->label);
      list = g_list_next (list);
   }
   labels[num] = NULL;

   return labels;
}


static gint
comp_func_priority (GimvThumbViewPlugin *plugin1,
                    GimvThumbViewPlugin *plugin2)
{
   g_return_val_if_fail (plugin1, 1);
   g_return_val_if_fail (plugin2, -1);

   return plugin1->priority_hint - plugin2->priority_hint;
}


gboolean
gimv_thumb_view_plugin_regist (const gchar *plugin_name,
                               const gchar *module_name,
                               gpointer impl,
                               gint     size)
{
   GimvThumbViewPlugin *plugin = impl;

   g_return_val_if_fail (module_name, FALSE);
   g_return_val_if_fail (plugin, FALSE);
   g_return_val_if_fail (size > 0, FALSE);
   g_return_val_if_fail (plugin->if_version == GIMV_THUMBNAIL_VIEW_IF_VERSION,
                         FALSE);
   g_return_val_if_fail (plugin->label, FALSE);

   if (!plugin_list)
      gimv_thumb_view_get_summary_mode_list();

   g_hash_table_insert (modes_table,
                        (gpointer) plugin->label,
                        plugin);
   plugin_list = g_list_append (plugin_list, plugin);
   plugin_list = g_list_sort (plugin_list,
                              (GCompareFunc) comp_func_priority);

   return TRUE;
}


/******************************************************************************
 *
 *   Callback functions.
 *
 ******************************************************************************/
static void
cb_open_image (GimvThumbView *tv, GimvThumbViewOpenImageType action,
               GimvMenuItem *menuitem)
{
   GimvThumb *thumb;
   GList *thumblist, *node;
   gint listnum;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   thumblist = gimv_thumb_view_get_selection_list (tv);
   if (!thumblist) return;

   listnum = g_list_length (thumblist);

   if (action == GIMV_THUMB_VIEW_OPEN_IMAGE_SHARED_WIN) {
      thumb = thumblist->data;
      gimv_thumb_view_open_image (tv, thumb, action);
   } else {
      FilesLoader *files;

      files = files_loader_new ();
      if (listnum > 2)
         files_loader_create_progress_window (files);
      node = thumblist;

      while (node) {
         gint pos;
         gfloat progress;
         gchar buf[32];

         thumb = node->data;
         node = g_list_next (node);

         if (files->status == CANCEL || files->status == STOP) break;

         gimv_thumb_view_open_image (tv, thumb, action);

         pos = g_list_position (thumblist, node) + 1;
         progress = (gfloat) pos / (gfloat) listnum;
         g_snprintf (buf, 32, "%d/%d files", pos, listnum);
         files_loader_progress_update (files, progress, buf);
      }

      files_loader_destroy_progress_window (files);
      files_loader_delete (files);
   }

   g_list_free (thumblist);
}


/* the thumbnail the user means: the focused one if it is selected, or
   the first selected */
static GimvThumb *
chosen_thumb (GimvThumbView *tv)
{
   GimvThumb *focus = gimv_thumb_view_get_focus (tv), *thumb = NULL;
   GList *list = gimv_thumb_view_get_selection_list (tv);

   if (focus && g_list_find (list, focus))
      thumb = focus;
   else if (list)
      thumb = list->data;
   g_list_free (list);
   return thumb;
}


/* open the folder of the image "path" in a tab of tw, the image selected
   there (the folder of an image of a collection) */
void
gimv_thumb_view_open_folder_of (GimvThumbWin *tw, const gchar *path)
{
   GimvThumbView *dir_tv;
   gchar *dir, *dir_slash;
   GList *node;

   g_return_if_fail (path && *path);
   if (files_loader_query_loading ()) return;

   dir = g_path_get_dirname (path);
   dir_slash = g_str_has_suffix (dir, "/") ? g_strdup (dir) : g_strconcat (dir, "/", NULL);

   open_dir_images (dir, tw, NULL, LOAD_CACHE, SCAN_SUB_DIR_NONE);

   /* the tab is made (or was already there): select the image */
   dir_tv = gimv_thumb_view_find_opened_dir (dir_slash);
   if (dir_tv) {
      for (node = dir_tv->thumblist; node; node = g_list_next (node)) {
         GimvThumb *t = node->data;
         if (t && t->info && !g_strcmp0 (gimv_image_info_get_path (t->info), path)) {
            gimv_thumb_view_set_selection_all (dir_tv, FALSE);
            gimv_thumb_view_set_selection (t, TRUE);
            gimv_thumb_view_set_focus (dir_tv, t);
            /* a tab just made is not laid out yet, and the scroll of
               set_focus () is lost: scrolled to it once it is */
            gimv_thumb_view_set_anchor_whole (dir_tv, path);
            /* shown in the preview too, as a click on it */
            if (tw->show_preview)
               gimv_thumb_view_open_image (dir_tv, t, GIMV_THUMB_VIEW_OPEN_IMAGE_PREVIEW);
            break;
         }
      }
   }
   g_free (dir_slash);
   g_free (dir);
}


static void
cb_open_folder (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   GimvThumb *thumb;
   gchar *path;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   thumb = chosen_thumb (tv);
   if (!GIMV_IS_THUMB (thumb) || !thumb->info
       || gimv_image_info_is_in_archive (thumb->info))
      return;

   /* the thumbnail may go with the list: keep the path */
   path = g_strdup (gimv_image_info_get_path (thumb->info));
   gimv_thumb_view_open_folder_of (tv->tw, path);
   g_free (path);
}


static void
cb_open_image_by_external (GimvMenuItem *menuitem, GimvThumbView *tv)
{
   GimvThumb *thumb;
   GList *thumblist, *node;
   guint action;
   gchar *user_cmd, *cmd = NULL, *tmpstr = NULL, **pair;
   gboolean show_dialog = FALSE;

   g_return_if_fail (menuitem && GIMV_IS_THUMB_VIEW (tv));

   thumblist = node = gimv_thumb_view_get_selection_list (tv);
   if (!thumblist) return;

   action = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (menuitem), "num"));

   /* find command */
   if (action < sizeof (conf.progs) / sizeof (conf.progs[0])) {
      pair = g_strsplit (conf.progs[action], ",", 3);
      if (!pair[1]) {
         g_strfreev (pair);
         return;
      } else {
         cmd = g_strdup (pair[1]);
      }
      if (pair[2] && !g_ascii_strcasecmp (pair[2], "TRUE"))
         show_dialog = TRUE;
      g_strfreev (pair);
   } else {
      return;
   }

   /* create command string */
   while (node) {
      thumb = node->data;
      tmpstr = g_strconcat (cmd, " ",
                            "\"", gimv_image_info_get_path (thumb->info), "\"",
                            NULL);
      g_free (cmd);
      cmd = tmpstr;
      node = g_list_next (node);
   }
   tmpstr = g_strconcat (cmd, " &", NULL);
   g_free (cmd);
   cmd = tmpstr;
   tmpstr = NULL;

   tmpstr = cmd;
   cmd = charset_to_internal (cmd,
                              conf.charset_filename,
                              conf.charset_auto_detect_fn,
                              conf.charset_filename_mode);
   g_free (tmpstr);
   tmpstr = NULL;

   if (show_dialog) {
      user_cmd = gtkutil_popup_textentry (_("Execute command"),
                                          _("Please enter options:"),
                                          cmd, NULL, 400,
                                          TEXT_ENTRY_AUTOCOMP_PATH
                                          | TEXT_ENTRY_WRAP_ENTRY
                                          | TEXT_ENTRY_CURSOR_TOP,
                                          GTK_WINDOW (tv->tw));
   } else {
      user_cmd = g_strdup (cmd);
   }
   g_free (cmd);
   cmd = NULL;

   /* exec command */
   if (user_cmd) {
      tmpstr = user_cmd;
      user_cmd = charset_internal_to_locale (user_cmd);
      g_free (tmpstr);
      tmpstr = NULL;
      system (user_cmd);
      g_free (user_cmd);
   }

   g_list_free (thumblist);
}


static void
cb_open_image_by_script (GimvMenuItem *menuitem, GimvThumbView *tv)
{
   GimvThumb *thumb;
   GList *thumblist, *node;
   gchar *script, *cmd = NULL, *tmpstr = NULL, *user_cmd;

   g_return_if_fail (menuitem && GIMV_IS_THUMB_VIEW (tv));

   thumblist = node = gimv_thumb_view_get_selection_list (tv);
   if (!thumblist) return;

   script = g_object_get_data (G_OBJECT (menuitem), "script");
   if (!script || !script || !isexecutable (script)) goto ERROR;

   cmd = g_strdup (script);

   /* create command string */
   while (node) {
      thumb = node->data;
      tmpstr = g_strconcat (cmd, " ",
                            "\"", gimv_image_info_get_path (thumb->info), "\"",
                            NULL);
      g_free (cmd);
      cmd = tmpstr;
      node = g_list_next (node);
   }
   tmpstr = g_strconcat (cmd, " &", NULL);
   g_free (cmd);
   cmd = tmpstr;
   tmpstr = NULL;

   {
      tmpstr = cmd;
      cmd = charset_to_internal (cmd,
                                 conf.charset_filename,
                                 conf.charset_auto_detect_fn,
                                 conf.charset_filename_mode);
      g_free (tmpstr);
      tmpstr = NULL;

      if (conf.scripts_show_dialog) {
         user_cmd = gtkutil_popup_textentry (_("Execute script"),
                                             _("Please enter options:"),
                                             cmd, NULL, 400,
                                             TEXT_ENTRY_AUTOCOMP_PATH
                                             | TEXT_ENTRY_WRAP_ENTRY
                                             | TEXT_ENTRY_CURSOR_TOP,
                                             GTK_WINDOW (tv->tw));
      } else {
         user_cmd = g_strdup (cmd);
      }
      g_free (cmd);
      cmd = NULL;

      tmpstr = user_cmd;
      user_cmd = charset_internal_to_locale (user_cmd);
      g_free (tmpstr);
      tmpstr = NULL;
   }

   /* exec command */
   if (user_cmd) {
      {   /********** convert charset **********/
         tmpstr = user_cmd;
         user_cmd = charset_internal_to_locale (user_cmd);
         g_free (tmpstr);
         tmpstr = NULL;
      }
      system (user_cmd);
      g_free (user_cmd);
      user_cmd = NULL;
   }

ERROR:
   g_list_free (thumblist);
}


/* FIXME: context of progress should be displayed */
static void
cb_recreate_thumbnail (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   GimvThumb *thumb;
   GList *thumblist, *node;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   thumblist = gimv_thumb_view_get_selection_list (tv);
   if (!thumblist) return;

   for (node = thumblist; node; node = g_list_next (node)) {
      thumb = node->data;
      if (!thumb) continue;

      gimv_thumb_view_refresh_thumbnail (tv, thumb, CREATE_THUMB);
   }

   g_list_free (thumblist);
}
/* END FIXME */


static void
cb_remove_thumbnail (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   GimvThumb *thumb;
   GList *thumblist, *node;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   g_return_if_fail (tv->vfuncs);

   thumblist = gimv_thumb_view_get_selection_list (tv);
   if (!thumblist) return;

   if (tv->vfuncs->freeze)
      tv->vfuncs->freeze (tv);

   node = thumblist;
   while (node) {
      thumb = node->data;
      node = g_list_next (node);
      if (!GIMV_IS_THUMB (thumb)) continue;

      tv->vfuncs->remove_thumb (tv, thumb);
      gimv_thumb_view_remove_thumb_data (tv, thumb);
      g_object_unref (G_OBJECT (thumb));
   }

   if (tv->vfuncs->thaw)
      tv->vfuncs->thaw (tv);

   gimv_thumb_win_set_statusbar_page_info (tv->tw,
                                           GIMV_THUMB_WIN_CURRENT_PAGE);

   g_list_free (thumblist);
}


/* the full paths of the images selected to the clipboard, one a line */
static void
cb_copy_path (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   GList *thumblist, *node;
   GString *s = g_string_new (NULL);

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   thumblist = gimv_thumb_view_get_selection_list (tv);
   for (node = thumblist; node; node = g_list_next (node)) {
      GimvThumb *thumb = node->data;
      gchar *path;
      if (!thumb || !thumb->info) continue;
      path = charset_to_internal (gimv_image_info_get_path (thumb->info),
                                  conf.charset_filename,
                                  conf.charset_auto_detect_fn,
                                  conf.charset_filename_mode);
      if (s->len) g_string_append_c (s, '\n');
      g_string_append (s, path);
      g_free (path);
   }
   if (s->len)
      gdk_clipboard_set_text (gdk_display_get_clipboard (gdk_display_get_default ()), s->str);
   g_string_free (s, TRUE);
}


static void
cb_file_property (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   GimvThumb *thumb;
   GList *thumblist;
   GimvImageInfo *info;
   gint flags = 0;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   thumblist = gimv_thumb_view_get_selection_list (tv);
   if (!thumblist || g_list_length (thumblist) > 1) return;

   thumb = thumblist->data;
   if (!thumb) return;

   info = gimv_image_info_ref (thumb->info);
   if (!info) return;

   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      flags |= GTK_PROP_EDITABLE | GTK_PROP_NOT_DETECT_TYPE;
   }

   if (dlg_prop_from_image_info (info, flags))
      gimv_thumb_view_refresh_list (tv);

   gimv_image_info_unref (info);
}


#ifdef ENABLE_EXIF
static void
cb_exif (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   GimvThumb *thumb;
   GList *thumblist;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   thumblist = gimv_thumb_view_get_selection_list (tv);
   if (!thumblist || g_list_length (thumblist) > 1) return;

   thumb = thumblist->data;
   if (!thumb) return;

   exif_view_create_window_for_info (thumb->info, GTK_WINDOW (tv->tw));
}
#endif /* ENABLE_EXIF */


/* the selected images saved smaller, as new files next to them */
static void
cb_save_smaller (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   GList *thumblist, *node, *paths = NULL;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   thumblist = gimv_thumb_view_get_selection_list (tv);
   for (node = thumblist; node; node = g_list_next (node)) {
      GimvThumb *thumb = node->data;
      if (!thumb || !thumb->info) continue;
      if (gimv_image_info_is_dir (thumb->info)
          || gimv_image_info_is_archive (thumb->info)
          || gimv_image_info_is_in_archive (thumb->info)
          || gimv_image_info_is_movie (thumb->info)
          || gimv_image_info_is_audio (thumb->info))
         continue;
      paths = g_list_append (paths, (gpointer) gimv_image_info_get_path (thumb->info));
   }
   g_list_free (thumblist);

   if (paths)
      gimv_resize_dialog_open (paths, tv->tw ? GTK_WINDOW (tv->tw) : NULL);
   g_list_free (paths);
}


/* the images chosen (not folders, archives, movies, sounds) */
static GList *
chosen_image_paths (GimvThumbView *tv)
{
   GList *thumblist, *node, *paths = NULL;

   thumblist = gimv_thumb_view_get_selection_list (tv);
   for (node = thumblist; node; node = g_list_next (node)) {
      GimvThumb *thumb = node->data;
      if (!thumb || !thumb->info) continue;
      if (gimv_image_info_is_dir (thumb->info)
          || gimv_image_info_is_archive (thumb->info)
          || gimv_image_info_is_in_archive (thumb->info)
          || gimv_image_info_is_movie (thumb->info)
          || gimv_image_info_is_audio (thumb->info))
         continue;
      paths = g_list_append (paths, (gpointer) gimv_image_info_get_path (thumb->info));
   }
   g_list_free (thumblist);
   return paths;
}


static void
cb_join_images (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   GList *paths;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   paths = chosen_image_paths (tv);
   if (g_list_length (paths) >= 2)
      gimv_join_dialog_open (paths, tv->tw ? GTK_WINDOW (tv->tw) : NULL);
   g_list_free (paths);
}


static void
cb_print (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   GList *thumblist, *node, *infos = NULL;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   thumblist = gimv_thumb_view_get_selection_list (tv);
   for (node = thumblist; node; node = g_list_next (node)) {
      GimvThumb *thumb = node->data;
      if (thumb && thumb->info)
         infos = g_list_append (infos, thumb->info);
   }
   g_list_free (thumblist);

   gimv_print_images (infos, tv->tw ? GTK_WINDOW (tv->tw) : NULL);
   g_list_free (infos);
}


#ifdef ENABLE_INDEX
static void
cb_edit_tags (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   gimv_thumb_view_edit_tags_selection (tv);
}


/* the same files as the selected images, anywhere in the index */
static void
cb_find_same (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   GList *thumblist, *node, *paths = NULL;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   thumblist = gimv_thumb_view_get_selection_list (tv);
   for (node = thumblist; node; node = g_list_next (node)) {
      GimvThumb *thumb = node->data;
      const gchar *path;
      if (!thumb || !thumb->info || gimv_image_info_need_temp_file (thumb->info)) continue;
      path = gimv_image_info_get_path (thumb->info);
      if (path && *path) paths = g_list_append (paths, g_strdup (path));
   }
   g_list_free (thumblist);
   if (!paths) return;
   gimv_dupl_win_open_index (tv->tw ? GTK_WINDOW (tv->tw) : NULL, NULL, paths);
   g_list_free_full (paths, g_free);
}


/* the tags of the selected images (the dialog) */
void
gimv_thumb_view_edit_tags_selection (GimvThumbView *tv)
{
   GList *thumblist, *node, *infos = NULL;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   thumblist = gimv_thumb_view_get_selection_list (tv);
   for (node = thumblist; node; node = g_list_next (node)) {
      GimvThumb *thumb = node->data;
      /* files of an archive have no comment file of their own */
      if (thumb && thumb->info && !gimv_image_info_is_in_archive (thumb->info))
         infos = g_list_append (infos, thumb->info);
   }
   g_list_free (thumblist);

   gimv_index_edit_tags (tv->tw ? GTK_WINDOW (tv->tw) : NULL, infos);
   g_list_free (infos);
}
#endif


/* the selected images bookmarked, with the popover for the note at the top
 * of the view */
void
gimv_thumb_view_bookmark_selection (GimvThumbView *tv)
{
   GList *thumblist, *node, *infos = NULL, *paths;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   if (!tv->container) return;

   thumblist = gimv_thumb_view_get_selection_list (tv);
   for (node = thumblist; node; node = g_list_next (node)) {
      GimvThumb *thumb = node->data;
      if (thumb && thumb->info) infos = g_list_append (infos, thumb->info);
   }
   g_list_free (thumblist);

   paths = gimv_bookmark_paths_of_infos (infos);
   g_list_free (infos);
   if (paths) {
      GdkRectangle rect = { gtk_widget_get_width (tv->container) / 2, 0, 1, 1 };
      gimv_bookmark_edit (tv->container, &rect, paths);
   }
   g_list_free_full (paths, g_free);
}


static void
cb_bookmark (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   gimv_thumb_view_bookmark_selection (tv);
}


static void
cb_edit_comment (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   GList *thumblist, *node;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   node = thumblist = gimv_thumb_view_get_selection_list (tv);
   if (!thumblist) return;

   while (node) {
      GimvThumb *thumb = node->data;
      node = g_list_next (node);

      if (!thumb) continue;

      gimv_comment_view_create_window (thumb->info);
   }
}


static gchar *previous_dir = NULL;


static void
cb_file_operate (GimvThumbView *tv, FileOperateType type, GimvMenuItem *widget)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   gimv_thumb_view_file_operate (tv, type);
}


static void
cb_names_utf8 (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   gimv_thumb_view_names_to_utf8 (tv);
}


static void
cb_rename_file (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   gimv_thumb_view_rename_file (tv);
}


static void
cb_remove_file (GimvThumbView *tv, guint action, GimvMenuItem *menuitem)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   gimv_thumb_view_delete_files (tv);
}


static void
cb_dupl_win_destroy (GtkWidget *window, GimvThumbView *tv)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   if (!tv->priv) return;

   tv->priv->related_dupl_win
      = g_list_remove (tv->priv->related_dupl_win, window);
}


static void
cb_thumbview_scrollbar_value_changed (GtkWidget *widget,
                                      GimvThumbView *tv)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   if (tv->priv && tv->priv->windowed)
      window_request (tv, 80);
   else
      gimv_thumb_view_reset_load_priority (tv);
}


typedef struct GimvThumbViewButtonAction_Tag
{
   GimvThumbView *tv;
   GimvThumb *thumb;
   GimvEventButton event;
   gint action;
} GimvThumbViewButtonAction;


static gint
idle_button_action (gpointer data)
{
   GimvThumbViewButtonAction *act = data;
   g_return_val_if_fail (act, 0);
   gimv_thumb_view_button_action (act->tv, act->thumb,
                                  &act->event, act->action);
   return 0;
}


gboolean
gimv_thumb_view_thumb_button_press_cb (GtkWidget *widget,
                                       GimvEventButton *event,
                                       GimvThumb *thumb)
{
   GimvThumbView *tv;
   GimvThumbWin *tw;
   gint num;

   g_return_val_if_fail (event, FALSE);

   button = event->button;
   pressed = TRUE;
   drag_start_x = event->x;
   drag_start_y = event->y;

   if (!thumb) goto ERROR;
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), FALSE);

   tv = gimv_thumb_get_parent_thumbview (thumb);
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);

   tw = tv->tw;
   g_return_val_if_fail (GIMV_IS_THUMB_WIN (tw), FALSE);

   gimv_thumb_win_notebook_drag_src_unset (tw);   /* FIXMEEEEEEEE!! */

   /* reset selection */
   if (event->type == GDK_BUTTON_PRESS
       && (event->button == 2 || event->button == 3))
   {
      if (!thumb->selected) {
         gimv_thumb_view_set_selection_all (tv, FALSE);
         gimv_thumb_view_set_selection (thumb, TRUE);
      }
   }

   gimv_flush_events ();

   num = prefs_mouse_get_num_from_event (event, conf.thumbview_mouse_button);
   if (event->type == GIMV_2BUTTON_PRESS) {
      tv->priv->button_2pressed_queue = num;
   } else if (num > 0) {
      GimvThumbViewButtonAction *act = g_new0 (GimvThumbViewButtonAction, 1);

      act->tv = tv;
      act->thumb = thumb;
      act->event = *event;
      act->action = num;
      g_idle_add_full (GDK_PRIORITY_REDRAW,
                       idle_button_action, act,
                       (GDestroyNotify) g_free);
   }

 ERROR:
   if (event->button == 3) /* for avoiding notebook's event */
      return TRUE;
   else
      return FALSE;
}


gboolean
gimv_thumb_view_thumb_button_release_cb (GtkWidget *widget,
                                         GimvEventButton *event,
                                         GimvThumb *thumb)
{
   GimvThumbView *tv;
   GimvThumbWin *tw;
   gint num;

   g_return_val_if_fail (event, FALSE);

   if (!thumb) goto ERROR;
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), FALSE);

   tv = gimv_thumb_get_parent_thumbview (thumb);
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);

   tw = tv->tw;
   g_return_val_if_fail (GIMV_IS_THUMB_WIN (tw), FALSE);

   gimv_thumb_win_notebook_drag_src_reset (tw);   /* FIXMEEEEEEEEE!!! */

   if(pressed && !dragging) {
      if (tv->priv->button_2pressed_queue) {
         num = tv->priv->button_2pressed_queue;
         if (num > 0)
            num = 0 - num;
         tv->priv->button_2pressed_queue = 0;
      } else {
         num = prefs_mouse_get_num_from_event (event,
                                               conf.thumbview_mouse_button);
      }
      if (num < 0) {
         GimvThumbViewButtonAction *act = g_new0 (GimvThumbViewButtonAction, 1);
         act->tv = tv;
         act->thumb = thumb;
         act->event = *event;
         act->action = num;
         g_idle_add_full (GDK_PRIORITY_REDRAW,
                          idle_button_action, act,
                          (GDestroyNotify) g_free);
      }
   }

 ERROR:
   button   = 0;
   pressed  = FALSE;
   dragging = FALSE;

   if (event->button == 3)   /* for avoiding notebook's callback */
      return TRUE;
   else
      return FALSE;
}


gboolean
gimv_thumb_view_thumb_key_press_cb (GtkWidget *widget,
                                    GimvEventKey *event,
                                    GimvThumb *thumb)
{
   guint keyval, popup_key = 0;
   GdkModifierType modval, popup_mod = 0;

   g_return_val_if_fail (event, FALSE);

   keyval = event->keyval;
   modval = event->state;

   if (akey.common_popup_menu || *akey.common_popup_menu)
      gtk_accelerator_parse (akey.common_popup_menu, &popup_key, &popup_mod);

   if (keyval == popup_key && (!popup_mod || (modval & popup_mod))) {
      GimvThumbView *tv = gimv_thumb_get_parent_thumbview (thumb);
      g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);
      gimv_thumb_view_popup_menu (tv, NULL, NULL);
      return TRUE;
   }

   return FALSE;
}


gboolean
gimv_thumb_view_thumb_key_release_cb (GtkWidget *widget,
                                      GimvEventKey *event,
                                      GimvThumb *thumb)
{
   g_return_val_if_fail (event, FALSE);
   return FALSE;
}


gboolean
gimv_thumb_view_motion_notify_cb (GtkWidget *widget,
                                  GimvEventMotion *event,
                                  GimvThumb *thumb)
{
   GimvThumbView *tv;
   GimvThumbWin *tw;
   gint dx, dy;

   g_return_val_if_fail (event, FALSE);

   if (thumb) {
      tv = gimv_thumb_get_parent_thumbview (thumb);
      g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);

      tw = tv->tw;
      g_return_val_if_fail (GIMV_IS_THUMB_WIN (tw), FALSE);
   }

   if (!pressed)
      return FALSE;

   dx = event->x - drag_start_x;
   dy = event->y - drag_start_y;

   if (!dragging && (abs (dx) > 2 || abs (dy) > 2))
      dragging = TRUE;

   /* return TRUE; */
   return FALSE;
}


void
gimv_thumb_view_drag_begin_cb (GtkWidget *widget,
                               GimvDragContext *context,
                               gpointer data)
{
   GimvThumbView *tv = data;
   GimvThumb *thumb;
   GList *thumblist;
   GdkTexture *pixmap;
   GdkTexture *mask;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv) && widget);

   thumblist = gimv_thumb_view_get_selection_list (tv);
   if (!thumblist) return;

   thumb = thumblist->data;
   gimv_thumb_get_icon (thumb, &pixmap, &mask);
   if (g_list_length (thumblist) == 1 && pixmap) {
      gimv_drag_set_icon_texture (context, pixmap, -7, -7);
   }

   g_list_free (thumblist);
}


void
gimv_thumb_view_drag_data_get_cb (GtkWidget *widget,
                                  GimvDragContext *context,
                                  GimvSelectionData *seldata,
                                  guint info,
                                  guint time,
                                  gpointer data)
{
   GimvThumbView *tv = data;
   GList *thumblist;
   gchar *uri_list;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv) && widget);

   thumblist = gimv_thumb_view_get_selection_list (tv);

   if (!thumblist) {
      gtkutil_message_dialog (_("Error!"), _("No files specified!"),
                              GTK_WINDOW (tv->tw));
      return;
   }

   switch (info) {
   case TARGET_URI_LIST:
      if (!thumblist) return;
      uri_list = get_uri_list (thumblist);
      gimv_selection_data_set(seldata, seldata->target,
                             8, (const guchar *) uri_list, strlen(uri_list));
      g_free (uri_list);
      break;
   default:
      break;
   }

   g_list_free (thumblist);
}


void
gimv_thumb_view_drag_data_received_cb (GtkWidget *widget,
                                       GimvDragContext *context,
                                       gint x, gint y,
                                       GimvSelectionData *seldata,
                                       guint info,
                                       guint time,
                                       gpointer data)
{
   GimvThumbView *tv = data;
   FilesLoader *files;
   GList *list;
   GtkWidget *src_widget;
   GimvThumbView *src_tab = NULL, *dest_tab = NULL;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv) && widget);

   src_widget = gimv_drag_get_source_widget (context);
   if (src_widget == widget) return;

   if (src_widget)
      src_tab  = g_object_get_data (G_OBJECT (src_widget), "gimv-tab");
   dest_tab = g_object_get_data (G_OBJECT (widget), "gimv-tab");
   if (src_tab == dest_tab) return;

   if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR) {
      gchar *dirname;

      if (tv->dnd_destdir)
         dirname = tv->dnd_destdir;
      else
         dirname = tv->priv->dirname;

      if (iswritable (dirname)) {
         dnd_file_operation (dirname, context, seldata,
                             time, tv->tw);
      } else {
         gchar error_message[BUF_SIZE], *dir_internal;

         dir_internal = charset_to_internal (dirname,
                                             conf.charset_filename,
                                             conf.charset_auto_detect_fn,
                                             conf.charset_filename_mode);
         g_snprintf (error_message, BUF_SIZE,
                     _("Permission denied: %s"),
                     dir_internal);
         gtkutil_message_dialog (_("Error!"), error_message,
                                 GTK_WINDOW (tv->tw));

         g_free (dir_internal);
      }
      tv->dnd_destdir = NULL;

   } else if (tv->mode == GIMV_THUMB_VIEW_MODE_COLLECTION) {
      list = dnd_get_file_list ((const gchar *) seldata->data, seldata->length);
      files = files_loader_new ();
      files->filelist = list;
      gimv_thumb_view_append_thumbnail (tv, files, FALSE);
      files_loader_delete (files);
   }
}


void
gimv_thumb_view_drag_end_cb (GtkWidget *widget, GimvDragContext *drag_context,
                             gpointer data)
{
   GimvThumbView *tv = data;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   if (conf.dnd_refresh_list_always) {
      /* gimv_thumb_view_refresh_list (tv); */
      /* to avoid gtk's bug, exec redraw after exit this callback function */
      g_idle_add (gimv_thumb_view_refresh_list_idle, tv);
   }
}


void
gimv_thumb_view_drag_data_delete_cb (GtkWidget *widget,
                                     GimvDragContext *drag_context,
                                     gpointer data)
{
   GimvThumbView *tv = data;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   if (!conf.dnd_refresh_list_always)
      gimv_thumb_view_refresh_list (tv);
}



/******************************************************************************
 *
 *   Compare functions.
 *
 ******************************************************************************/
/* sort by spel */
static int
comp_func_spel (gconstpointer data1, gconstpointer data2)
{
   GimvThumb *thumb1, *thumb2;
   GimvThumbView *tv;
   const gchar *filename1, *filename2;
   gboolean ignore_dir;
   gint comp;
   GimvSortItem item;
   GimvSortFlag flags;

   thumb1 = (GimvThumb *) data1;
   thumb2 = (GimvThumb *) data2;

   filename1 = gimv_image_info_get_path (thumb1->info);
   filename2 = gimv_image_info_get_path (thumb2->info);

   tv = gimv_thumb_get_parent_thumbview (thumb1);
   g_return_val_if_fail(GIMV_IS_THUMB_VIEW (tv), 0);
   item = gimv_thumb_view_tab_sort (tv, (gint *) &flags);
   ignore_dir = flags & GIMV_SORT_DIR_INSENSITIVE;

   if (!filename1 || !*filename1)
      return -1;
   else if (!filename2 || !*filename2)
      return 1;

   if (filename1 && !strcmp ("..", fileutil_basename (filename1))) {
      comp = -1;
   } else if (filename2 && !strcmp ("..", fileutil_basename (filename2))) {
      comp = 1;
   } else if (!ignore_dir && gimv_image_info_is_dir (thumb1->info)
              && !gimv_image_info_is_dir (thumb2->info)) {
      comp = -1;
   } else if (!ignore_dir && !gimv_image_info_is_dir (thumb1->info)
              && gimv_image_info_is_dir (thumb2->info)) {
      comp = 1;
   } else {
      comp = fileutil_name_compare (filename1, filename2,
                                    flags & GIMV_SORT_NUMERIC,
                                    flags & GIMV_SORT_CASE_INSENSITIVE);
   }

   return comp;
}


/* sort by file size */
static int
comp_func_size (gconstpointer data1, gconstpointer data2)
{
   GimvThumb *thumb1, *thumb2;
   int retval;

   thumb1 = (GimvThumb *) data1;
   thumb2 = (GimvThumb *) data2;

   if (!thumb1)
      return -1;
   else if (!thumb2)
      return 1;

   retval = thumb1->info->st.st_size - thumb2->info->st.st_size;

   if (retval == 0)
      return comp_func_spel (data1, data2);
   else
      return retval;
}


/* sort by time of las access */
static int
comp_func_atime (gconstpointer data1, gconstpointer data2)
{
   GimvThumb *thumb1, *thumb2;
   int retval;

   thumb1 = (GimvThumb *) data1;
   thumb2 = (GimvThumb *) data2;

   if (!thumb1)
      return -1;
   else if (!thumb2)
      return 1;

   retval = thumb1->info->st.st_atime - thumb2->info->st.st_atime;

   if (retval == 0)
      return comp_func_spel (data1, data2);
   else
      return retval;
}


/* thumb -> its date taken, while gimv_thumb_view_sort_data () sorts: looked
 * up once for each image, not twice for each comparison */
static GHashTable *sort_date_keys = NULL;

/* the date taken (gimv_image_info_get_date_taken ()), then the name */
static int
comp_func_date (gconstpointer data1, gconstpointer data2)
{
   GimvThumb *thumb1 = (GimvThumb *) data1, *thumb2 = (GimvThumb *) data2;
   gchar b1[32], b2[32];
   const gchar *d1, *d2;
   gint r;

   g_return_val_if_fail (thumb1 && thumb2, 0);
   if (sort_date_keys) {
      d1 = g_hash_table_lookup (sort_date_keys, thumb1);
      d2 = g_hash_table_lookup (sort_date_keys, thumb2);
   } else {
      d1 = gimv_image_info_get_date_taken (thumb1->info, b1);
      d2 = gimv_image_info_get_date_taken (thumb2->info, b2);
   }
   r = strcmp (d1 ? d1 : "", d2 ? d2 : "");
   return r ? r : comp_func_spel (data1, data2);
}


/* the bookmarked first (the star of thumb->bookmarked), then the name */
static int
comp_func_bookmark (gconstpointer data1, gconstpointer data2)
{
   const GimvThumb *thumb1 = data1, *thumb2 = data2;

   g_return_val_if_fail (thumb1 && thumb2, 0);
   if (thumb1->bookmarked != thumb2->bookmarked)
      return thumb1->bookmarked ? -1 : 1;
   return comp_func_spel (data1, data2);
}


/* sort by time of last modification */
static int
comp_func_mtime (gconstpointer data1, gconstpointer data2)
{
   GimvThumb *thumb1, *thumb2;
   int retval;

   thumb1 = (GimvThumb *) data1;
   thumb2 = (GimvThumb *) data2;

   if (!thumb1)
      return -1;
   else if (!thumb2)
      return 1;

   retval = thumb1->info->st.st_mtime - thumb2->info->st.st_mtime;

   if (retval == 0)
      return comp_func_spel (data1, data2);
   else
      return retval;
}


/* sort by time of last change */
static int
comp_func_ctime (gconstpointer data1, gconstpointer data2)
{
   GimvThumb *thumb1, *thumb2;
   int retval;

   thumb1 = (GimvThumb *) data1;
   thumb2 = (GimvThumb *) data2;

   if (!thumb1)
      return -1;
   else if (!thumb2)
      return 1;

   retval = thumb1->info->st.st_ctime - thumb2->info->st.st_ctime;

   if (retval == 0)
      return comp_func_spel (data1, data2);
   else
      return retval;
}


/* sort by time of file name extension */
static int
comp_func_type (gconstpointer data1, gconstpointer data2)
{
   GimvThumb *thumb1, *thumb2;
   const gchar *file1, *file2, *ext1, *ext2;
   int retval;

   thumb1 = (GimvThumb *) data1;
   thumb2 = (GimvThumb *) data2;

   if (!thumb1)
      return -1;
   else if (!thumb2)
      return 1;

   file1 = gimv_image_info_get_path (thumb1->info);
   file2 = gimv_image_info_get_path (thumb2->info);

   if (!file1 || !*file1)
      return -1;
   else if (!file2 || !*file2)
      return 1;

   ext1 = strrchr (file1, '.');
   if (ext1 && *ext1 && !strchr (ext1, '/'))
      ext1++;
   else
      ext1 = NULL;

   ext2 = strrchr (file2, '.');
   if (ext2 && *ext2 && !strchr (ext2, '/'))
      ext2++;
   else
      ext2 = NULL;

   if ((!ext1 || !*ext1) && (!ext2 || !*ext2)) {
      return g_ascii_strcasecmp (file1, file2);
   } else if (!ext1 || !*ext1) {
      return -1;
   } else if (!ext2 || !*ext2) {
      return 1;
   }

   retval = g_ascii_strcasecmp (ext1, ext2);

   if (retval == 0)
      return comp_func_spel (data1, data2);
   else
      return retval;
}


/* sort by image width */
static int
comp_func_width (gconstpointer data1, gconstpointer data2)
{
   GimvThumb *thumb1, *thumb2;
   int retval;

   thumb1 = (GimvThumb *) data1;
   thumb2 = (GimvThumb *) data2;

   if (!thumb1)
      return -1;
   else if (!thumb2)
      return 1;

   retval = thumb1->info->width - thumb2->info->width;

   if (retval == 0)
      return comp_func_spel (data1, data2);
   else
      return retval;
}


/* sort by image height */
static int
comp_func_height (gconstpointer data1, gconstpointer data2)
{
   GimvThumb *thumb1, *thumb2;
   int retval;

   thumb1 = (GimvThumb *) data1;
   thumb2 = (GimvThumb *) data2;

   if (!thumb1)
      return -1;
   else if (!thumb2)
      return 1;

   retval = thumb1->info->height - thumb2->info->height;

   if (retval == 0)
      return comp_func_spel (data1, data2);
   else
      return retval;
}


/* sort by image width */
static int
comp_func_area (gconstpointer data1, gconstpointer data2)
{
   GimvThumb *thumb1, *thumb2;
   int retval, area1, area2;

   thumb1 = (GimvThumb *) data1;
   thumb2 = (GimvThumb *) data2;

   if (!thumb1)
      return -1;
   else if (!thumb2)
      return 1;

   area1 = thumb1->info->width * thumb1->info->height;
   if (thumb1->info->width < 0 && thumb1->info->height < 0)
      area1 = 0 - area1;
   area2 = thumb2->info->width * thumb2->info->height;
   if (thumb2->info->width < 0 && thumb2->info->height < 0)
      area2 = 0 - area2;

   retval = area1 - area2;

   if (retval == 0)
      return comp_func_spel (data1, data2);
   else
      return retval;
}



/******************************************************************************
 *
 *   Other Private Functions.
 *
 ******************************************************************************/
static gint
progress_timeout (gpointer data)
{
   /* activity mode */
   gtk_progress_bar_pulse (GTK_PROGRESS_BAR (data));

   return (TRUE);
}


static gboolean
gimv_thumb_view_extract_archive_file (GimvThumb *thumb)
{
   GimvThumbWin *tw;
   GimvThumbView *tv;
   FilesLoader *files;
   guint timer;
   gboolean success;

   g_return_val_if_fail (GIMV_IS_THUMB (thumb), FALSE);

   tv = gimv_thumb_get_parent_thumbview (thumb);
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);

   if (tv->mode != GIMV_THUMB_VIEW_MODE_ARCHIVE) return FALSE;

   tw = tv->tw;
   g_return_val_if_fail (tw, FALSE);

   files = files_loader_new ();
   tv->status = GIMV_THUMB_VIEW_STATUS_LOADING;
   files->archive = gimv_image_info_get_archive (thumb->info);
   if (files->archive)
      fr_archive_ref (files->archive);

   /* set progress bar */
   gtk_progress_bar_set_pulse_step (GTK_PROGRESS_BAR (tw->progressbar), 0.05);
   timer = g_timeout_add (50, (GSourceFunc)progress_timeout, tw->progressbar);

   /* extract */
   success = gimv_image_info_extract_archive (thumb->info);

   /* unset progress bar */
   g_source_remove (timer);
   gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR(tw->progressbar), 0.0);

   tv->status = GIMV_THUMB_VIEW_STATUS_NORMAL;
   files_loader_delete (files);

   return success;
}


/******************************************************************************
 *  position cache of thumblist
 ******************************************************************************/

static void
thumblist_changed (GimvThumbView *tv)
{
   if (!tv->priv) return;
   if (tv->priv->index_array) {
      g_ptr_array_unref (tv->priv->index_array);
      tv->priv->index_array = NULL;
   }
   if (tv->priv->index_table) {
      g_hash_table_unref (tv->priv->index_table);
      tv->priv->index_table = NULL;
   }
}


static void
build_index (GimvThumbView *tv)
{
   GList *node;
   guint i = 0;

   if (tv->priv->index_array) return;
   tv->priv->index_array = g_ptr_array_new ();
   tv->priv->index_table = g_hash_table_new (g_direct_hash, g_direct_equal);
   for (node = tv->thumblist; node; node = g_list_next (node), i++) {
      g_ptr_array_add (tv->priv->index_array, node->data);
      g_hash_table_insert (tv->priv->index_table, node->data, GUINT_TO_POINTER (i + 1));
   }
}


/* the position of the thumbnail in tv->thumblist, -1 when not there;
 * like g_list_index (tv->thumblist, thumb) without walking the list */
gint
gimv_thumb_view_get_thumb_index (GimvThumbView *tv, GimvThumb *thumb)
{
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), -1);
   if (!tv->thumblist || !thumb) return -1;
   build_index (tv);
   return (gint) GPOINTER_TO_UINT (g_hash_table_lookup (tv->priv->index_table, thumb)) - 1;
}


/* TRUE while gimv_thumb_view_clear () takes off all the thumbnails: the
 * remove_thumb of a view may then empty the view at once */
gboolean
gimv_thumb_view_is_clearing (GimvThumbView *tv)
{
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);
   return tv->priv->clearing;
}


/* like g_list_nth_data (tv->thumblist, pos) */
GimvThumb *
gimv_thumb_view_get_nth_thumb (GimvThumbView *tv, gint pos)
{
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);
   if (!tv->thumblist || pos < 0) return NULL;
   build_index (tv);
   if ((guint) pos >= tv->priv->index_array->len) return NULL;
   return g_ptr_array_index (tv->priv->index_array, pos);
}


/******************************************************************************
 *  windowed loading
 ******************************************************************************/

/* time a loading idle call may take before the main loop runs again */
#define WINDOW_SLICE_USEC  (15 * 1000)
/* the thumbnails kept around the visible part, in visible parts */
#define WINDOW_LOAD_PAGES  1
#define WINDOW_KEEP_PAGES  3
#define WINDOW_MIN_CELLS   30

static gboolean window_idle_load (gpointer data);

static void
window_mark_loaded (GimvThumbView *tv, GimvThumb *thumb)
{
   if (!tv->priv->loaded)
      tv->priv->loaded = g_hash_table_new (g_direct_hash, g_direct_equal);
   g_hash_table_add (tv->priv->loaded, thumb);
}


static void
window_stop (GimvThumbView *tv)
{
   if (!tv->priv) return;
   if (tv->priv->window_timeout) {
      g_source_remove (tv->priv->window_timeout);
      tv->priv->window_timeout = 0;
   }
   if (tv->priv->window_idle) {
      g_source_remove (tv->priv->window_idle);
      tv->priv->window_idle = 0;
   }
   if (tv->priv->loaded)
      g_hash_table_remove_all (tv->priv->loaded);
   g_clear_pointer (&tv->priv->recreate, g_hash_table_unref);
   tv->priv->window_started = FALSE;
}


/* the first image in view (path, to be freed), to come back to it after a
 * reload: NULL when at the top or not shown */
gchar *
gimv_thumb_view_first_in_view (GimvThumbView *tv)
{
   GimvThumbViewPriv *priv;
   guint i;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);
   priv = tv->priv;
   if (!priv || !tv->vfuncs || !tv->vfuncs->is_in_view || !tv->thumblist) return NULL;
   build_index (tv);
   for (i = 0; i < priv->index_array->len; i++) {
      GimvThumb *t = g_ptr_array_index (priv->index_array, i);
      if (tv->vfuncs->is_in_view (tv, t)) {
         if (i == 0 || !t->info) return NULL;
         return g_strdup (gimv_image_info_get_path (t->info));
      }
   }
   return NULL;
}


/* the cursor (focus) on the image of path when it is in view, on the first
 * image in view otherwise: no scroll (a tab switched to keeps its place,
 * and the cursor keys go on from there) */
void
gimv_thumb_view_set_cursor_in_view (GimvThumbView *tv, const gchar *path)
{
   GimvThumbViewPriv *priv;
   gboolean (*in_view) (GimvThumbView *, GimvThumb *);
   GimvThumb *first = NULL;
   guint i;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   priv = tv->priv;
   if (!priv || !tv->vfuncs || !tv->vfuncs->is_in_view || !tv->thumblist) return;
   /* all of it in view: focusing one only partly in view scrolls */
   in_view = tv->vfuncs->is_whole_in_view
      ? tv->vfuncs->is_whole_in_view : tv->vfuncs->is_in_view;
   build_index (tv);
   for (i = 0; i < priv->index_array->len; i++) {
      GimvThumb *t = g_ptr_array_index (priv->index_array, i);
      if (!tv->vfuncs->is_in_view (tv, t)) {
         if (first) break;      /* past the ones in view */
         continue;
      }
      if (!in_view (tv, t)) continue;
      if (!first) first = t;
      if (!path) break;
      if (t->info && !strcmp (gimv_image_info_get_path (t->info), path)) {
         gimv_thumb_view_set_focus (tv, t);
         return;
      }
   }
   if (first) gimv_thumb_view_set_focus (tv, first);
}


/* shown again after the list is loaded again (see window_compute) */
void
gimv_thumb_view_set_anchor (GimvThumbView *tv, const gchar *path)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   if (!tv->priv) return;
   g_free (tv->priv->anchor);
   tv->priv->anchor = g_strdup (path);
   tv->priv->anchor_until = g_get_monotonic_time () + 3 * G_USEC_PER_SEC;
   tv->priv->anchor_whole = FALSE;
   window_request (tv, 0);
}


/* like gimv_thumb_view_set_anchor (), and the image is all on screen at
   the end (the image chosen in a tab just opened) */
void
gimv_thumb_view_set_anchor_whole (GimvThumbView *tv, const gchar *path)
{
   gimv_thumb_view_set_anchor (tv, path);
   if (tv->priv) tv->priv->anchor_whole = TRUE;
}


/* work out the visible part and what to keep, drop the far thumbnails and
 * start loading the near ones */
static gboolean
window_compute (gpointer data)
{
   GimvThumbView *tv = data;
   GimvThumbViewPriv *priv = tv->priv;
   gint n, i, first = -1, last = -1, page, keep_lo, keep_hi;

   priv->window_timeout = 0;
   if (!tv->vfuncs || !tv->thumblist) return G_SOURCE_REMOVE;

   build_index (tv);
   n = priv->index_array->len;

   /* the visible cells are one run of positions */
   if (tv->vfuncs->is_in_view) {
      for (i = 0; i < n; i++) {
         gboolean in = tv->vfuncs->is_in_view (tv, g_ptr_array_index (priv->index_array, i));
         if (in) {
            if (first < 0) first = i;
            last = i;
         } else if (first >= 0) {
            break;
         }
      }
   }
   /* reloaded ("Update All Thumbnails"...): back where the view was, and
    * that part loaded first even before the view gets there */
   if (priv->anchor) {
      GimvThumb *a = NULL;
      for (i = 0; i < n && !a; i++) {
         GimvThumb *t = g_ptr_array_index (priv->index_array, i);
         const gchar *p = t && t->info ? gimv_image_info_get_path (t->info) : NULL;
         if (p && !strcmp (p, priv->anchor)) a = t;
      }
      if (!a || g_get_monotonic_time () > priv->anchor_until) {
         g_clear_pointer (&priv->anchor, g_free);
      } else if (tv->vfuncs->is_in_view && tv->vfuncs->is_in_view (tv, a)) {
         g_clear_pointer (&priv->anchor, g_free);   /* there */
         /* a part may be off the edge: in (no scroll when it is all in) */
         if (priv->anchor_whole)
            gimv_thumb_view_adjust (tv, a);
      } else {
         gint at = gimv_thumb_view_get_thumb_index (tv, a);
         gimv_thumb_view_adjust (tv, a);
         first = at;
         last = MIN (n - 1, at + MAX (last - MAX (first, 0), WINDOW_MIN_CELLS - 1));
         window_request (tv, 100);    /* again once it is laid out */
      }
   }
   if (first < 0) {
      /* not shown yet */
      first = 0;
      last = MIN (n, WINDOW_MIN_CELLS) - 1;
   }

   page = MAX (last - first + 1, WINDOW_MIN_CELLS);
   priv->win_first = first;
   priv->win_last  = last;
   priv->win_lo    = MAX (0, first - WINDOW_LOAD_PAGES * page);
   priv->win_hi    = MIN (n - 1, last + WINDOW_LOAD_PAGES * page);
   priv->win_step  = 0;
   /* "previous image" at the first goes to the last and "next image" at
      the last to the first: one page at each end is loaded too, last */
   priv->win_head  = MIN (n, page) - 1;
   priv->win_tail  = MAX (0, n - page);
   keep_lo = MAX (0, first - WINDOW_KEEP_PAGES * page);
   keep_hi = MIN (n - 1, last + WINDOW_KEEP_PAGES * page);

   /* drop the far ones */
   if (priv->loaded) {
      GHashTableIter it;
      gpointer key;
      GList *drop = NULL, *node;

      g_hash_table_iter_init (&it, priv->loaded);
      while (g_hash_table_iter_next (&it, &key, NULL)) {
         gint pos = gimv_thumb_view_get_thumb_index (tv, key);
         if ((pos < keep_lo || pos > keep_hi)
             && pos > priv->win_head && pos < priv->win_tail)
         {
            drop = g_list_prepend (drop, key);
            g_hash_table_iter_remove (&it);
         }
      }
      for (node = drop; node; node = g_list_next (node)) {
         gimv_thumb_unload (node->data);
         if (tv->vfuncs->update_thumb)
            tv->vfuncs->update_thumb (tv, node->data, tv->summary_mode);
      }
      g_list_free (drop);
   }

   /* the ones being made in threads far from the view: not wanted now */
   if (gimv_thumb_async_n_pending ()) {
      for (i = 0; i < n; i++) {
         GimvThumb *t;
         if (i >= keep_lo && i <= keep_hi) continue;
         if (i <= priv->win_head || i >= priv->win_tail) continue;
         t = g_ptr_array_index (priv->index_array, i);
         /* not those made again in the background */
         if (priv->recreate && g_hash_table_contains (priv->recreate, t)) continue;
         if (gimv_thumb_async_pending (t)) gimv_thumb_async_cancel (t);
      }
   }

   if (!priv->window_idle)
      priv->window_idle = g_idle_add (window_idle_load, tv);

   return G_SOURCE_REMOVE;
}


/* the visible ones first (first .. last), then below (.. hi), then above
 * (first - 1 .. lo), then the first page and the last page of the list
 * (those already done come again; they are skipped as loaded) */
static gint
window_nth_position (GimvThumbViewPriv *priv, gint step)
{
   gint below = priv->win_hi - priv->win_first + 1, n_tail;

   if (step < below)
      return priv->win_first + step;
   step -= below;
   if (step < priv->win_first - priv->win_lo)
      return priv->win_first - 1 - step;
   step -= priv->win_first - priv->win_lo;
   if (step <= priv->win_head)
      return step;
   step -= priv->win_head + 1;
   n_tail = priv->index_array ? (gint) priv->index_array->len - priv->win_tail : 0;
   if (step < n_tail)
      return priv->win_tail + step;
   return -1;
}


static gboolean window_idle_load (gpointer data);

/* later, from the main loop itself */
static gboolean
window_idle_again (gpointer data)
{
   GimvThumbView *tv = data;
   tv->priv->window_idle = g_idle_add (window_idle_load, tv);
   return G_SOURCE_REMOVE;
}


static gboolean
recreate_wanted (GimvThumbView *tv, GimvThumb *thumb)
{
   return tv->priv->recreate && g_hash_table_contains (tv->priv->recreate, thumb);
}


/* the progress of "Update All Thumbnails" in the status bar (the tab shown) */
static void
recreate_progress (GimvThumbView *tv)
{
   GimvThumbViewPriv *priv = tv->priv;
   GtkProgressBar *bar;
   guint left;

   if (!tv->tw || !tv->tw->progressbar
       || gimv_thumb_win_find_thumbtable (tv->tw, GIMV_THUMB_WIN_CURRENT_PAGE) != tv)
      return;
   bar = GTK_PROGRESS_BAR (tv->tw->progressbar);
   left = priv->recreate ? g_hash_table_size (priv->recreate) : 0;
   /* the stop button stops it (the window may have turned it off) */
   if (tv->tw->button.stop)
      gtk_widget_set_sensitive (tv->tw->button.stop, left > 0);
   if (left > 0 && priv->recreate_total > 0) {
      gchar *text = g_strdup_printf ("%u/%u", priv->recreate_total - left,
                                     priv->recreate_total);
      gtk_progress_bar_set_fraction (bar, (gdouble) (priv->recreate_total - left)
                                          / priv->recreate_total);
      gtk_progress_bar_set_text (bar, text);
      gtk_progress_bar_set_show_text (bar, TRUE);
      g_free (text);
   } else {
      gtk_progress_bar_set_fraction (bar, 0.0);
      gtk_progress_bar_set_show_text (bar, FALSE);
   }
}


/* made again: one less */
static void
recreate_done (GimvThumbView *tv, GimvThumb *thumb)
{
   GimvThumbViewPriv *priv = tv->priv;

   if (!priv->recreate || !g_hash_table_remove (priv->recreate, thumb)) return;
   if (g_hash_table_size (priv->recreate) == 0)
      g_clear_pointer (&priv->recreate, g_hash_table_unref);
   recreate_progress (tv);
}


/* "Update All Thumbnails" stopped (the stop button): those not made yet
 * keep their caches */
void
gimv_thumb_view_recreate_stop (GimvThumbView *tv)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   if (!tv->priv || !tv->priv->recreate) return;
   g_clear_pointer (&tv->priv->recreate, g_hash_table_unref);
   recreate_progress (tv);
}


/* a thumbnail made again in the background: the cache is written; kept
 * only when it is near the view */
static void
recreate_bg_done (GimvThumb *thumb, gboolean made, gboolean cancelled, gpointer data)
{
   GimvThumbView *tv = data;
   GimvThumbViewPriv *priv = tv->priv;
   gint pos;

   if (!priv || gimv_thumb_get_parent_thumbview (thumb) != tv) return;
   if (!made && !cancelled && recreate_wanted (tv, thumb)) {
      /* a plugin format; an archive member waits in a main loop (the tab
         may be closed meanwhile) */
      GimvThumbView *watched = tv;
      g_object_add_weak_pointer (G_OBJECT (tv), (gpointer *) &watched);
      gimv_thumb_load (thumb, tv->thumb_size, CREATE_THUMB);
      if (!watched) return;
      g_object_remove_weak_pointer (G_OBJECT (tv), (gpointer *) &watched);
      priv = tv->priv;
      if (!priv || gimv_thumb_get_parent_thumbview (thumb) != tv) return;
   }
   if (made || !cancelled) {
      recreate_done (tv, thumb);
      pos = gimv_thumb_view_get_thumb_index (tv, thumb);
      if (pos >= priv->win_lo && pos <= priv->win_hi) {
         window_mark_loaded (tv, thumb);
         if (tv->vfuncs && tv->vfuncs->update_thumb)
            tv->vfuncs->update_thumb (tv, thumb, tv->summary_mode);
      } else if (!(priv->loaded && g_hash_table_contains (priv->loaded, thumb))) {
         gimv_thumb_unload (thumb);
      }
   }
   if (priv->async_wait && !priv->window_idle) {
      priv->async_wait = FALSE;
      priv->window_idle = g_idle_add (window_idle_load, tv);
   }
}


/* a thumbnail made in a thread (gimv_thumb_async) */
static void
window_async_done (GimvThumb *thumb, gboolean made, gboolean cancelled, gpointer data)
{
   GimvThumbView *tv = data;
   GimvThumbViewPriv *priv = tv->priv;

   if (!priv || gimv_thumb_get_parent_thumbview (thumb) != tv) return;
   if (made) {
      recreate_done (tv, thumb);
      window_mark_loaded (tv, thumb);
      if (tv->vfuncs && tv->vfuncs->update_thumb)
         tv->vfuncs->update_thumb (tv, thumb, tv->summary_mode);
   } else if (!cancelled) {
      /* not read there: the usual way (a format of the plugins) */
      gimv_thumb_load (thumb, tv->thumb_size,
                       recreate_wanted (tv, thumb) ? CREATE_THUMB : priv->load_type);
      recreate_done (tv, thumb);
      window_mark_loaded (tv, thumb);
      if (tv->vfuncs && tv->vfuncs->update_thumb)
         tv->vfuncs->update_thumb (tv, thumb, tv->summary_mode);
   } else if (priv->windowed) {
      /* skipped: wanted again if the view came back to it */
      priv->win_step = 0;
   }
   /* going on with the others */
   if ((priv->async_wait || cancelled) && !priv->window_idle) {
      priv->async_wait = FALSE;
      priv->window_idle = g_idle_add (window_idle_load, tv);
   }
}


/* made in threads at most this many at a time (waiting or being made):
 * more only fill the queue with ones a scroll makes useless */
#define WINDOW_ASYNC_MAX  48

/* "Update All Thumbnails" far from the view, in list order, within the
 * slice; TRUE: more to do in this slice's next call (FALSE: waiting for
 * the threads, or all asked) */
static gboolean
recreate_background (GimvThumbView *tv, gint64 start)
{
   GimvThumbViewPriv *priv = tv->priv;
   gint n = priv->index_array ? (gint) priv->index_array->len : 0;

   while (priv->recreate && priv->recreate_pos < n
          && g_get_monotonic_time () - start < WINDOW_SLICE_USEC)
   {
      GimvThumb *thumb = g_ptr_array_index (priv->index_array, priv->recreate_pos);

      if (!recreate_wanted (tv, thumb) || gimv_thumb_async_pending (thumb)) {
         priv->recreate_pos++;
         continue;
      }
      if (gimv_thumb_async_can (thumb)) {
         if (gimv_thumb_async_n_pending () >= WINDOW_ASYNC_MAX) {
            priv->async_wait = TRUE;
            return FALSE;
         }
         gimv_thumb_async_load (thumb, tv->thumb_size, CREATE_THUMB, recreate_bg_done, tv);
      } else {
         /* a plugin format: here */
         recreate_bg_done (thumb, FALSE, FALSE, tv);
      }
      priv->recreate_pos++;
   }
   return priv->recreate && priv->recreate_pos < n;
}


static gboolean window_idle_load_real (GimvThumbView *tv, GimvThumbView **watched);


/* the thumbnails near the view.  A member of an archive is extracted
   waiting in a main loop of its own, where the tab may be closed: the view
   is watched (a weak pointer; not kept: it must go with its tab) */
static gboolean
window_idle_load (gpointer data)
{
   GimvThumbView *tv = data, *watched = tv;
   gboolean again;

   g_object_add_weak_pointer (G_OBJECT (tv), (gpointer *) &watched);
   again = window_idle_load_real (tv, &watched);
   if (!watched) return G_SOURCE_REMOVE;    /* gone, with its source */
   g_object_remove_weak_pointer (G_OBJECT (tv), (gpointer *) &watched);
   if (!tv->priv) again = G_SOURCE_REMOVE;
   return again;
}


static gboolean
window_idle_load_real (GimvThumbView *tv, GimvThumbView **watched)
{
   GimvThumbViewPriv *priv = tv->priv;
   gint64 start = g_get_monotonic_time ();

   if (!priv) return G_SOURCE_REMOVE;

   /* not inside gimv_flush_events (): a click (its handler lets the events
    * run to show the selection) or the preview loading an image (it lets
    * them run while it reads) would wait for all the thumbnails near the
    * view to be made first.  Looked at again a little later. */
   if (gimv_flush_events_running ()) {
      priv->window_idle = g_timeout_add (50, window_idle_again, tv);
      return G_SOURCE_REMOVE;
   }

   while (g_get_monotonic_time () - start < WINDOW_SLICE_USEC) {
      gint pos = window_nth_position (priv, priv->win_step);
      GimvThumb *thumb;
      ThumbLoadType type;
      gboolean again;

      if (pos < 0) {
         /* near the view done: the rest of "Update All Thumbnails" */
         if (priv->recreate && recreate_background (tv, start))
            return G_SOURCE_CONTINUE;
         priv->window_idle = 0;
         return G_SOURCE_REMOVE;
      }
      thumb = gimv_thumb_view_get_nth_thumb (tv, pos);
      again = thumb && recreate_wanted (tv, thumb);
      type = again ? CREATE_THUMB : priv->load_type;
      if (thumb && (!gimv_thumb_is_loaded (thumb) || again)
          && !gimv_thumb_async_pending (thumb)
          && gimv_thumb_async_n_pending () >= WINDOW_ASYNC_MAX
          && gimv_thumb_async_can (thumb))
      {
         /* again from this one when some are done */
         priv->async_wait = TRUE;
         priv->window_idle = 0;
         return G_SOURCE_REMOVE;
      }
      priv->win_step++;

      /* its date not known yet: the cache cannot be checked (looked at
         again when the stats come, gimv_thumb_view_set_stats ()) */
      if (thumb && GIMV_IMAGE_INFO_STAT_LATER (thumb->info))
         continue;

      if (!thumb || (gimv_thumb_is_loaded (thumb) && !again)) {
         if (thumb) window_mark_loaded (tv, thumb);
         continue;
      }
      if (gimv_thumb_async_pending (thumb)) {
         /* waiting (maybe cancelled before): wanted */
         gimv_thumb_async_load (thumb, tv->thumb_size, type,
                                window_async_done, tv);
         continue;
      }
      /* the cache (fast) here; the image itself in a thread when it can */
      g_object_ref (thumb);
      if (!gimv_thumb_load_quick (thumb, tv->thumb_size, type)
          && *watched && tv->priv
          && gimv_thumb_async_load (thumb, tv->thumb_size, type,
                                    window_async_done, tv))
      {
         g_object_unref (thumb);
         continue;
      }
      if (*watched && tv->priv && (!gimv_thumb_is_loaded (thumb) || again))
         gimv_thumb_load (thumb, tv->thumb_size, type);
      /* closed meanwhile */
      if (!*watched || !tv->priv || gimv_thumb_get_parent_thumbview (thumb) != tv) {
         g_object_unref (thumb);
         return G_SOURCE_REMOVE;
      }
      g_object_unref (thumb);
      recreate_done (tv, thumb);
      window_mark_loaded (tv, thumb);
      if (tv->vfuncs && tv->vfuncs->update_thumb)
         tv->vfuncs->update_thumb (tv, thumb, tv->summary_mode);
   }
   return G_SOURCE_CONTINUE;
}


/* after a scroll (delay_ms > 0) or a new list (0) */
static void
window_request (GimvThumbView *tv, guint delay_ms)
{
   if (!tv->priv || !tv->priv->windowed) return;
   if (tv->priv->window_timeout)
      g_source_remove (tv->priv->window_timeout);
   tv->priv->window_timeout = delay_ms
      ? g_timeout_add (delay_ms, window_compute, tv)
      : g_idle_add (window_compute, tv);
}


/* windowed (the default): load only the thumbnails near the visible part
 * and drop the far ones, so that tens of thousands of images neither keep
 * gimv busy loading nor hold every thumbnail in memory */
void
gimv_thumb_view_set_windowed (GimvThumbView *tv, gboolean windowed)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   tv->priv->windowed = windowed;
}


gboolean
gimv_thumb_view_is_windowed (GimvThumbView *tv)
{
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);
   return tv->priv && tv->priv->windowed;
}


static void
gimv_thumb_view_append_thumb_data (GimvThumbView *tv, GimvThumb *thumb)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   tv->thumblist = g_list_append (tv->thumblist, thumb);
   thumblist_changed (tv);

   /* update file num info */
   tv->tw->filenum++;
   tv->tw->filesize += thumb->info->st.st_size;
   tv->filenum++;
   tv->filesize += thumb->info->st.st_size;
}


static void
gimv_thumb_view_remove_thumb_data (GimvThumbView *tv, GimvThumb *thumb)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   g_return_if_fail (gimv_thumb_view_get_thumb_index (tv, thumb) >= 0);

   /* update file num info */
   tv->tw->filenum--;
   tv->tw->filesize -= thumb->info->st.st_size;
   tv->filenum--;
   tv->filesize -= thumb->info->st.st_size;

   tv->thumblist = g_list_remove (tv->thumblist, thumb);
   thumblist_changed (tv);
}


static void gimv_thumb_view_insert_thumb_frames_known (GimvThumbView *tv,
                                                       GList         *filelist,
                                                       GHashTable    *known_stats);

static void
gimv_thumb_view_insert_thumb_frames (GimvThumbView *tv, GList *filelist)
{
   gimv_thumb_view_insert_thumb_frames_known (tv, filelist, NULL);
}


/* known_stats: path -> struct stat already known (from the image index),
 * those files are not looked at on the disk */
static void
gimv_thumb_view_insert_thumb_frames_known (GimvThumbView *tv, GList *filelist,
                                           GHashTable *known_stats)
{
   GimvThumb  *thumb;
   GList *node, *new_thumbs = NULL;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   if (!filelist) return;
   g_return_if_fail (tv->vfuncs);

   /* GList appends walk the whole list: with tens of thousands of files
    * (a collection from the image index) collect them in reverse and join
    * once */
   for (node = filelist; node; node = g_list_next (node)) {
      gchar *filename = node->data;
      const struct stat *st = known_stats ? g_hash_table_lookup (known_stats, filename) : NULL;

      if (st || file_exists (node->data)) {
         GimvImageInfo *info = st == &gimv_image_info_stat_later
                                  ? gimv_image_info_get_stat_later (filename)
                             : st ? gimv_image_info_get_with_stat (filename, st)
                                  : gimv_image_info_get (filename);
         if (!info) continue;

         thumb = gimv_thumb_new (info);
         gimv_image_info_unref (info);
         gimv_thumb_set_parent_thumbview (thumb, tv);
         if (GIMV_IMAGE_INFO_STAT_LATER (thumb->info)) {
            if (!tv->priv->stat_later)
               tv->priv->stat_later = g_hash_table_new (g_direct_hash, g_direct_equal);
            g_hash_table_insert (tv->priv->stat_later, thumb->info, thumb);
         }

         new_thumbs = g_list_prepend (new_thumbs, thumb);

         /* update file num info (gimv_thumb_view_append_thumb_data ()) */
         tv->tw->filenum++;
         tv->tw->filesize += thumb->info->st.st_size;
         tv->filenum++;
         tv->filesize += thumb->info->st.st_size;
      }
   }
   tv->thumblist = g_list_concat (tv->thumblist, g_list_reverse (new_thumbs));
   thumblist_changed (tv);

   gimv_thumb_view_sort_data (tv);

   gimv_thumb_view_set_widget (tv, tv->tw, tv->container, tv->summary_mode);
}


static void
gimv_thumb_view_insert_thumb_frames_from_archive (GimvThumbView *tv,
                                                  FRArchive *archive)
{
   GimvThumb  *thumb;
   FRCommand *command;
   GList *node, *new_thumb_list = NULL;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   if (!archive) return;
   g_return_if_fail (tv->vfuncs);

   command = archive->command;
   g_return_if_fail (command);

   for (node = command->file_list; node; node = g_list_next (node)) {
      GimvImageInfo *info = node->data;

      if (!info) continue;

      /* detect filename extension */
      if (conf.detect_filetype_by_ext
          && !gimv_image_detect_type_by_ext (info->filename)
          && !fr_archive_utils_get_file_name_ext (info->filename))
      {
         continue;
      }
      
      thumb = gimv_thumb_new (info);
      gimv_thumb_set_parent_thumbview (thumb, tv);

      gimv_thumb_view_append_thumb_data (tv, thumb);

      new_thumb_list = g_list_append (new_thumb_list, thumb);
   }

   gimv_thumb_view_sort_data (tv);

#if 0
   for (node = new_thumb_list; node; node = g_list_next (node))
      tv->vfuncs->insert_thumb (tv, node->data, tv->summary_mode);
   g_list_free(new_thumb_list);
#endif

   gimv_thumb_view_set_widget (tv, tv->tw, tv->container, tv->summary_mode);
}


static gchar *
get_uri_list (GList *thumblist)
{
   gchar *path;
   gchar *uri;
   GList *node;
   GimvThumb *thumb;
 
   if (!thumblist) return NULL;

   uri = g_strdup ("");
   node = thumblist;
   while (node) {
      gchar *filename = NULL;

      thumb = node->data;

      filename = gimv_image_info_get_path_with_archive (thumb->info);
      path = g_strconcat (uri, "file://", filename, "\r\n", NULL);
      g_free (filename);
      g_free (uri);
      uri = g_strdup (path);
      g_free (path);

      node = g_list_next (node);
   }

   return uri;
}


typedef struct ChangeImageData_Tag
{
   GimvThumbWin  *tw;
   GimvImageWin  *iw;
   GimvImageView *iv;
   GimvThumb     *thumb;
} ChangeImageData;


static gboolean
change_image_idle (gpointer user_data)
{
   ChangeImageData *data = user_data;

   if (data->iw) {
      gimv_image_win_change_image (data->iw, data->thumb->info);
   } else {
      gimv_image_view_change_image (data->iv, data->thumb->info);
   }

   return FALSE;
}


static GList *
next_image (GimvImageView *iv, gpointer list_owner,
            GList *current, gpointer data)
{
   GimvImageWin *iw = data;
   GList *next, *node;
   GimvThumb *thumb;
   GimvThumbView *tv = list_owner;
   GimvThumbWin *tw;
   ChangeImageData *change_data;

   g_return_val_if_fail (GIMV_IS_IMAGE_VIEW (iv), NULL);
   g_return_val_if_fail (current, NULL);

   node = g_list_find (GimvThumbViewList, tv);
   g_return_val_if_fail (node, NULL);

   node = g_list_find (tv->thumblist, current->data);
   g_return_val_if_fail (node, NULL);

   next = g_list_next (current);
   if (!next) next = g_list_first (current);
   g_return_val_if_fail (next, NULL);

   while (next && next != current) {
      GimvThumb *nthumb = next->data;
      GList *temp;

      if (!gimv_image_info_is_dir (nthumb->info)
          && !gimv_image_info_is_archive (nthumb->info))
      {
         break;
      }

      temp = g_list_next (next);
      if (!temp)
         next = g_list_first (next);
      else
         next = temp;
   }
   if (!next) next = current;

   thumb = next->data;
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), NULL);

   tw = tv->tw;
   g_return_val_if_fail (GIMV_IS_THUMB_WIN (tw), NULL);

   gimv_thumb_view_set_selection_all (tv, FALSE);
   gimv_thumb_view_set_selection (thumb, TRUE);
   /* the focus (the status bar shows its path in a collection) follows */
   gimv_thumb_view_set_focus (tv, thumb);
   gimv_thumb_view_focus_changed (tv);
   gimv_thumb_view_adjust (tv, thumb);

   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      gboolean success =  gimv_thumb_view_extract_archive_file (thumb);
      g_return_val_if_fail (success, next);
   }

   change_data = g_new0 (ChangeImageData, 1);
   change_data->tw = tw;
   change_data->iw = iw;
   change_data->iv = iv;
   change_data->thumb = thumb;
   g_idle_add_full (G_PRIORITY_DEFAULT_IDLE,
                    change_image_idle,
                    change_data,
                    (GDestroyNotify) g_free);

   if (!iw)
      gimv_comment_view_change_file (tw->cv, thumb->info);

   return next;
}


static GList *
prev_image (GimvImageView *iv, gpointer list_owner,
            GList *current, gpointer data)
{
   GimvImageWin *iw = data;
   GList *prev, *node;
   GimvThumb *thumb;
   GimvThumbView *tv = list_owner;
   GimvThumbWin *tw;
   ChangeImageData *change_data;

   g_return_val_if_fail (GIMV_IS_IMAGE_VIEW (iv), NULL);
   g_return_val_if_fail (current, NULL);

   node = g_list_find (GimvThumbViewList, tv);
   g_return_val_if_fail (node, NULL);

   node = g_list_find (tv->thumblist, current->data);
   g_return_val_if_fail (node, NULL);

   prev = g_list_previous (current);
   if (!prev) prev = g_list_last (current);
   g_return_val_if_fail (prev, NULL);

   while (prev && prev != current) {
      GimvThumb *nthumb = prev->data;
      GList *temp;

      if (!gimv_image_info_is_dir (nthumb->info)
          && !gimv_image_info_is_archive (nthumb->info))
      {
         break;
      }

      temp = g_list_previous (prev);
      if (!temp)
         prev = g_list_last (prev);
      else
         prev = temp;
   }
   if (!prev) prev = current;

   thumb = prev->data;
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), NULL);

   tw = tv->tw;
   g_return_val_if_fail (GIMV_IS_THUMB_WIN (tw), NULL);

   gimv_thumb_view_set_selection_all (tv, FALSE);
   gimv_thumb_view_set_selection (thumb, TRUE);
   /* the focus (the status bar shows its path in a collection) follows */
   gimv_thumb_view_set_focus (tv, thumb);
   gimv_thumb_view_focus_changed (tv);
   gimv_thumb_view_adjust (tv, thumb);

   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      gboolean success = gimv_thumb_view_extract_archive_file (thumb);
      g_return_val_if_fail (success, prev);
   }

   change_data = g_new0 (ChangeImageData, 1);
   change_data->tw = tw;
   change_data->iw = iw;
   change_data->iv = iv;
   change_data->thumb = thumb;
   g_idle_add_full (G_PRIORITY_DEFAULT_IDLE,
                    change_image_idle,
                    change_data,
                    (GDestroyNotify) g_free);

   if (!iw)
      gimv_comment_view_change_file (tw->cv, thumb->info);

   return prev;
}


static GList *
nth_image (GimvImageView *iv,
           gpointer list_owner,
           GList *current,
           guint nth,
           gpointer data)
{
   GimvImageWin *iw = data;
   GList *node;
   GimvThumb *thumb;
   GimvThumbView *tv = list_owner;
   GimvThumbWin *tw;
   ChangeImageData *change_data;

   /* check check chek ... */
   g_return_val_if_fail (GIMV_IS_IMAGE_VIEW (iv), NULL);
   g_return_val_if_fail (current, NULL);

   node = g_list_find (GimvThumbViewList, tv);
   g_return_val_if_fail (node, NULL);

   node = g_list_find (tv->thumblist, current->data);
   g_return_val_if_fail (node, NULL);

   tw = tv->tw;
   g_return_val_if_fail (tw, NULL);

   /* get nth of list */
   node = g_list_nth (tv->thumblist, nth);
   g_return_val_if_fail (node, NULL);

   thumb = node->data;
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), NULL);

   gimv_thumb_view_set_selection_all (tv, FALSE);
   gimv_thumb_view_set_selection (thumb, TRUE);
   /* the focus (the status bar shows its path in a collection) follows */
   gimv_thumb_view_set_focus (tv, thumb);
   gimv_thumb_view_focus_changed (tv);
   gimv_thumb_view_adjust (tv, thumb);

   /* show image */
   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      gboolean success = gimv_thumb_view_extract_archive_file (thumb);
      g_return_val_if_fail (success, node);
   }

   change_data = g_new0 (ChangeImageData, 1);
   change_data->tw = tw;
   change_data->iw = iw;
   change_data->iv = iv;
   change_data->thumb = thumb;
   g_idle_add_full (G_PRIORITY_DEFAULT_IDLE,
                    change_image_idle,
                    change_data,
                    (GDestroyNotify) g_free);

   if (!iw)
      gimv_comment_view_change_file (tw->cv, thumb->info);

   return node;
}


static void
cb_imageview_thumbnail_created (GimvImageView *iv,
                                GimvImageInfo *info,
                                GimvThumbView *tv)
{
   GList *node;
   GimvThumb *thumb = NULL;

   g_return_if_fail (GIMV_IS_IMAGE_VIEW (iv));
   g_return_if_fail (info);
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   node = tv->thumblist;
   while (node) {
      thumb = node->data;
      node = g_list_next (node);

      if (gimv_image_info_is_same (thumb->info, info))
         break;
      else
         thumb = NULL;
   }

   if (thumb)
      gimv_thumb_view_refresh_thumbnail (tv, thumb, LOAD_CACHE);
}


static void
remove_list (GimvImageView *iv, gpointer list_owner, gpointer data)
{
   GimvThumbView *tv = list_owner;
   GList *node;

   g_return_if_fail (GIMV_IS_IMAGE_VIEW (iv));
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   g_signal_handlers_disconnect_by_func (
      G_OBJECT (iv),
      G_CALLBACK (cb_imageview_thumbnail_created),
      tv);

   node = g_list_find (GimvThumbViewList, tv);
   if (!node) return;

   if (tv->priv)
      tv->priv->related_image_view
         = g_list_remove (tv->priv->related_image_view, iv);
}


static void
gimv_thumb_view_button_action (GimvThumbView *tv,
                               GimvThumb *thumb,
                               GimvEventButton *event,
                               gint num)
{
   GimvThumbWin *tw;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   tw = tv->tw;
   g_return_if_fail (GIMV_IS_THUMB_WIN (tw));

   if (gimv_image_info_is_dir (thumb->info)
       || gimv_image_info_is_archive (thumb->info))
   {
      switch (abs (num)) {
      case ACTION_OPEN_AUTO:
         num = ACTION_OPEN_AUTO_FORCE;
         break;
      case ACTION_OPEN_IN_PREVIEW:
         num = ACTION_OPEN_IN_PREVIEW_FORCE;
         break;
      case ACTION_OPEN_IN_SHARED_WIN:
         num = ACTION_OPEN_IN_SHARED_WIN_FORCE;
         break;
      default:
         break;
      }
   }

   switch (abs (num)) {
   case ACTION_POPUP:
      gimv_thumb_view_popup_menu (tv, thumb, event);

      /* FIXME */
      if (GIMV_IS_SCROLLED (gimv_bin_get_child (GTK_WIDGET (tv->container))))
         gimv_scrolled_stop_auto_scroll (GIMV_SCROLLED (gimv_bin_get_child (GTK_WIDGET (tv->container))));

      break;

   case ACTION_OPEN_AUTO:
      if (tw->show_preview || gimv_image_win_get_shared_window())
         gimv_thumb_view_open_image (tv, thumb,
                                     GIMV_THUMB_VIEW_OPEN_IMAGE_AUTO);
      break;

   case ACTION_OPEN_AUTO_FORCE:
      gimv_thumb_view_open_image (tv, thumb,
                                  GIMV_THUMB_VIEW_OPEN_IMAGE_AUTO);
      break;

   case ACTION_OPEN_IN_PREVIEW:
      if (tw->show_preview)
         gimv_thumb_view_open_image (tv, thumb,
                                     GIMV_THUMB_VIEW_OPEN_IMAGE_PREVIEW);
      break;

   case ACTION_OPEN_IN_PREVIEW_FORCE:
      if (!tw->show_preview)
         gimv_thumb_win_open_preview (tw);
      gimv_thumb_view_open_image (tv, thumb,
                                  GIMV_THUMB_VIEW_OPEN_IMAGE_PREVIEW);
      break;

   case ACTION_OPEN_IN_NEW_WIN:
      gimv_thumb_view_open_image (tv, thumb,
                                  GIMV_THUMB_VIEW_OPEN_IMAGE_NEW_WIN);
      break;

   case ACTION_OPEN_IN_SHARED_WIN:
      if (gimv_image_win_get_shared_window())
         gimv_thumb_view_open_image (tv, thumb,
                                     GIMV_THUMB_VIEW_OPEN_IMAGE_SHARED_WIN);
      break;

   case ACTION_OPEN_IN_SHARED_WIN_FORCE:
      gimv_thumb_view_open_image (tv, thumb,
                                  GIMV_THUMB_VIEW_OPEN_IMAGE_SHARED_WIN);
      break;

   case ACTION_OPEN_FOLDER:
      if (tv->mode == GIMV_THUMB_VIEW_MODE_COLLECTION && thumb->info
          && !gimv_image_info_is_in_archive (thumb->info))
      {
         gchar *path = g_strdup (gimv_image_info_get_path (thumb->info));
         gimv_thumb_view_open_folder_of (tw, path);
         g_free (path);
      }
      break;

   default:
      break;
   }
}


static GtkWidget *
create_progs_submenu (GimvThumbView *tv)
{
   GtkWidget *menu;
   GimvMenuItem *menu_item;
   gint i, conf_num = sizeof (conf.progs) / sizeof (conf.progs[0]);
   gchar **pair;

   menu = gimv_menu_new (NULL);

   /* count items num */
   for (i = 0; i < conf_num; i++) {
      if (!conf.progs[i]) continue;

      pair = g_strsplit (conf.progs[i], ",", 3);

      if (pair[0] && pair[1]) {
         gchar *label;

         if (pair[2] && !strcasecmp (pair[2], "TRUE"))
            label = g_strconcat (pair[0], "...", NULL);
         else
            label = g_strdup (pair[0]);

         menu_item = gimv_menu_append_item (menu, label,
                                            (GimvMenuActivateFunc) cb_open_image_by_external,
                                            tv);
         if (menu_item)
            g_object_set_data (G_OBJECT (menu_item), "num", GINT_TO_POINTER (i));

         g_free (label);
      }

      g_strfreev (pair);
   }

   return menu;
}


void
gimv_thumb_view_open_image (GimvThumbView *tv, GimvThumb *thumb, gint type)
{
   GimvThumbWin *tw;
   GimvImageWin *iw = NULL;
   GimvImageView   *iv = NULL;
   GList *current, *node;
   const gchar *image_name, *ext;
   gchar *filename, *tmpstr;
   gboolean listed = FALSE;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv) && thumb);

   tw = tv->tw;
   g_return_if_fail (GIMV_IS_THUMB_WIN (tw));

   image_name = gimv_image_info_get_path (thumb->info);
   g_return_if_fail (image_name && *image_name);
   filename = g_strdup (image_name);

   if (!strcmp ("..", fileutil_basename (filename))) {
      tmpstr = filename;
      filename = g_path_get_dirname (filename);
      g_free (tmpstr);
      if (filename) {
         tmpstr = filename;
         filename = g_path_get_dirname (filename);
         g_free (tmpstr);
      }
      tmpstr = NULL;
   }

   /* open directory */
   if (isdir (filename)) {
#warning FIXME!!!! Use this tab?
      open_dir_images (filename, tw, NULL, LOAD_CACHE, conf.scan_dir_recursive);
      g_free (filename);
      return;
   }

   /* extract image in archive */
   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      gboolean success = gimv_thumb_view_extract_archive_file (thumb);
      if (!success) {
         g_free (filename);
         return;
      }
   }

   /* open archive (a TIFF file of pages: its first page asked for) */
   ext = fr_archive_utils_get_file_name_ext (filename);
   if (ext && type == GIMV_THUMB_VIEW_OPEN_IMAGE_FIRST_PAGE && gimv_tiff_pages_ext (filename)) {
      type = GIMV_THUMB_VIEW_OPEN_IMAGE_NEW_WIN;
   } else if (ext) {
      open_archive_images (filename, tw, NULL, LOAD_CACHE);
      g_free (filename);
      return;
   }

   /* open the image */
   if ((type == GIMV_THUMB_VIEW_OPEN_IMAGE_AUTO && tw->show_preview)
       || type == GIMV_THUMB_VIEW_OPEN_IMAGE_PREVIEW)
   {
      iv = tw->iv;
      gimv_comment_view_change_file (tw->cv, thumb->info);
      /* a book read with pages side by side (another tab had the
         preview): as it was left */
      if ((tv->mode == GIMV_THUMB_VIEW_MODE_DIR || tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE)
          && !gimv_image_view_spread_for (iv, tv))
      {
         const gchar *path = gimv_thumb_view_get_path (tv);
         gchar *page = NULL, *layout = NULL;
         if (path && gimv_books_get (path, &page, &layout))
            gimv_image_view_resume_spread (iv, layout);
         g_free (page);
         g_free (layout);
      }
      /* the list first: pages side by side are those after it */
      if (g_list_find (gimv_image_view_get_list (), iv)) {
         gimv_image_view_set_list (iv, tv->thumblist, g_list_find (tv->thumblist, thumb),
                                   (gpointer) tv, next_image, prev_image, nth_image,
                                   remove_list, iw);
         listed = TRUE;
      }
      gimv_image_view_change_image (iv, thumb->info);

   } else if (gimv_image_win_get_shared_window() &&
              ((type == GIMV_THUMB_VIEW_OPEN_IMAGE_AUTO && !conf.imgwin_open_new_win)
               ||type == GIMV_THUMB_VIEW_OPEN_IMAGE_SHARED_WIN))
   {
      iw = gimv_image_win_open_shared_window (thumb->info);
      if (iw)
         iv = iw->iv;

   } else {
      if (type == GIMV_THUMB_VIEW_OPEN_IMAGE_SHARED_WIN) {
         iw = gimv_image_win_open_shared_window (thumb->info);
      } else if (type == GIMV_THUMB_VIEW_OPEN_IMAGE_AUTO) {
         iw = gimv_image_win_open_window_auto (thumb->info);
      } else {
         iw = gimv_image_win_open_window (thumb->info);
      }
      if (iw)
         iv = iw->iv;
   }

   if (iv && g_list_find (gimv_image_view_get_list(), iv)) {
      current = g_list_find (tv->thumblist, thumb);
      if (!listed)
         gimv_image_view_set_list (iv, tv->thumblist, current,
                                   (gpointer) tv,
                                   next_image,
                                   prev_image,
                                   nth_image,
                                   remove_list,
                                   iw);
      g_signal_connect (G_OBJECT (iv), "thumbnail_created",
                          G_CALLBACK (cb_imageview_thumbnail_created), tv);
      node = g_list_find (tv->priv->related_image_view, iv);
      if (!node) {
         gint num;
         tv->priv->related_image_view
            = g_list_append (tv->priv->related_image_view, iv);
         num = g_list_length (tv->priv->related_image_view);
      }
   }

   g_free (filename);
}


void
gimv_thumb_view_popup_menu (GimvThumbView *tv, GimvThumb *thumb,
                            GimvEventButton *event)
{
   GtkWidget *popup_menu, *progs_submenu, *scripts_submenu, *relative;
   GList *thumblist = NULL, *node;
   guint n_menu_items;
   GtkWidget *ifactory;
   GimvMenuItem *menuitem;
   gchar *dirname;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   if (tv->popup_menu) {
      gimv_menu_destroy (tv->popup_menu);
      tv->popup_menu = NULL;
   }

   thumblist = node = gimv_thumb_view_get_selection_list (tv);
   if (!thumblist) return;

   if (!thumb) thumb = thumblist->data;
   g_return_if_fail (GIMV_IS_THUMB (thumb));

   /* create popup menu */
   n_menu_items = sizeof(thumb_button_popup_items)
      / sizeof(thumb_button_popup_items[0]) - 1;
   /* the menu is owned by the thumbnail view (released in
      gimv_thumb_view_destroy ()), so don't bind it to the window */
   popup_menu = menu_create_items(NULL,
                                  thumb_button_popup_items, n_menu_items,
                                  "<ThumbnailButtonPop>", tv);

   /* set sensitive */
   ifactory = (popup_menu);

   menuitem = gimv_menu_get_item (ifactory, "/Open");
   if (!gimv_image_info_is_dir (thumb->info)
       && !gimv_image_info_is_archive (thumb->info))
   {
      gimv_menu_item_set_visible (menuitem, FALSE);
   } else if (gimv_image_info_is_archive (thumb->info)) {
      /* what is opened: told from an image (an archive looks like one) */
      guint pages = gimv_tiff_pages_number (gimv_image_info_get_path (thumb->info));
      gchar *label;

      if (pages)
         label = g_strdup_printf (ngettext ("_Open the %'u Page", "_Open the %'u Pages", pages),
                                  pages);
      else
         label = g_strdup (_("_Open the Archive"));
      gimv_menu_item_set_label (menuitem, label);
      g_free (label);
   }

   menuitem = gimv_menu_get_item (ifactory, "/Open the First Page in New Window");
   if (!gimv_tiff_pages_number (gimv_image_info_get_path (thumb->info)))
      gimv_menu_item_set_visible (menuitem, FALSE);

   menuitem = gimv_menu_get_item (ifactory, "/Open in New Window");
   if (gimv_image_info_is_dir (thumb->info)
       || gimv_image_info_is_archive (thumb->info))
   {
      gimv_menu_item_set_visible (menuitem, FALSE);
   }

   menuitem = gimv_menu_get_item (ifactory, "/Open in Shared Window");
   if (gimv_image_info_is_dir (thumb->info)
       || gimv_image_info_is_archive (thumb->info))
   {
      gimv_menu_item_set_visible (menuitem, FALSE);
   } else if (g_list_length (thumblist) > 1) {
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }

   /* the folder of an image of a collection (the index, ...) */
   menuitem = gimv_menu_get_item (ifactory, "/Open the Folder");
   if (tv->mode != GIMV_THUMB_VIEW_MODE_COLLECTION
       || gimv_image_info_is_in_archive (thumb->info))
   {
      gimv_menu_item_set_visible (menuitem, FALSE);
   } else if (files_loader_query_loading ()) {
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }

   menuitem = gimv_menu_get_item (ifactory, "/Open in External Program");
   if (/* thumbnail_is_dir (thumb) || thumbnail_is_archive (thumb) */
      gimv_image_info_is_in_archive (thumb->info))
   {
      gimv_menu_item_set_visible (menuitem, FALSE);
   } else {
      progs_submenu = create_progs_submenu (tv);
      menu_set_submenu (popup_menu, "/Open in External Program", progs_submenu);
      /* the menu item holds its own reference */
      gimv_menu_destroy (progs_submenu);
   }

   menuitem = gimv_menu_get_item (ifactory, "/Scripts");
   if (/* thumbnail_is_dir (thumb) || thumbnail_is_archive (thumb) */
      gimv_image_info_is_in_archive (thumb->info))
   {
      gimv_menu_item_set_visible (menuitem, FALSE);
   } else {
      scripts_submenu = create_scripts_submenu (tv);
      if (scripts_submenu) {
         menu_set_submenu (popup_menu, "/Scripts", scripts_submenu);
         /* the menu item holds its own reference */
         gimv_menu_destroy (scripts_submenu);
      }
   }

#warning FIXME!!
   menuitem = gimv_menu_get_item (ifactory, "/Update Thumbnail");
   if (gimv_image_info_is_dir (thumb->info)
       || gimv_image_info_is_archive (thumb->info)
       || gimv_image_info_is_movie (thumb->info))
   {
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }

   menuitem = gimv_menu_get_item (ifactory, "/Remove from List");
   if (tv->progress || tv->mode != GIMV_THUMB_VIEW_MODE_COLLECTION) {
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }

   dirname = g_path_get_dirname (gimv_image_info_get_path (thumb->info));
   if (g_list_length (thumblist) < 1 || !iswritable (dirname)
       || tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE)
   {
      if (g_list_length (thumblist) < 1) {
         menuitem = gimv_menu_get_item (ifactory, "/Properties...");
         gimv_menu_item_set_sensitive (menuitem, FALSE);
      }
      menuitem = gimv_menu_get_item (ifactory, "/Move Files To...");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
      menuitem = gimv_menu_get_item (ifactory, "/Rename...");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
      menuitem = gimv_menu_get_item (ifactory, "/File Names to UTF-8...");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
      menuitem = gimv_menu_get_item (ifactory, "/Remove Files...");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }
   g_free (dirname);

   /* the files of one folder */
   if (tv->mode != GIMV_THUMB_VIEW_MODE_DIR) {
      menuitem = gimv_menu_get_item (ifactory, "/File Names to UTF-8...");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }

   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE || g_list_length (thumblist) < 2) {
      menuitem = gimv_menu_get_item (ifactory, "/Join Images...");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }
   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      menuitem = gimv_menu_get_item (ifactory, "/Save Smaller...");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
      menuitem = gimv_menu_get_item (ifactory, "/Copy Files To...");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
      menuitem = gimv_menu_get_item (ifactory, "/Link Files To...");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }

   if (g_list_length (thumblist) > 1) {
      menuitem = gimv_menu_get_item (ifactory, "/Properties...");
      gimv_menu_item_set_sensitive (menuitem, FALSE);
   }

#ifdef ENABLE_EXIF
   {
      const gchar *img_name = gimv_image_info_get_path (thumb->info);
      const gchar *format = gimv_image_detect_type_by_ext (img_name);
      menuitem = gimv_menu_get_item (ifactory, "/Show EXIF Data...");
#ifndef ENABLE_GEXIV2
      /* libexif reads the EXIF data of a JPEG only; with Exiv2 any format
       * (gimv_exif_data_new_from_file ()) */
      if (!format || !*format || g_ascii_strcasecmp(format, "image/jpeg")) {
         gimv_menu_item_set_visible (menuitem, FALSE);
      }
#else
      (void) format;
#endif
      /* in an archive the image is taken out first */
      if (g_list_length (thumblist) > 1)
         gimv_menu_item_set_sensitive (menuitem, FALSE);
   }
#endif /* ENABLE_EXIF */

   /* popup at the pointer (or at the center of the view if the pointer
      is outside, e.g. when opened by the keyboard) */
   tv->popup_menu = popup_menu;

   relative = gimv_bin_get_child (tv->container);
   if (!relative || !gtk_widget_get_realized (relative))
      relative = tv->container;
   if (!gtk_widget_get_realized (relative))
      relative = GTK_WIDGET (tv->tw);
   gimv_menu_popup (popup_menu, relative, -1, -1);

   g_list_free (thumblist);
}


void
gimv_thumb_view_file_operate (GimvThumbView *tv, FileOperateType type)
{
   GList *list = NULL;
   gboolean success = FALSE;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   /* FIXME!! */
   /* not implemented yet */
   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) return;

   list = gimv_thumb_view_get_selected_file_list (tv);
   if (!list) return;

   if (!previous_dir && tv->mode == GIMV_THUMB_VIEW_MODE_DIR) {
      previous_dir = g_strdup (tv->priv->dirname);
   }

   success = files2dir_with_dialog (list, &previous_dir, type,
                                    GTK_WINDOW (tv->tw));

   if (success && type == FILE_MOVE) {
      gimv_thumb_view_refresh_list (tv);
   }

   /* update dest side file list */
   tv = gimv_thumb_view_find_opened_dir (previous_dir);
   if (tv) {
      gimv_thumb_view_refresh_list (tv);
   }

   g_list_foreach (list, (GFunc) g_free, NULL);
   g_list_free (list);
}


/*
 *  the dialog of a new file name: only the name without the extension is
 *  edited, the extension stays (a file without the extension of an image is
 *  not shown here any more); "Change the extension too" edits the whole
 *  name, and a name that loses the extension of an image is asked about
 *  first
 */
typedef struct {
   GMainLoop   *loop;
   const gchar *dir;          /* the folder (bytes) */
   const gchar *old_path;     /* the file now */
   GtkWidget   *taken;        /* "a file of this name is there" */
   GtkWidget   *window;
   GtkWidget   *entry;
   GtkWidget   *ext_label;
   GtkWidget   *ext_check;
   GtkWidget   *warning;
   GtkWidget   *ok_button;
   const gchar *old_ext;      /* ".jpg", NULL: none */
   gboolean     old_known;    /* the old name is of a type shown */
   gboolean     warned;       /* the warning was shown for this text */
   gchar       *result;
} RenameDialog;


static gboolean
rename_whole (RenameDialog *rd)
{
   return !rd->ext_check
      || gtk_check_button_get_active (GTK_CHECK_BUTTON (rd->ext_check));
}


/* the new name as it is in the dialog */
static gchar *
rename_text (RenameDialog *rd)
{
   const gchar *text = gtk_editable_get_text (GTK_EDITABLE (rd->entry));

   if (!text || !*text) return NULL;
   if (rename_whole (rd)) return g_strdup (text);
   return g_strconcat (text, rd->old_ext, NULL);
}


static gboolean
rename_loses_type (RenameDialog *rd, const gchar *name)
{
   if (!rd->old_known || !name || !*name) return FALSE;
   return gimv_image_detect_type_by_ext (name) == NULL;
}


static void
rename_set_warning (RenameDialog *rd, gboolean on)
{
   rd->warned = on;
   gtk_widget_set_visible (rd->warning, on);
   gtk_button_set_label (GTK_BUTTON (rd->ok_button),
                         on ? _("Rename _without It") : _("_OK"));
   /* the room of the warning given back */
   if (!on)
      gtk_window_set_default_size (GTK_WINDOW (rd->window),
                                   gtk_widget_get_width (rd->window), 1);
}


static void
cb_rename_changed (GtkEditable *editable, RenameDialog *rd)
{
   if (rd->warned) rename_set_warning (rd, FALSE);
   gtk_widget_set_visible (rd->taken, FALSE);
}


/* the new name is of another file there: as when several are renamed,
   nothing is overwritten */
static gboolean
rename_taken (RenameDialog *rd, const gchar *name)
{
   gchar *bytes = charset_internal_to_locale (name), *path;
   struct stat st;
   gboolean taken;

   if (!bytes) return FALSE;
   path = g_build_filename (rd->dir, bytes, NULL);
   taken = strcmp (path, rd->old_path) && !lstat (path, &st);
   g_free (path);
   g_free (bytes);
   return taken;
}


/* the extension into the entry (or out of it) */
static void
cb_rename_ext_toggled (GtkCheckButton *check, RenameDialog *rd)
{
   const gchar *text = gtk_editable_get_text (GTK_EDITABLE (rd->entry));
   gchar *name;

   if (gtk_check_button_get_active (check)) {
      name = g_strconcat (text, rd->old_ext, NULL);
   } else if (g_str_has_suffix (text, rd->old_ext) && strlen (text) > strlen (rd->old_ext)) {
      name = g_strndup (text, strlen (text) - strlen (rd->old_ext));
   } else {
      name = g_strdup (text);
   }
   gtk_widget_set_visible (rd->ext_label, !gtk_check_button_get_active (check));
   gtk_editable_set_text (GTK_EDITABLE (rd->entry), name);
   gtk_widget_grab_focus (rd->entry);
   gtk_editable_set_position (GTK_EDITABLE (rd->entry), -1);
   g_free (name);
   if (rd->warned) rename_set_warning (rd, FALSE);
}


static void
cb_rename_ok (GtkWidget *widget, RenameDialog *rd)
{
   gchar *name = rename_text (rd);

   if (!name) return;
   if (rename_taken (rd, name)) {
      gtk_widget_set_visible (rd->taken, TRUE);
      g_free (name);
      return;
   }
   /* asked once; OK again renames as it is */
   if (!rd->warned && rename_loses_type (rd, name)) {
      rename_set_warning (rd, TRUE);
      g_free (name);
      return;
   }
   rd->result = name;
   gtk_window_destroy (GTK_WINDOW (rd->window));
}


static void
cb_rename_cancel (GtkWidget *widget, RenameDialog *rd)
{
   gtk_window_destroy (GTK_WINDOW (rd->window));
}


static void
cb_rename_destroy (GtkWidget *window, RenameDialog *rd)
{
   g_main_loop_quit (rd->loop);
}


static gchar *
rename_dialog (const gchar *name, const gchar *old_path, GtkWindow *parent)
{
   RenameDialog rd = { 0 };
   gchar *dir = g_path_get_dirname (old_path);
   GtkWidget *vbox, *hbox, *label, *box;
   const gchar *dot = strrchr (name, '.');
   gchar *ext = NULL, *stem, *text;

   if (dot && dot != name && dot[1]) ext = g_strdup (dot);
   rd.old_ext = ext;
   rd.dir = dir;
   rd.old_path = old_path;
   rd.old_known = gimv_image_detect_type_by_ext (name) != NULL;
   stem = ext ? g_strndup (name, dot - name) : g_strdup (name);

   rd.window = gtk_window_new ();
   gtk_window_set_title (GTK_WINDOW (rd.window), _("Rename a File"));
   gtk_window_set_modal (GTK_WINDOW (rd.window), TRUE);
   if (parent) gtk_window_set_transient_for (GTK_WINDOW (rd.window), parent);
   gtk_window_set_default_size (GTK_WINDOW (rd.window), 480, -1);
   g_signal_connect (rd.window, "destroy", G_CALLBACK (cb_rename_destroy), &rd);
   {
      GtkEventController *keys = gtk_shortcut_controller_new ();
      gtk_shortcut_controller_add_shortcut (GTK_SHORTCUT_CONTROLLER (keys),
         gtk_shortcut_new (gtk_keyval_trigger_new (GDK_KEY_Escape, 0),
                           gtk_named_action_new ("window.close")));
      gtk_widget_add_controller (rd.window, keys);
   }

   vbox = gtk_box_new (GTK_ORIENTATION_VERTICAL, 8);
   gtk_widget_set_margin_top (vbox, 12);
   gtk_widget_set_margin_bottom (vbox, 12);
   gtk_widget_set_margin_start (vbox, 12);
   gtk_widget_set_margin_end (vbox, 12);
   gtk_window_set_child (GTK_WINDOW (rd.window), vbox);

   hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
   label = gtk_label_new_with_mnemonic (_("_New file name:"));
   gtk_box_append (GTK_BOX (hbox), label);
   rd.entry = gtk_entry_new ();
   gtk_widget_set_hexpand (rd.entry, TRUE);
   gtk_editable_set_text (GTK_EDITABLE (rd.entry), stem);
   gtk_label_set_mnemonic_widget (GTK_LABEL (label), rd.entry);
   g_signal_connect (rd.entry, "activate", G_CALLBACK (cb_rename_ok), &rd);
   gtk_box_append (GTK_BOX (hbox), rd.entry);
   if (ext) {
      rd.ext_label = gtk_label_new (ext);
      gtk_box_append (GTK_BOX (hbox), rd.ext_label);
   }
   gtk_box_append (GTK_BOX (vbox), hbox);

   if (ext) {
      rd.ext_check = gtk_check_button_new_with_mnemonic (_("Change the _extension too"));
      g_signal_connect (rd.ext_check, "toggled", G_CALLBACK (cb_rename_ext_toggled), &rd);
      gtk_box_append (GTK_BOX (vbox), rd.ext_check);
   }

   text = ext
      ? g_strdup_printf (_("The new name has no extension of an image (it had %s): "
                           "the file will not be shown as an image.  Rename it so?"), ext)
      : g_strdup (_("The new name has no extension of an image: the file will not be "
                    "shown as an image.  Rename it so?"));
   rd.warning = gtk_label_new (text);
   g_free (text);
   gtk_label_set_wrap (GTK_LABEL (rd.warning), TRUE);
   gtk_label_set_max_width_chars (GTK_LABEL (rd.warning), 50);
   gtk_label_set_xalign (GTK_LABEL (rd.warning), 0.0);
   gtk_widget_add_css_class (rd.warning, "warning");
   gtk_widget_set_visible (rd.warning, FALSE);
   gtk_box_append (GTK_BOX (vbox), rd.warning);

   rd.taken = gtk_label_new (_("A file of this name is there: choose another name "
                               "(nothing is overwritten)."));
   gtk_label_set_xalign (GTK_LABEL (rd.taken), 0.0);
   gtk_widget_add_css_class (rd.taken, "error");
   gtk_widget_set_visible (rd.taken, FALSE);
   gtk_box_append (GTK_BOX (vbox), rd.taken);

   box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 8);
   gtk_widget_set_halign (box, GTK_ALIGN_END);
   {
      GtkWidget *cancel = gtk_button_new_with_mnemonic (_("_Cancel"));
      g_signal_connect (cancel, "clicked", G_CALLBACK (cb_rename_cancel), &rd);
      gtk_box_append (GTK_BOX (box), cancel);
   }
   rd.ok_button = gtk_button_new_with_mnemonic (_("_OK"));
   gtk_widget_add_css_class (rd.ok_button, "suggested-action");
   g_signal_connect (rd.ok_button, "clicked", G_CALLBACK (cb_rename_ok), &rd);
   gtk_box_append (GTK_BOX (box), rd.ok_button);
   gtk_box_append (GTK_BOX (vbox), box);

   g_signal_connect (rd.entry, "changed", G_CALLBACK (cb_rename_changed), &rd);

   gtk_widget_grab_focus (rd.entry);

   rd.loop = g_main_loop_new (NULL, FALSE);
   gtk_window_present (GTK_WINDOW (rd.window));
   g_main_loop_run (rd.loop);
   g_main_loop_unref (rd.loop);
   g_free (stem);
   g_free (ext);
   g_free (dir);
   return rd.result;
}


void
gimv_thumb_view_rename_extras (GimvThumb *thumb, const gchar *dest_path)
{
   g_return_if_fail (GIMV_IS_THUMB (thumb) && thumb->info && dest_path);
   gimv_thumb_view_rename_extras_from (thumb, gimv_image_info_get_path (thumb->info),
                                       dest_path);
}


/* the file of thumb renamed from src_path to dest_path (it may have been
   renamed before: its info not read again yet): its cache, comment and
   bookmark go with it */
void
gimv_thumb_view_rename_extras_from (GimvThumb *thumb, const gchar *src_path,
                                    const gchar *dest_path)
{
   const gchar *cache_type;
   gchar *src_cache_path, *dest_cache_path, *src_comment, *dest_comment;

   g_return_if_fail (GIMV_IS_THUMB (thumb) && src_path && dest_path);

   /* rename cache */
   cache_type = gimv_thumb_get_cache_type (thumb);
   if (cache_type) {
      src_cache_path = gimv_thumb_cache_get_path (src_path, cache_type);
      dest_cache_path = gimv_thumb_cache_get_path (dest_path, cache_type);
      if (rename (src_cache_path, dest_cache_path) < 0)
         g_print (_("Failed to rename cache file: %s\n"), dest_path);
      g_free (src_cache_path);
      g_free (dest_cache_path);
   }

   /* rename comment */
   src_comment = gimv_comment_find_file (src_path);
   if (src_comment) {
      dest_comment = gimv_comment_get_path (dest_path);
      if (rename (src_comment, dest_comment) < 0)
         g_print (_("Failed to rename comment file: %s\n"), dest_comment);
      g_free (src_comment);
      g_free (dest_comment);
   }

   /* the bookmark goes with it */
   if (!g_file_test (src_path, G_FILE_TEST_EXISTS)
       && g_file_test (dest_path, G_FILE_TEST_EXISTS))
      gimv_bookmark_move (src_path, dest_path);
}


/* a file renamed from src_path to dest_path without a thumbnail of it
   (gimv-ctl): its caches of every kind, comment and bookmark go with it */
void
gimv_thumb_view_rename_extras_path (const gchar *src_path, const gchar *dest_path)
{
   GList *types = gimv_thumb_cache_get_loader_list (), *node;
   gchar *src_comment;

   g_return_if_fail (src_path && dest_path);

   for (node = types; node; node = g_list_next (node)) {
      const gchar *type = node->data;
      gchar *src_cache, *dest_cache;

      if (!type || !gimv_thumb_cache_exists (src_path, type)) continue;
      src_cache = gimv_thumb_cache_get_path (src_path, type);
      dest_cache = gimv_thumb_cache_get_path (dest_path, type);
      if (dest_cache) {
         /* moved to another folder: its folder of caches may not be there */
         gchar *dir = g_path_get_dirname (dest_cache);
         g_mkdir_with_parents (dir, 0700);
         g_free (dir);
      }
      if (src_cache && dest_cache && strcmp (src_cache, dest_cache)
          && rename (src_cache, dest_cache) < 0)
         g_print (_("Failed to rename cache file: %s\n"), dest_path);
      g_free (src_cache);
      g_free (dest_cache);
   }
   g_list_free (types);

   src_comment = gimv_comment_find_file (src_path);
   if (src_comment) {
      gchar *dest_comment = gimv_comment_get_path (dest_path);
      gchar *dir = g_path_get_dirname (dest_comment);
      g_mkdir_with_parents (dir, 0700);
      if (rename (src_comment, dest_comment) < 0)
         g_print (_("Failed to rename comment file: %s\n"), dest_comment);
      g_free (dir);
      g_free (src_comment);
      g_free (dest_comment);
   }

   if (!g_file_test (src_path, G_FILE_TEST_EXISTS)
       && g_file_test (dest_path, G_FILE_TEST_EXISTS))
      gimv_bookmark_move (src_path, dest_path);
}


void
gimv_thumb_view_rename_file (GimvThumbView *tv)
{
   GimvThumb *thumb;
   GList *thumblist;
   const gchar *src_file;
   gchar *dest_file, *dest_path;
   gchar message[BUF_SIZE], *dirname;
   gboolean exist;
   struct stat dest_st;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   /* FIXME!! */
   /* not implemented yet */
   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) return;

   thumblist = gimv_thumb_view_get_selection_list (tv);
   if (!thumblist) return;
   /* several: renamed together (numbers, the date taken, ...) */
   if (g_list_length (thumblist) > 1) {
      gimv_rename_files_dialog (tv, thumblist);
      return;
   }

   thumb = thumblist->data;
   if (!thumb) return;

   {   /********** convert charset **********/
      gchar *tmpstr, *src_file_internal;

      src_file = fileutil_basename(gimv_image_info_get_path (thumb->info));
      src_file_internal = charset_to_internal (src_file,
                                               conf.charset_filename,
                                               conf.charset_auto_detect_fn,
                                               conf.charset_filename_mode);

      if (!src_file_internal) return;
      tmpstr = rename_dialog (src_file_internal, gimv_image_info_get_path (thumb->info),
                             GTK_WINDOW (tv->tw));
      g_free (src_file_internal);
      src_file_internal = NULL;

      if (!tmpstr) return;

      dest_file = charset_internal_to_locale (tmpstr);
      g_free (tmpstr);
      if (!dest_file) return;
   }

   if (!strcmp (src_file, dest_file)) goto ERROR0;

   dirname = g_path_get_dirname (gimv_image_info_get_path (thumb->info));
   dest_path = g_strconcat (dirname, "/", fileutil_basename (dest_file), NULL);
   g_free (dirname);
   /* never over another file (the dialog said so; taken since) */
   exist = !lstat(dest_path, &dest_st);
   if (exist) {
      gchar *tmpstr = charset_to_internal (fileutil_basename (dest_file),
                                           conf.charset_filename,
                                           conf.charset_auto_detect_fn,
                                           conf.charset_filename_mode);
      g_snprintf (message, BUF_SIZE,
                  _("A file of this name is there: %s\n\nNothing is overwritten."),
                  tmpstr ? tmpstr : "");
      g_free (tmpstr);
      gtkutil_message_dialog (_("File exists!"), message, GTK_WINDOW (tv->tw));
      goto ERROR1;
   }

   /* rename file!! */
   if (!gimv_rename_no_replace (gimv_image_info_get_path (thumb->info), dest_path)) {
      {   /********** convert charset **********/
         gchar *tmpstr;

         tmpstr = charset_to_internal (gimv_image_info_get_path (thumb->info),
                                       conf.charset_filename,
                                       conf.charset_auto_detect_fn,
                                       conf.charset_filename_mode);

         g_snprintf (message, BUF_SIZE,
                     _("Failed to rename file:\n%s"),
                     tmpstr);

         g_free (tmpstr);
      }

      gtkutil_message_dialog (_("Error!"), message,
                              GTK_WINDOW (tv->tw));
   }

   gimv_thumb_view_rename_extras (thumb, dest_path);

   gimv_thumb_view_refresh_list (tv);

ERROR1:
   g_free (dest_path);
ERROR0:
   g_free (dest_file);
}


gboolean
gimv_thumb_view_delete_files (GimvThumbView *tv)
{
   GimvThumbWin *tw;
   GList *selection;
   GList *filelist = NULL, *list;
   gboolean retval;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);

   /* FIXME!! */
   /* not implemented yet */
   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) return FALSE;

   tw = tv->tw;
   g_return_val_if_fail (GIMV_IS_THUMB_WIN (tw), FALSE);

   selection = gimv_thumb_view_get_selection_list (tv);
   if (!selection) return FALSE;

   /* convert to filename list */
   for (list = selection; list; list = g_list_next (list)) {
      GimvThumb *thumb = list->data;
      const gchar *filename;

      if (!thumb) continue;
      filename = gimv_image_info_get_path (thumb->info);
      if (filename && *filename)
         filelist = g_list_append (filelist, (gpointer) filename);
   }

   /* do delete */
   retval = delete_files (filelist, CONFIRM_ASK,
                          GTK_WINDOW (tv->tw));

   if (retval) {
      gimv_thumb_view_refresh_list (tv);
      if (tw->show_dirview)
         dirview_refresh_list (tw->dv);
   }

   g_list_free (filelist);
   g_list_free (selection);

   return retval;
}


static GtkWidget *
create_scripts_submenu (GimvThumbView *tv)
{
   GtkWidget *menu;
   GimvMenuItem *menu_item;
   GList *tmplist = NULL, *filelist = NULL, *list;
   const gchar *dirlist;
   gchar **dirs;
   gint i, flags;

   if (conf.scripts_use_default_search_dir_list)
      dirlist = SCRIPTS_DEFAULT_SEARCH_DIR_LIST;
   else
      dirlist = conf.scripts_search_dir_list;

   if (!dirlist || !*dirlist) return NULL;

   dirs = g_strsplit (dirlist, ",", -1);
   if (!dirs) return NULL;

   menu = gimv_menu_new (NULL);

   flags = 0 | GETDIR_FOLLOW_SYMLINK;
   for (i = 0; dirs[i]; i++) {
      if (!*dirs || !isdir (dirs[i])) continue;
      get_dir (dirs[i], flags, &tmplist, NULL);
      filelist = g_list_concat (filelist, tmplist);
   }
   g_strfreev (dirs);

   for (list = filelist; list; list = g_list_next (list)) {
      gchar *filename = list->data;
      gchar *label;

      if (!filename || !*filename || !isexecutable(filename)) continue;

      if (conf.scripts_show_dialog)
         label = g_strconcat (fileutil_basename (filename), "...", NULL);
      else
         label = g_strdup (fileutil_basename (filename));

      menu_item = gimv_menu_append_item (menu, label,
                                         (GimvMenuActivateFunc) cb_open_image_by_script,
                                         tv);
      if (menu_item)
         g_object_set_data_full (G_OBJECT (menu_item),
                                 "script",
                                 g_strdup (filename),
                                 (GDestroyNotify) g_free);

      g_free (label);
   }

   g_list_foreach (filelist, (GFunc) g_free, NULL);
   g_list_free (filelist);

   return menu;
}


static void
gimv_thumb_view_reset_load_priority (GimvThumbView *tv)
{
   GList *node, *tmp_list = NULL;
   gboolean in_view;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   if (!tv->load_list) return;
   node = g_list_last (tv->load_list);
   g_return_if_fail (tv->vfuncs);

   if (!tv->vfuncs->is_in_view) return;

   while (node) {
      GimvThumb *thumb = node->data;
      node = g_list_previous (node);

      in_view = tv->vfuncs->is_in_view (tv, thumb);
      if (in_view) {
         tv->load_list = g_list_remove (tv->load_list, thumb);
         tmp_list = g_list_prepend (tmp_list, thumb);
      }
   }

   if (tmp_list)
      tv->load_list = g_list_concat (tmp_list, tv->load_list);
}


static void
gimv_thumb_view_set_scrollbar_callback (GimvThumbView *tv)
{
   GtkAdjustment *hadj, *vadj;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   hadj = gtk_scrolled_window_get_hadjustment (
               GTK_SCROLLED_WINDOW (tv->container));
   vadj = gtk_scrolled_window_get_vadjustment (
               GTK_SCROLLED_WINDOW (tv->container));

   g_signal_connect (G_OBJECT (hadj),
                       "value_changed",
                       G_CALLBACK (cb_thumbview_scrollbar_value_changed),
                       tv);
   g_signal_connect (G_OBJECT (vadj),
                       "value_changed",
                       G_CALLBACK (cb_thumbview_scrollbar_value_changed),
                       tv);
}


static void
gimv_thumb_view_remove_scrollbar_callback (GimvThumbView *tv)
{
   GtkAdjustment *hadj, *vadj;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   hadj = gtk_scrolled_window_get_hadjustment (GTK_SCROLLED_WINDOW (tv->container));
   vadj = gtk_scrolled_window_get_vadjustment (GTK_SCROLLED_WINDOW (tv->container));

   g_signal_handlers_disconnect_by_func (G_OBJECT (hadj),
                                  G_CALLBACK (cb_thumbview_scrollbar_value_changed),
                                  tv);
   g_signal_handlers_disconnect_by_func (G_OBJECT (vadj),
                                  G_CALLBACK (cb_thumbview_scrollbar_value_changed),
                                  tv);
}


static GCompareFunc
gimv_thumb_view_get_compare_func (GimvThumbView *tv, gboolean *reverse)
{
   GimvSortItem item;
   GimvSortFlag flags;
   GCompareFunc func = NULL;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);

   item = gimv_thumb_view_tab_sort (tv, (gint *) &flags);

   /* sort thumbnail */
   if (item == GIMV_SORT_NAME)
      func = comp_func_spel;
   else if (item == GIMV_SORT_SIZE)
      func = comp_func_size;
   else if (item == GIMV_SORT_ATIME)
      func = comp_func_atime;
   else if (item == GIMV_SORT_MTIME)
      func = comp_func_mtime;
   else if (item == GIMV_SORT_CTIME)
      func = comp_func_ctime;
   else if (item == GIMV_SORT_TYPE)
      func = comp_func_type;
   else if (item == GIMV_SORT_WIDTH)
      func = comp_func_width;
   else if (item == GIMV_SORT_HEIGHT)
      func = comp_func_height;
   else if (item == GIMV_SORT_AREA)
      func = comp_func_area;
   else if (item == GIMV_SORT_DATE)
      func = comp_func_date;
   else if (item == GIMV_SORT_BOOKMARK)
      func = comp_func_bookmark;

   if (reverse) {
      if ((flags & GIMV_SORT_REVERSE))
         *reverse = TRUE;
      else
         *reverse = FALSE;
   }

   return func;
}



/******************************************************************************
 *
 *   Public Functions.
 *
 ******************************************************************************/
/* the bookmarks changed: the thumbnails whose star is to change are shown
   again (the views draw it from thumb->bookmarked) */
static void
cb_bookmarks_changed (gpointer data)
{
   GList *tv_node, *node;

   for (tv_node = GimvThumbViewList; tv_node; tv_node = g_list_next (tv_node)) {
      GimvThumbView *tv = tv_node->data;

      if (!GIMV_IS_THUMB_VIEW (tv)) continue;
      for (node = tv->thumblist; node; node = g_list_next (node)) {
         GimvThumb *thumb = node->data;
         gboolean now;

         if (!GIMV_IS_THUMB (thumb) || !thumb->info) continue;
         now = gimv_bookmark_has_info (thumb->info);
         if (now == thumb->bookmarked) continue;
         thumb->bookmarked = now;
         if (tv->vfuncs && tv->vfuncs->update_thumb)
            tv->vfuncs->update_thumb (tv, thumb, tv->summary_mode);
      }
   }
}


GList *
gimv_thumb_view_get_list (void)
{
   return GimvThumbViewList;
}


void
gimv_thumb_view_update_info (GimvImageInfo *info)
{
   gchar *path;
   GList *tv_node, *node;

   g_return_if_fail (info);

   path = gimv_image_info_get_path_with_archive (info);
   if (!path) return;

   for (tv_node = GimvThumbViewList; tv_node; tv_node = g_list_next (tv_node)) {
      GimvThumbView *tv = tv_node->data;

      if (!GIMV_IS_THUMB_VIEW (tv) || !tv->vfuncs || !tv->vfuncs->update_thumb)
         continue;

      for (node = tv->thumblist; node; node = g_list_next (node)) {
         GimvThumb *thumb = node->data;
         gchar *thumb_path;

         if (!GIMV_IS_THUMB (thumb) || !thumb->info) continue;
         if (thumb->info != info) {
            thumb_path = gimv_image_info_get_path_with_archive (thumb->info);
            if (!thumb_path || strcmp (thumb_path, path)) {
               g_free (thumb_path);
               continue;
            }
            g_free (thumb_path);
         }
         tv->vfuncs->update_thumb (tv, thumb, tv->summary_mode);
      }
   }

   g_free (path);
}


/* the thumbnails of the image made again (turned in the image window):
 * from the cache when there is one */
void
gimv_thumb_view_reload_thumbnail (GimvImageInfo *info)
{
   gchar *path;
   GList *tv_node, *node;

   g_return_if_fail (info);

   path = gimv_image_info_get_path_with_archive (info);
   if (!path) return;

   for (tv_node = GimvThumbViewList; tv_node; tv_node = g_list_next (tv_node)) {
      GimvThumbView *tv = tv_node->data;

      if (!GIMV_IS_THUMB_VIEW (tv) || !tv->vfuncs || !tv->vfuncs->update_thumb)
         continue;

      for (node = tv->thumblist; node; node = g_list_next (node)) {
         GimvThumb *thumb = node->data;
         gchar *thumb_path;

         if (!GIMV_IS_THUMB (thumb) || !thumb->info || !thumb->thumbnail) continue;
         if (thumb->info != info) {
            thumb_path = gimv_image_info_get_path_with_archive (thumb->info);
            if (!thumb_path || strcmp (thumb_path, path)) {
               g_free (thumb_path);
               continue;
            }
            g_free (thumb_path);
         }
         if (!gimv_thumb_load_quick (thumb, tv->thumb_size, LOAD_CACHE))
            gimv_thumb_load (thumb, tv->thumb_size, LOAD_CACHE);
         tv->vfuncs->update_thumb (tv, thumb, tv->summary_mode);
      }
   }

   g_free (path);
}


static void
gimv_thumb_view_destroy_dupl_win_relation (GimvDuplWin *sw,GimvThumbView *tv)
{
   g_return_if_fail (GIMV_IS_DUPL_WIN (sw));
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   gimv_dupl_win_unset_relation (sw);
   g_signal_handlers_disconnect_by_func (G_OBJECT (sw),
                                  G_CALLBACK (cb_dupl_win_destroy),
                                  tv);
}


const gchar *
gimv_thumb_view_get_path (GimvThumbView *tv)
{
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);

   if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR) {
      return tv->priv->dirname;
   } else if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      return tv->priv->archive->filename;
   }

   return NULL;
}


GimvThumbView *
gimv_thumb_view_find_opened_dir (const gchar *path)
{
   GList *node;

   if (!path) return NULL;

   for (node = GimvThumbViewList; node; node = g_list_next (node)) {
      GimvThumbView *tv  = node->data;

      if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR &&
          tv->priv && tv->priv->dirname &&
          !strcmp (path, tv->priv->dirname))
      {
         return tv;
      }
   }

   return NULL;
}


/* the archive the tab shows (NULL for a folder or a collection) */
FRArchive *
gimv_thumb_view_get_archive (GimvThumbView *tv)
{
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);

   if (tv->mode != GIMV_THUMB_VIEW_MODE_ARCHIVE || !tv->priv) return NULL;
   return tv->priv->archive;
}


GimvThumbView *
gimv_thumb_view_find_opened_archive (const gchar *path)
{
   GimvThumbView *tv;
   GList *node;

   if (!path) return NULL;

   node = g_list_first (GimvThumbViewList);
   while (node) {
      tv = node->data;
      if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE
          && tv->priv->archive
          && !strcmp (path, tv->priv->archive->filename))
      {
         return tv;
      }
      node = g_list_next (node);
   }

   return NULL;
}


gint
gimv_thumb_view_get_sort (GimvThumbView *tv, gint *flags)
{
   gint keep;
   GimvSortFlag f = 0;
   GimvSortItem item;

   *flags = 0;
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), GIMV_SORT_NONE);

   keep = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (tv), GIMV_THUMB_VIEW_KEEP_ORDER));
   if (keep & 0x10000) {
      *flags = keep & 0xff;
      return (keep >> 8) & 0xff;
   }
   if (keep) return GIMV_SORT_NONE;
   if (!tv->tw) return GIMV_SORT_NONE;
   item = gimv_thumb_view_tab_sort (tv, (gint *) &f);
   *flags = f;
   return item;
}


void
gimv_thumb_view_sort_data (GimvThumbView *tv)
{
   GCompareFunc func;
   gboolean reverse = FALSE;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   /* in the order given (the bookmarks: newest first), until a sort is
    * chosen in the menu */
   if (g_object_get_data (G_OBJECT (tv), GIMV_THUMB_VIEW_KEEP_ORDER)) return;

   func = gimv_thumb_view_get_compare_func (tv, &reverse);
   g_return_if_fail (func);

   if (func == comp_func_date) {
      GList *node;
      sort_date_keys = g_hash_table_new_full (g_direct_hash, g_direct_equal,
                                              NULL, g_free);
      for (node = tv->thumblist; node; node = g_list_next (node)) {
         GimvThumb *thumb = node->data;
         gchar buf[32];
         const gchar *d = thumb && thumb->info
            ? gimv_image_info_get_date_taken (thumb->info, buf) : NULL;
         g_hash_table_insert (sort_date_keys, thumb, g_strdup (d ? d : ""));
      }
   }
   tv->thumblist = g_list_sort (tv->thumblist, func);
   g_clear_pointer (&sort_date_keys, g_hash_table_unref);
   if (reverse)
      tv->thumblist = g_list_reverse (tv->thumblist);
   thumblist_changed (tv);
}


/* #define ENABLE_THUMB_LOADER_TIMER 0 */
gboolean
gimv_thumb_view_load_thumbnails (GimvThumbView *tv, GList *loadlist,
                                 const gchar *dest_mode)
{
#ifdef ENABLE_THUMB_LOADER_TIMER
   GTimer *timer;
   gdouble etime;
   gulong mtime;
#endif /* ENABLE_THUMB_LOADER_TIMER */
   FilesLoader *files = tv->progress;
   gint pos;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv) && loadlist, FALSE);
   g_return_val_if_fail (plugin_list, FALSE);

#ifdef ENABLE_THUMB_LOADER_TIMER
   timer = g_timer_new ();
   g_timer_start (timer);
   g_print ("timer started\n");
#endif /* ENABLE_THUMB_LOADER_TIMER */

   g_return_val_if_fail (tv->vfuncs, FALSE);

   if (tv->priv->windowed) {
      /* nothing is loaded here: the window loads what is near the
       * visible part while gimv stays free */
      tv->priv->load_type = LOAD_CACHE;
      if (files->thumb_load_type == CREATE_THUMB) {
         /* "Update All Thumbnails": all of them made again, those near
          * the view first, the rest in the background */
         GList *node;
         g_clear_pointer (&tv->priv->recreate, g_hash_table_unref);
         tv->priv->recreate = g_hash_table_new (g_direct_hash, g_direct_equal);
         for (node = loadlist; node; node = g_list_next (node))
            g_hash_table_add (tv->priv->recreate, node->data);
         tv->priv->recreate_total = g_hash_table_size (tv->priv->recreate);
         tv->priv->recreate_pos = 0;
         if (tv->priv->recreate_total == 0)
            g_clear_pointer (&tv->priv->recreate, g_hash_table_unref);
      }
      tv->priv->window_started = TRUE;
      window_request (tv, 0);
      return TRUE;
   }

   /* load thumbnail!! */
   tv->load_list = g_list_copy (loadlist);
   gimv_thumb_view_reset_load_priority (tv);

   tv->progress->window = GTK_WIDGET (tv->tw);
   tv->progress->progressbar = tv->tw->progressbar;
   tv->progress->num = g_list_length (loadlist);
   tv->progress->pos = 0;
   gimv_thumb_win_set_statusbar_page_info (tv->tw,
                                           GIMV_THUMB_WIN_CURRENT_PAGE);

   for (pos = 1; tv->load_list && files->status < CANCEL; pos++) {
      GimvThumb *thumb;

      gimv_flush_events ();

      thumb = tv->load_list->data;

      gimv_thumb_load (thumb, tv->thumb_size, files->thumb_load_type);

      if (tv->vfuncs->update_thumb)
         tv->vfuncs->update_thumb (tv, thumb, dest_mode);

      if(files->status < 0) {
         GimvThumbViewList = g_list_remove (GimvThumbViewList, tv);
         g_object_unref (G_OBJECT (tv));
         break;
      } else {
         /* update progress info */
         tv->progress->now_file = gimv_image_info_get_path (thumb->info);
         tv->progress->pos = pos;
         gimv_thumb_win_loading_update_progress (tv->tw,
                                                 GIMV_THUMB_WIN_CURRENT_PAGE);
      }

      tv->load_list = g_list_remove (tv->load_list, thumb);
   }

   if (tv->load_list) {
      g_list_free (tv->load_list);
      tv->load_list = NULL;
   }

   gtk_progress_bar_set_show_text (GTK_PROGRESS_BAR (files->progressbar), FALSE);
   gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR(files->progressbar), 0.0);

#ifdef ENABLE_THUMB_LOADER_TIMER
   g_timer_stop (timer);
   g_print ("timer stopped\n");
   etime = g_timer_elapsed (timer, &mtime);
   g_print ("elapsed time = %f sec\n", etime);
   g_timer_destroy (timer);
#endif /* ENABLE_THUMB_LOADER_TIMER */

   return TRUE;
}


gboolean
gimv_thumb_view_append_thumbnail (GimvThumbView *tv, FilesLoader *files,
                                  gboolean force)
{
   GList *loadlist = NULL;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv) && files, FALSE);
   g_return_val_if_fail (tv->vfuncs, FALSE);

   if (!tv || !files || (tv->mode == GIMV_THUMB_VIEW_MODE_DIR && !force)) {
      return FALSE;
   }

   tv->progress = files;

   gimv_thumb_view_insert_thumb_frames (tv, files->filelist);

   if (tv->vfuncs->get_load_list)
      loadlist = tv->vfuncs->get_load_list (tv);

   if (loadlist) {
      gimv_thumb_view_load_thumbnails (tv, loadlist, tv->summary_mode);
      g_list_free (loadlist);
   }

   tv->progress = NULL;

   if (files->status >= 0)
      gimv_thumb_win_set_statusbar_page_info (tv->tw,
                                              GIMV_THUMB_WIN_CURRENT_PAGE);

   return TRUE;
}


static void gimv_thumb_view_redraw (GimvThumbView *tv, const gchar *mode,
                                    GtkWidget *scroll_win);

/* the stats of files shown before them (gimv_image_info_get_stat_later ()):
   paths[i] has sts[i]; their rows show the size and the dates, their
   thumbnails are loaded; all known, sorted again if by them */
void
gimv_thumb_view_set_stats (GimvThumbView *tv, const gchar * const *paths,
                           const struct stat *sts, guint n)
{
   GimvThumbViewPriv *priv;
   guint i;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   priv = tv->priv;
   if (!priv || !priv->stat_later) return;

   for (i = 0; i < n; i++) {
      GimvImageInfo *info = gimv_image_info_get_stat_later (paths[i]);
      GimvThumb *thumb;

      if (!info) continue;
      thumb = g_hash_table_lookup (priv->stat_later, info);
      if (thumb) {
         g_hash_table_remove (priv->stat_later, info);
         if (gimv_image_info_set_stat (info, &sts[i])) {
            tv->filesize += sts[i].st_size;
            if (tv->tw) tv->tw->filesize += sts[i].st_size;
         }
         if (tv->vfuncs && tv->vfuncs->update_thumb)
            tv->vfuncs->update_thumb (tv, thumb, tv->summary_mode);
      }
      gimv_image_info_unref (info);
   }

   if (priv->windowed) window_request (tv, 0);

   if (!g_hash_table_size (priv->stat_later)) {
      GimvSortFlag flags = 0;
      GimvSortItem item = tv->tw ? gimv_thumb_view_tab_sort (tv, (gint *) &flags) : GIMV_SORT_NAME;

      g_clear_pointer (&priv->stat_later, g_hash_table_unref);
      if (item == GIMV_SORT_SIZE || item == GIMV_SORT_ATIME || item == GIMV_SORT_MTIME
          || item == GIMV_SORT_CTIME || item == GIMV_SORT_DATE)
         gimv_thumb_view_redraw (tv, tv->summary_mode, tv->container);
      if (tv->tw)
         gimv_thumb_win_set_statusbar_page_info (tv->tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   }
}


/* the stats of all the files shown not read: none of them was there */
void
gimv_thumb_view_stats_given_up (GimvThumbView *tv)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   if (tv->priv) g_clear_pointer (&tv->priv->stat_later, g_hash_table_unref);
}


void
gimv_thumb_view_clear (GimvThumbView *tv)
{
   GimvThumb *thumb;
   GList *node;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   g_return_if_fail (tv->vfuncs);
   g_return_if_fail (!tv->progress);

   if (tv->vfuncs->freeze)
      tv->vfuncs->freeze (tv);

   window_stop (tv);

   /* from the last one, without changing thumblist on the way: the views
    * find a thumbnail by its position, and the list is dropped at once
    * afterwards (tens of thousands of thumbnails).  A view may empty
    * itself at once on the first one (gimv_thumb_view_is_clearing ()):
    * one by one, a list of 80,000 took minutes. */
   tv->priv->clearing = TRUE;
   for (node = g_list_last (tv->thumblist); node; node = g_list_previous (node)) {
      thumb = node->data;
      if (GIMV_IS_THUMB (thumb))
         tv->vfuncs->remove_thumb (tv, thumb);
   }
   for (node = tv->thumblist; node; node = g_list_next (node)) {
      thumb = node->data;
      if (!GIMV_IS_THUMB (thumb)) continue;
      /* update file num info (gimv_thumb_view_remove_thumb_data ()) */
      tv->tw->filenum--;
      tv->tw->filesize -= thumb->info->st.st_size;
      tv->filenum--;
      tv->filesize -= thumb->info->st.st_size;
      g_object_unref (G_OBJECT (thumb));
   }
   tv->priv->clearing = FALSE;
   g_clear_pointer (&tv->priv->stat_later, g_hash_table_unref);
   g_list_free (tv->thumblist);
   tv->thumblist = NULL;
   thumblist_changed (tv);

   /* destroy relation */
   node = tv->priv->related_image_view;
   while (node) {
      GimvImageView *iv = node->data;
      node = g_list_next(node);
      gimv_image_view_remove_list (iv, tv);
   }
   g_list_free (tv->priv->related_image_view);
   tv->priv->related_image_view = NULL;

   g_list_foreach (tv->priv->related_dupl_win,
                   (GFunc) gimv_thumb_view_destroy_dupl_win_relation,
                   tv);
   g_list_free (tv->priv->related_dupl_win);
   tv->priv->related_dupl_win = NULL;

   if (tv->vfuncs->thaw)
      tv->vfuncs->thaw (tv);

   gimv_thumb_win_set_statusbar_page_info (tv->tw,
                                           GIMV_THUMB_WIN_CURRENT_PAGE);
}


void
gimv_thumb_view_refresh_thumbnail (GimvThumbView *tv, GimvThumb *thumb,
                                   ThumbLoadType type)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   g_return_if_fail (GIMV_IS_THUMB (thumb));
   g_return_if_fail (tv->vfuncs);

   gimv_thumb_load (thumb, tv->thumb_size, type);

   if (tv->vfuncs->update_thumb)
      tv->vfuncs->update_thumb (tv, thumb, tv->summary_mode);
}


typedef struct _SetCursorData
{
   GimvThumbView *tv;
   GimvThumb *cursor;
} SetCursorData;


static gboolean
idle_set_cursor(gpointer user_data)
{
   SetCursorData *data = user_data;

   if (data->cursor) {
      gimv_thumb_view_set_focus (data->tv, data->cursor);
      gimv_thumb_view_adjust (data->tv, data->cursor);
   }   

   g_free (data);

   return FALSE;
}


gboolean
gimv_thumb_view_refresh_list (GimvThumbView *tv)
{
   FilesLoader *files;
   GList *selection, *thumbnode, *node;
   GimvThumb *thumb, *dest_cur[4];
   gchar *filename;
   gboolean exist = FALSE;
   struct stat st;
   gint i, flags, n_dest_cur;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);
   g_return_val_if_fail (tv->vfuncs, FALSE);

   if (tv->progress)
      return FALSE;

   /* get dest cursor candiates */
   n_dest_cur = sizeof (dest_cur) / sizeof (GimvThumb *);
   for (i = 0; i < n_dest_cur; i++)
      dest_cur[i] = NULL;

   dest_cur[0] = gimv_thumb_view_get_focus (tv);
   if (dest_cur[0]) {
      node = g_list_find (tv->thumblist, dest_cur[0]);
      if (node) {
         if (g_list_next (node))
            dest_cur[1] = g_list_next (node)->data;
         else if (g_list_previous (node))
            dest_cur[1] = g_list_previous (node)->data;
      }
   }

   selection = gimv_thumb_view_get_selection_list (tv);

   if (selection) {
      node = g_list_find (tv->thumblist, selection->data);
      if (node) {
         dest_cur[2] = node->data;
         if (g_list_previous (node))
            dest_cur[3] = g_list_previous (node)->data;
      }

      for (; node; node = g_list_next (node)) {
         if (!g_list_find (selection, node->data)) {
            dest_cur[3] = node->data;
            break;
         }
      }
   }

   g_list_free (selection);

   /* search */
   files = files_loader_new ();

   if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR) {
      if (tv->vfuncs->freeze)
         tv->vfuncs->freeze (tv);

      flags = GETDIR_FOLLOW_SYMLINK;
      if (conf.read_dotfile)
         flags = flags | GETDIR_READ_DOT;
      if (conf.detect_filetype_by_ext)
         flags = flags | GETDIR_DETECT_EXT;
      if (conf.thumbview_show_archive)
         flags = flags | GETDIR_GET_ARCHIVE;

      get_dir (tv->priv->dirname, flags, &files->filelist, &files->dirlist);

      if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR && conf.thumbview_show_dir) {
         gchar *parent = g_strconcat (tv->priv->dirname, "..", NULL);
         files->filelist = g_list_concat (files->dirlist, files->filelist);
         files->filelist = g_list_prepend (files->filelist, parent);
         files->dirlist = NULL;
      }

      thumbnode = g_list_first (tv->thumblist);
      while (thumbnode) {
         thumb = thumbnode->data;
         thumbnode = g_list_next (thumbnode);

         /* remove same file from files->filelist */
         node = g_list_first (files->filelist);
         while (node) {
            filename = node->data;
            if (!strcmp (filename, gimv_image_info_get_path (thumb->info))) {
               /* check modification time */
               if (!stat (filename, &st) &&
                   ((thumb->info->st.st_mtime != st.st_mtime) ||
                    (thumb->info->st.st_ctime != st.st_ctime)))
               {
                  exist = FALSE;
               } else {
                  exist = TRUE;
                  files->filelist = g_list_remove (files->filelist, filename);
                  g_free (filename);
               }
               break;
            }
            node = g_list_next (node);
         }

         /* remove obsolete data */
         if (!exist) {
            tv->vfuncs->remove_thumb (tv, thumb);
            gimv_thumb_view_remove_thumb_data (tv, thumb);
            g_object_unref (G_OBJECT (thumb));
         }

         exist = FALSE;
      }

      if (tv->vfuncs->thaw)
         tv->vfuncs->thaw (tv);

      /* append new files */
      if (files->filelist)
         gimv_thumb_view_append_thumbnail (tv, files, TRUE);

   } else if (tv->mode == GIMV_THUMB_VIEW_MODE_COLLECTION) {
   }

   files_loader_delete (files);

   gimv_thumb_win_set_statusbar_page_info (tv->tw,
                                           GIMV_THUMB_WIN_CURRENT_PAGE);

   /* set cursor position */
   for (i = 0; i < n_dest_cur; i++) {
      thumb = dest_cur[i];

      if (thumb && g_list_find (tv->thumblist, thumb)) {
         SetCursorData *data = g_new0 (SetCursorData, 1);
         data->tv = tv;
         data->cursor = thumb;
         g_idle_add (idle_set_cursor, data);
         break;
      }
   }

   /* check relation */
   node = tv->priv->related_image_view;
   while (node) {
      GimvImageView *iv = node->data;
      GList *lnode;

      node = g_list_next (node);

      lnode = gimv_image_view_image_list_current (iv);
      if (!lnode) continue;

      if (!g_list_find (tv->thumblist, lnode->data)) {
         gimv_image_view_remove_list (iv, (gpointer) tv);
      }
   }

   return TRUE;
}


gint
gimv_thumb_view_refresh_list_idle (gpointer data)
{
   GimvThumbView *tv = data;
   gimv_thumb_view_refresh_list (tv);
   return FALSE;
}


void
gimv_thumb_view_change_summary_mode (GimvThumbView *tv, const gchar *mode)
{
   GimvThumbWin *tw;
   GList *node, *loadlist = NULL;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   tw = tv->tw;
   g_return_if_fail (GIMV_IS_THUMB_WIN (tw));
   g_return_if_fail (tv->vfuncs);

   node = g_list_find (GimvThumbViewList, tv);
   if (!node) return;

   gimv_thumb_view_set_widget (tv, tw, tv->container, mode);

   if (tv->vfuncs->get_load_list)
   loadlist = tv->vfuncs->get_load_list (tv);

   /* reload images if needed */
   if (loadlist) {
      FilesLoader *files;

      files = files_loader_new ();
      tv->progress = files;

      gimv_thumb_view_load_thumbnails (tv, loadlist, tv->summary_mode);

      g_list_free (loadlist);
      files_loader_delete (files);
      tv->progress = NULL;

      gimv_thumb_win_set_statusbar_page_info (tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   }
}


void
gimv_thumb_view_adjust (GimvThumbView *tv, GimvThumb *thumb)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   g_return_if_fail (tv->vfuncs);

   if (tv->vfuncs->adjust_position)
      tv->vfuncs->adjust_position (tv, thumb);

   return;
}


GList *
gimv_thumb_view_get_selection_list (GimvThumbView *tv)
{
   GList *list = NULL, *node;
   GimvThumb *thumb;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);

   node = tv->thumblist;
   if (!node) return NULL;

   while (node) {
      thumb = node->data;

      if (thumb->selected)
         list = g_list_append (list, thumb);

      node = g_list_next (node);
   }

   return list;
}


GList *
gimv_thumb_view_get_selected_file_list (GimvThumbView *tv)
{
   GList *list = NULL, *filelist = NULL, *node;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);

   list = gimv_thumb_view_get_selection_list (tv);
   if (!list) return NULL;

   node = list;
   while (node) {
      GimvThumb *thumb = node->data;

      if (thumb->info)
         filelist
            = g_list_append (filelist,
                             g_strdup (gimv_image_info_get_path (thumb->info)));

      node = g_list_next (node);
   }

   return filelist;
}


gboolean
gimv_thumb_view_set_selection (GimvThumb *thumb, gboolean select)
{
   GimvThumbView *tv;

   g_return_val_if_fail (GIMV_IS_THUMB (thumb), FALSE);

   tv = gimv_thumb_get_parent_thumbview (thumb);
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);

   if ((thumb->selected && select) || (!thumb->selected && !select))
      return TRUE;

   g_return_val_if_fail (tv->vfuncs, FALSE);

   if (tv->vfuncs->set_selection)
      tv->vfuncs->set_selection (tv, thumb, select);
   else
      return FALSE;
   /* the status bar (the files selected), later and once */
   gimv_thumb_view_focus_changed (tv);

   return TRUE;
}


gboolean
gimv_thumb_view_set_selection_all (GimvThumbView *tv, gboolean select)
{
   GimvThumb *thumb;
   GList *node;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);
   g_return_val_if_fail (tv->thumblist, FALSE);

   node = tv->thumblist;
   while (node) {
      thumb = node->data;
      gimv_thumb_view_set_selection (thumb, select);
      node = g_list_next (node);
   }

   return TRUE;
}


void
gimv_thumb_view_set_focus (GimvThumbView *tv, GimvThumb *thumb)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   g_return_if_fail (tv->vfuncs);

   if (tv->vfuncs->set_focus)
      tv->vfuncs->set_focus (tv, thumb);
}


static gboolean
idle_focus_changed (gpointer data)
{
   GimvThumbView *tv = data;

   if (GIMV_IS_THUMB_VIEW (tv) && tv->tw && tv->priv) {
      tv->priv->focus_idle = 0;
      if (tv == gimv_thumb_win_find_thumbtable (tv->tw, GIMV_THUMB_WIN_CURRENT_PAGE))
         gimv_thumb_win_show_file_path (tv->tw, tv);
   }
   g_object_unref (tv);
   return G_SOURCE_REMOVE;
}


/* the view tells that the focused (or selected) thumbnail changed; the
   status bar follows a little later, once for many changes at a time */
void
gimv_thumb_view_focus_changed (GimvThumbView *tv)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   if (!tv->priv || tv->priv->focus_idle) return;
   tv->priv->focus_idle = g_idle_add (idle_focus_changed, g_object_ref (tv));
}


GimvThumb *
gimv_thumb_view_get_focus (GimvThumbView *tv)
{
   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), NULL);
   g_return_val_if_fail (tv->vfuncs, NULL);

   if (tv->vfuncs->get_focus)
      return tv->vfuncs->get_focus (tv);

   return NULL;
}


gboolean
gimv_thumb_view_set_selection_multiple (GimvThumbView *tv, GimvThumb *thumb,
                                        gboolean reverse, gboolean clear)
{
   GimvThumb *thumb_tmp;
   GList *node, *current_node;
   gboolean retval = FALSE;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);
   g_return_val_if_fail (GIMV_IS_THUMB (thumb), FALSE);

   node = current_node = g_list_find (tv->thumblist, thumb);
   if (reverse)
      node = g_list_previous (node);
   else
      node = g_list_next (node);

   while (node) {
      thumb_tmp = node->data;
      if (thumb_tmp->selected) {
         if (clear)
            gimv_thumb_view_set_selection_all (tv, FALSE);
         while (TRUE) {
            thumb_tmp = node->data;
            gimv_thumb_view_set_selection (thumb_tmp, TRUE);
            if (node == current_node) break;
            if (reverse)
               node = g_list_next (node);
            else
               node = g_list_previous (node);
         }
         retval = TRUE;
         break;
      }
      if (reverse)
         node = g_list_previous (node);
      else
         node = g_list_next (node);
   }

   return retval;
}


void
gimv_thumb_view_grab_focus (GimvThumbView *tv)
{
   g_return_if_fail(GIMV_IS_THUMB_VIEW (tv));
   g_return_if_fail(GTK_IS_SCROLLED_WINDOW(tv->container));
   if (gimv_bin_get_child (tv->container))
      gtk_widget_grab_focus (gimv_bin_get_child (tv->container));
}


void
gimv_thumb_view_find_duplicates (GimvThumbView *tv)
{
   GimvDuplWin *sw;
   GimvThumbWin *tw;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   tw = tv->tw;
   g_return_if_fail (GIMV_IS_THUMB_WIN (tw));

   sw = gimv_dupl_win_new ();
   /* GTK4 warns about dialogs without a transient parent */
   gtk_window_set_transient_for (GTK_WINDOW (sw), GTK_WINDOW (tw));
   gtk_window_present (GTK_WINDOW (sw));
   g_signal_connect (G_OBJECT (sw), "destroy",
                       G_CALLBACK (cb_dupl_win_destroy),
                       tv);
   gimv_dupl_win_set_relation (sw, tv);
   tv->priv->related_dupl_win
      = g_list_append (tv->priv->related_dupl_win, sw);

   gimv_dupl_win_start (sw, tv);
}


void
gimv_thumb_view_reset_tab_label (GimvThumbView *tv, const gchar *title)
{
   gchar *tmpstr;
   const gchar *filename;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   /* set tab title */
   if (tv->mode == GIMV_THUMB_VIEW_MODE_COLLECTION) {
      if (title) {
         g_free (tv->tabtitle);
         tv->tabtitle = g_strdup (title);
      }

   } else {
      if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR) {
         g_return_if_fail (tv->priv->dirname && *tv->priv->dirname);
         filename = tv->priv->dirname;
      } else if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
         g_return_if_fail (tv->priv->archive);
         g_return_if_fail (tv->priv->archive->filename
                           && *tv->priv->archive->filename);
         filename = tv->priv->archive->filename;
      } else {
         return;
      }

      /* the full path: the tab shows the name only unless "Show full
         path" (gimv_thumb_win_set_tab_label_text ()), the tooltip all */
      tmpstr = fileutil_home2tilde (filename);

      g_free (tv->tabtitle);
      tv->tabtitle = charset_to_internal (tmpstr,
                                          conf.charset_filename,
                                          conf.charset_auto_detect_fn,
                                          conf.charset_filename_mode);

      g_free (tmpstr);

   }

   gimv_thumb_win_set_tab_label_text (tv->container, tv->tabtitle);
}


G_DEFINE_TYPE (GimvThumbView, gimv_thumb_view, GIMV_TYPE_OBJECT)


static void
gimv_thumb_view_class_init (GimvThumbViewClass *klass)
{
   GimvObjectClass *object_class;

   gimv_thumb_view_get_summary_mode_list ();

   object_class = (GimvObjectClass *) klass;
   parent_class = gimv_thumb_view_parent_class;

   object_class->destroy  = gimv_thumb_view_destroy;
}


static void
gimv_thumb_view_init (GimvThumbView *tv)
{
   tv->thumblist          = NULL;

   tv->tw                 = NULL;

   tv->container          = NULL;
   tv->popup_menu         = NULL;

   tv->tabtitle           = NULL;

   tv->thumb_size         = 96;

   tv->mode               = 0;

   tv->filenum            = 0;
   tv->filesize           = 0;

   tv->summary_mode       = NULL;
   tv->vfuncs             = NULL;

   tv->dnd_destdir        = NULL;

   tv->status             = 0;
   tv->progress           = NULL;
   tv->load_list          = NULL;

   tv->priv = g_new0 (GimvThumbViewPriv, 1);
   /* every view loads only what is near the visible part: a folder or a
    * collection of tens of thousands of images must not keep gimv busy */
   tv->priv->windowed = TRUE;
   tv->priv->dirname               = NULL;
   tv->priv->archive               = NULL;
   tv->priv->related_image_view    = NULL;
   tv->priv->related_dupl_win      = NULL;
   tv->priv->button_2pressed_queue = 0;

   /* like gtk_object_ref () + gtk_object_sink () of GTK2 */
   g_object_ref_sink (G_OBJECT (tv));

   GimvThumbViewList = g_list_append (GimvThumbViewList, tv);
   total_tab_count++;

   /* the star of a bookmarked file follows the bookmarks */
   {
      static guint bookmark_watch = 0;
      if (!bookmark_watch)
         bookmark_watch = gimv_bookmark_add_watch (cb_bookmarks_changed, NULL);
   }
}


gint
gimv_thumb_view_peek_sort (GimvThumbView *tv, gint *flags)
{
   GimvSortItem item = GIMV_SORT_NAME;
   GimvSortFlag f = GIMV_SORT_NUMERIC;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), GIMV_SORT_NAME);

   if (tv->priv->sort_set) {
      item = tv->priv->sort_item;
      f = tv->priv->sort_flags;
   } else if (tv->tw) {
      item = gimv_thumb_win_get_sort_type (tv->tw, &f);
      /* an archive is read as a book: in the order of its pages */
      if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
         item = GIMV_SORT_NAME;
         f = (f & (GIMV_SORT_CASE_INSENSITIVE | GIMV_SORT_DIR_INSENSITIVE))
             | GIMV_SORT_NUMERIC;
      }
   }
   if (flags) *flags = f;
   return item;
}


gint
gimv_thumb_view_tab_sort (GimvThumbView *tv, gint *flags)
{
   gint f = 0, item;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), GIMV_SORT_NAME);

   item = gimv_thumb_view_peek_sort (tv, &f);
   /* fixed at its first sort: the default changed later is not its own */
   if (!tv->priv->sort_set && tv->tw) {
      tv->priv->sort_set = TRUE;
      tv->priv->sort_item = item;
      tv->priv->sort_flags = f;
   }
   if (flags) *flags = f;
   return item;
}


void
gimv_thumb_view_set_sort (GimvThumbView *tv, gint item, gint flags)
{
   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   tv->priv->sort_set = TRUE;
   tv->priv->sort_chosen = TRUE;
   tv->priv->sort_item = item;
   tv->priv->sort_flags = flags;
}


GimvThumbView *
gimv_thumb_view_new (void)
{
   GimvThumbView *tv;

   tv = GIMV_THUMB_VIEW (g_object_new (GIMV_TYPE_THUMB_VIEW, NULL));

   return tv;
}


typedef struct {
   GimvThumbView *tv;
   GimvThumb     *thumb;
} KeepShown;

static gboolean
idle_keep_shown (gpointer data)
{
   KeepShown *ks = data;

   /* still in the view (not cleared or redrawn meanwhile) */
   if (ks->tv->priv && ks->tv->vfuncs
       && gimv_thumb_view_get_thumb_index (ks->tv, ks->thumb) >= 0)
   {
      gimv_thumb_view_set_focus (ks->tv, ks->thumb);
      gimv_thumb_view_adjust (ks->tv, ks->thumb);
      gimv_thumb_view_focus_changed (ks->tv);
   }
   g_object_unref (ks->thumb);
   g_object_unref (ks->tv);
   g_free (ks);
   return G_SOURCE_REMOVE;
}


static void
gimv_thumb_view_redraw (GimvThumbView *tv,
                        const gchar *mode,
                        GtkWidget *scroll_win)
{
   GList *node;
   GtkAdjustment *hadj, *vadj;
   GtkWidget *widget;
   GimvThumb *keep = NULL;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));

   node = g_list_find (GimvThumbViewList, tv);
   if (!node) return;

   if (!scroll_win)
      scroll_win = tv->container;

   gimv_thumb_view_remove_scrollbar_callback (tv);

   /* the thumbnail chosen: on the screen again after (the one with the
      focus if chosen, otherwise the first chosen) */
   {
      GimvThumb *focus = tv->vfuncs ? gimv_thumb_view_get_focus (tv) : NULL;

      if (focus && focus->selected) {
         keep = g_object_ref (focus);
      } else {
         GList *n;
         for (n = tv->thumblist; n; n = g_list_next (n))
            if (GIMV_THUMB (n->data)->selected) {
               keep = g_object_ref (n->data);
               break;
            }
      }
   }

   hadj = gtk_scrolled_window_get_hadjustment (
               GTK_SCROLLED_WINDOW (tv->container));
   vadj = gtk_scrolled_window_get_vadjustment (
               GTK_SCROLLED_WINDOW (tv->container));
   /* gtk_adjustment_set_value () emits "value-changed" */
   gtk_adjustment_set_value (hadj, 0.0);
   gtk_adjustment_set_value (vadj, 0.0);

   /* sort thumbnail list */
   gimv_thumb_view_sort_data (tv);

   /* remove current widget */
   if (gimv_bin_get_child (GTK_WIDGET (tv->container)))
      gimv_widget_destroy (gimv_bin_get_child (GTK_WIDGET (tv->container)));   

   /* create new widget */
   tv->vfuncs = g_hash_table_lookup (modes_table, mode);
   tv->summary_mode = mode;
   g_return_if_fail (tv->vfuncs);

   widget = tv->vfuncs->create (tv, mode);

   gimv_container_add (GTK_WIDGET (scroll_win), widget);
   tv->container = scroll_win;

   gimv_thumb_view_set_scrollbar_callback (tv);

   /* sorted again (or another display mode): the thumbnails to load are
    * the ones now at the top, not the ones that were there.  The view is
    * at the top again without a "value-changed" to say so. */
   if (tv->priv->windowed && tv->priv->window_started)
      window_request (tv, 0);
   else
      gimv_thumb_view_reset_load_priority (tv);

   if (gimv_bin_get_child (GTK_WIDGET (tv->container)))
      gtk_widget_grab_focus (gimv_bin_get_child (GTK_WIDGET (tv->container)));

   if (keep) {
      KeepShown *ks = g_new0 (KeepShown, 1);
      ks->tv = g_object_ref (tv);
      ks->thumb = keep;
      /* after the new view is laid out */
      g_idle_add_full (G_PRIORITY_LOW, idle_keep_shown, ks, NULL);
   }
}


gboolean
gimv_thumb_view_set_widget (GimvThumbView *tv, GimvThumbWin *tw,
                            GtkWidget *container, const gchar *summary_mode)
{
   gint page;
   gboolean is_newtab = FALSE;

   g_return_val_if_fail (GIMV_IS_THUMB_VIEW (tv), FALSE);
   g_return_val_if_fail (container || tv->container, FALSE);

   /* check parent widget */
   page = gtk_notebook_page_num (GTK_NOTEBOOK (tw->notebook), container);
   if (page < 0)
      return FALSE;

   if (!tv->container)
      is_newtab = TRUE;

   if (is_newtab) {
      gchar buf[BUF_SIZE];

      tv->tw = tw;
      tv->container = container;
      tv->summary_mode = summary_mode;
      tv->mode = GIMV_THUMB_VIEW_MODE_COLLECTION;
      g_snprintf (buf, BUF_SIZE, _("Collection %d"), total_tab_count);
      gimv_thumb_view_reset_tab_label (tv, buf);
      gimv_thumb_view_set_scrollbar_callback (tv);
      gimv_thumb_view_redraw (tv, tv->summary_mode, tv->container);
   } else {
      gimv_thumb_view_redraw (tv, summary_mode, container);
      tv->tw = tw;
   }

   return TRUE;
}


/* the page a book was left at chosen, and shown in the preview with pages
 * side by side as they were (when the tab is the one shown) */
static gboolean
idle_resume_book (gpointer data)
{
   GimvThumbView *tv = data;
   const gchar *path;
   gchar *page = NULL, *layout = NULL, *want;
   GList *node;

   if (!g_list_find (GimvThumbViewList, tv) || !tv->priv) return G_SOURCE_REMOVE;
   path = gimv_thumb_view_get_path (tv);
   if (!path || !gimv_books_get (path, &page, &layout)) return G_SOURCE_REMOVE;
   /* after the first thumbnails (their loading is not to be held up by
      the preview reading the pages) */
   if (++tv->priv->resume_waits < 25
       && (tv->progress || gimv_thumb_async_n_pending () > 0
           || tv->priv->window_idle || tv->priv->window_timeout
       || tv->tw->status == GIMV_THUMB_WIN_STATUS_LOADING
       || tv->tw->status == GIMV_THUMB_WIN_STATUS_LOADING_BG))
   {
      /* (5 s at most) */
      g_free (page);
      g_free (layout);
      g_timeout_add (200, idle_resume_book, tv);
      return G_SOURCE_REMOVE;
   }

   /* the path of the page as the thumbnails have it */
   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE)
      want = g_strdup (page);
   else
      want = g_build_filename (path, page, NULL);

   for (node = tv->thumblist; node; node = g_list_next (node)) {
      GimvThumb *t = node->data;
      GimvThumbWin *tw = tv->tw;
      gint current, this;

      if (!t || !t->info || g_strcmp0 (gimv_image_info_get_path (t->info), want)) continue;

      gimv_thumb_view_set_selection_all (tv, FALSE);
      gimv_thumb_view_set_selection (t, TRUE);
      gimv_thumb_view_set_focus (tv, t);
      gimv_thumb_view_set_anchor_whole (tv, gimv_image_info_get_path (t->info));

      current = gtk_notebook_get_current_page (GTK_NOTEBOOK (tw->notebook));
      this = gtk_notebook_page_num (GTK_NOTEBOOK (tw->notebook), tv->container);
      if (tw->show_preview && tw->iv && current == this) {
         gimv_image_view_resume_spread (tw->iv, layout);
         gimv_thumb_view_open_image (tv, t, GIMV_THUMB_VIEW_OPEN_IMAGE_PREVIEW);
      }
      /* the thumbnails near it (their loading may have stopped for the
         preview reading the page) */
      if (g_list_find (GimvThumbViewList, tv) && tv->priv) window_request (tv, 200);
      break;
   }
   g_free (want);
   g_free (page);
   g_free (layout);
   return G_SOURCE_REMOVE;
}


void
gimv_thumb_view_reload (GimvThumbView *tv, FilesLoader *files, GimvThumbViewMode mode)
{
   gint current_page, this_page;
   GList *loadlist = NULL;
   gchar buf[BUF_SIZE];

   g_return_if_fail (GIMV_IS_THUMB_VIEW (tv));
   g_return_if_fail (files);
   g_return_if_fail ((mode == GIMV_THUMB_VIEW_MODE_COLLECTION) ||
                     (mode == GIMV_THUMB_VIEW_MODE_DIR && files->dirname) ||
                     (mode == GIMV_THUMB_VIEW_MODE_RECURSIVE_DIR && files->dirname) ||
                     (mode == GIMV_THUMB_VIEW_MODE_ARCHIVE && files->archive));
   g_return_if_fail (!tv->progress);

   gimv_thumb_view_clear (tv);
   g_free (tv->priv->dirname);
   tv->priv->dirname = NULL;
   if (tv->priv->archive)
      fr_archive_unref (tv->priv->archive);
   tv->priv->archive = NULL;

   /* set mode specific data */
   if (mode == GIMV_THUMB_VIEW_MODE_DIR ||
       mode == GIMV_THUMB_VIEW_MODE_RECURSIVE_DIR)
   {
      if (files->dirname[strlen (files->dirname) - 1] != '/')
         tv->priv->dirname = g_strconcat (files->dirname, "/", NULL);
      else
         tv->priv->dirname = g_strdup (files->dirname);

   } else if (mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      fr_archive_ref (FR_ARCHIVE (files->archive));
      tv->priv->archive = files->archive;

   } else if (mode == GIMV_THUMB_VIEW_MODE_COLLECTION) {
   }

   /* set struct member */
   tv->progress = files;

   if (mode == GIMV_THUMB_VIEW_MODE_RECURSIVE_DIR)
      tv->mode = GIMV_THUMB_VIEW_MODE_COLLECTION;
   else
      tv->mode = mode;

   /* other contents: sorted as such a tab opens (an archive by name), but
      by the sort chosen in this tab for a folder */
   if (!tv->priv->sort_chosen || tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      tv->priv->sort_set = FALSE;
      tv->priv->sort_chosen = FALSE;
   }

   tv->thumb_size =
      gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON(tv->tw->button.size_spin));

   /* set tab label */
   if (mode == GIMV_THUMB_VIEW_MODE_RECURSIVE_DIR) {
      gchar *tmpstr, *dirname_internal;
      tmpstr = fileutil_home2tilde (tv->priv->dirname);
      dirname_internal = charset_to_internal (tmpstr,
                                              conf.charset_filename,
                                              conf.charset_auto_detect_fn,
                                              conf.charset_filename_mode);
      g_snprintf (buf, BUF_SIZE, _("%s (Collection)"), dirname_internal);
      g_free (dirname_internal);
      g_free (tmpstr);
      gimv_thumb_view_reset_tab_label (tv, buf);
   } else if (mode == GIMV_THUMB_VIEW_MODE_COLLECTION) {
      if (!tv->tabtitle) {
         g_snprintf (buf, BUF_SIZE, _("Collection %d"), total_tab_count);
         gimv_thumb_view_reset_tab_label (tv, buf);
      }
   } else {
      gimv_thumb_view_reset_tab_label (tv, NULL);
   }
   gimv_thumb_win_set_tab_label_state (tv->container, GIMV_TAB_STATE_LOADING);

   gimv_thumb_win_location_entry_set_text (tv->tw, NULL);

   /* fetch infomation about image files */
   if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE) {
      gimv_thumb_view_insert_thumb_frames_from_archive (tv, files->archive);
   } else {
      if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR && conf.thumbview_show_dir) {
         gchar *parent = g_strconcat (tv->priv->dirname, "..", NULL);
         GList *dirlist = g_list_copy (files->dirlist);

         dirlist = g_list_prepend (dirlist, parent);
         gimv_thumb_view_insert_thumb_frames (tv, dirlist);
         g_list_free(dirlist);
         g_free (parent);
      }
      gimv_thumb_view_insert_thumb_frames_known (tv, files->filelist,
                                                 files->known_stats);
   }

   /* set window status */
   if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR && tv->priv->dirname)
      dirview_set_opened_mark (tv->tw->dv, tv->priv->dirname);

   current_page = gtk_notebook_get_current_page (GTK_NOTEBOOK (tv->tw->notebook));
   this_page = gtk_notebook_page_num (GTK_NOTEBOOK (tv->tw->notebook),
                                      tv->container);

   if (current_page == this_page) {
      tv->tw->status = GIMV_THUMB_WIN_STATUS_LOADING;
      gimv_thumb_win_set_sensitive (tv->tw, GIMV_THUMB_WIN_STATUS_LOADING);
      if (tv->mode == GIMV_THUMB_VIEW_MODE_DIR && tv->priv->dirname)
         dirview_change_dir (tv->tw->dv, tv->priv->dirname);

   } else {
      tv->tw->status = GIMV_THUMB_WIN_STATUS_LOADING_BG;
      gimv_thumb_win_set_sensitive (tv->tw, GIMV_THUMB_WIN_STATUS_LOADING_BG);
   }

   /* load thumbnails */
   if (tv->vfuncs->get_load_list)
      loadlist = tv->vfuncs->get_load_list (tv);
   if (loadlist) {
      gimv_thumb_view_load_thumbnails (tv, loadlist, tv->summary_mode);
      g_list_free (loadlist);
   }

   /* reset window status */
   if (files->status > 0 && files->status < CANCEL) {
      files->status = THUMB_LOAD_DONE;
   }

   if (files->status > 0) {
      tv->progress = NULL;
      /* reset status bar and tab label */
      tv->tw->status = GIMV_THUMB_WIN_STATUS_NORMAL;
      gimv_thumb_win_set_statusbar_page_info (tv->tw, GIMV_THUMB_WIN_CURRENT_PAGE);
   }

   gimv_thumb_win_set_tab_label_state (tv->container, GIMV_TAB_STATE_NORMAL);

   /* a book read with pages side by side: on from where it was left (once
      for the tab, not when it is loaded again) */
   if ((tv->mode == GIMV_THUMB_VIEW_MODE_DIR || tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE)
       && gimv_thumb_view_get_path (tv)
       && g_strcmp0 (tv->priv->resumed, gimv_thumb_view_get_path (tv)))
   {
      g_free (tv->priv->resumed);
      tv->priv->resumed = g_strdup (gimv_thumb_view_get_path (tv));
      tv->priv->resume_waits = 0;
      g_idle_add (idle_resume_book, tv);
   }
}


static void
gimv_thumb_view_destroy (GimvObject *object)
{
   GimvThumbView *tv;
   GList *node;

   g_return_if_fail (GIMV_IS_THUMB_VIEW (object));

   tv = GIMV_THUMB_VIEW (object);

   GimvThumbViewList = g_list_remove (GimvThumbViewList, tv);

   if (tv->container && GTK_IS_SCROLLED_WINDOW (tv->container)) {
      gimv_thumb_view_remove_scrollbar_callback (tv);

      if (gimv_bin_get_child (GTK_WIDGET (tv->container)))
         gimv_widget_destroy (gimv_bin_get_child (GTK_WIDGET (tv->container)));
   }

   if (tv->priv) {
      if (tv->tw && tv->tw->dv &&
          tv->mode == GIMV_THUMB_VIEW_MODE_DIR && tv->priv->dirname) {
         dirview_unset_opened_mark (tv->tw->dv, tv->priv->dirname);
      }

      g_free (tv->priv->dirname);
      tv->priv->dirname = NULL;
      g_clear_pointer (&tv->priv->anchor, g_free);
      g_clear_pointer (&tv->priv->resumed, g_free);
      g_clear_pointer (&tv->priv->stat_later, g_hash_table_unref);

      /* remove archive */
      if (tv->mode == GIMV_THUMB_VIEW_MODE_ARCHIVE && tv->priv->archive) {
         fr_archive_unref (FR_ARCHIVE (tv->priv->archive));
         tv->priv->archive = NULL;
      }

      /* destroy relation */
      node = tv->priv->related_image_view;
      while (node) {
         GimvImageView *iv = node->data;
         node = g_list_next(node);
         gimv_image_view_remove_list(iv, tv);
      }
      g_list_free (tv->priv->related_image_view);
      tv->priv->related_image_view = NULL;

      g_list_foreach (tv->priv->related_dupl_win,
                      (GFunc) gimv_thumb_view_destroy_dupl_win_relation,
                      tv);
      g_list_free (tv->priv->related_dupl_win);
      tv->priv->related_dupl_win = NULL;

      thumblist_changed (tv);
      window_stop (tv);
      if (tv->priv->loaded) g_hash_table_unref (tv->priv->loaded);
      g_free (tv->priv);
      tv->priv = NULL;
   }

   if (tv->tw) {
      tv->tw->filenum -= tv->filenum;
      tv->tw->filesize -= tv->filesize;
      tv->tw = NULL;
   }

   if (tv->progress && tv->progress->status != WINDOW_DESTROYED) {
      tv->progress->status = CONTAINER_DESTROYED;
      tv->progress = NULL;
   }

   /* remove thumbnails */
   g_list_foreach (tv->thumblist, (GFunc) g_object_unref, NULL);
   g_list_free(tv->thumblist);
   tv->thumblist = NULL;

   /* remove popup menu */
   if (tv->popup_menu) {
      gimv_menu_destroy (tv->popup_menu);
      tv->popup_menu = NULL;
   }

   g_free (tv->tabtitle);
   tv->tabtitle = NULL;

   if (GIMV_OBJECT_CLASS (parent_class)->destroy)
      (*GIMV_OBJECT_CLASS (parent_class)->destroy) (object);
}
