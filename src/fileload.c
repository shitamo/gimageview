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
 * $Id: fileload.c,v 1.50 2004/06/17 03:49:42 makeinu Exp $
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <dirent.h>
#include <unistd.h>

#include "gimageview.h"

#include "charset.h"
#include "fr-command.h"
#include "fr-archive.h"
#include "gimv_image.h"
#include "gfileutil.h"
#include "gtkutils.h"
#include "prefs.h"
#include "fileload.h"
#include "fileutil.h"
#include "gimv_icon_stock.h"
#include "gimv_image_info.h"
#include "gimv_image_win.h"
#include "gimv_mime_types.h"
#include "gimv_thumb_view.h"
#include "gimv_thumb_win.h"


static void cb_file_load_cancel                (GtkWidget *widget, FilesLoader *files);
static void cb_file_load_stop                  (GtkWidget *widget, FilesLoader *files);
static void filebrowser_open_files             (gchar          **path,
                                                GimvThumbWin    *tw,
                                                ImgWinType       type);
static void filebrowser_open_file              (const gchar     *filename,
                                                GimvThumbWin    *tw);


GList *files_loader_list = NULL;
gboolean loading_stop = FALSE;

/* the folders open_dir_images () is opening (dirname with "/") */
static GHashTable *dirs_opening = NULL;

typedef struct {
   GimvThumbWin *tw;     /* weak */
   gchar        *text;
} NoImagesNote;

static gboolean
idle_no_images_note (gpointer data)
{
   NoImagesNote *note = data;

   if (note->tw) {
      gimv_thumb_win_show_note (note->tw, note->text);
      g_clear_weak_pointer (&note->tw);
   }
   g_free (note->text);
   g_free (note);
   return G_SOURCE_REMOVE;
}


FilesLoader *
files_loader_new (void)
{
   FilesLoader *files;
   gboolean reset_sensitive;

   files = g_new0 (FilesLoader, 1);
   files->filelist        = NULL;
   files->dirlist         = NULL;
   files->dirname         = NULL;
   files->archive         = NULL;
   files->window          = NULL;
   files->progressbar     = NULL;
   files->thumb_load_type = LOAD_CACHE;
   files->status          = GETTING_FILELIST;
   files->now_file        = NULL;
   files->pos             = 0;
   files->num             = 0;

   reset_sensitive = !files_loader_list;
   files_loader_list = g_list_append (files_loader_list, files);

   if (reset_sensitive) {
      GList *node = gimv_thumb_win_get_list();

      loading_stop = FALSE;

      while (node) {
         GimvThumbWin *tw = node->data;
         gimv_thumb_win_set_sensitive (tw, GIMV_THUMB_WIN_STATUS_LOADING);
         node = g_list_next (node);
      }
   }

   return files;
}


void
files_loader_delete (FilesLoader *files)
{
   g_return_if_fail (files);

   g_list_foreach (files->filelist, (GFunc) g_free, NULL);
   g_list_foreach (files->dirlist, (GFunc) g_free, NULL);

   g_list_free (files->filelist);
   g_list_free (files->dirlist);

   files_loader_list = g_list_remove (files_loader_list, files);

   if (!files_loader_list) {
      GList *node = gimv_thumb_win_get_list();
      while (node) {
         GimvThumbWin *tw = node->data;
         gimv_thumb_win_set_sensitive (tw, GIMV_THUMB_WIN_STATUS_NORMAL);
         node = g_list_next (node);
      }
   }

   if (files->archive)
      g_object_unref (G_OBJECT (files->archive));
   if (files->known_stats)
      g_hash_table_unref (files->known_stats);

   loading_stop = FALSE;

   g_free (files);
}
 
 
gboolean
files_loader_query_loading (void)
{
   if (files_loader_list)
      return TRUE;
   else
      return FALSE;
}


void
files_loader_stop (void)
{
   GList *node = files_loader_list;

   if (!files_loader_list) return;

   while (node) {
      FilesLoader *files = node->data;
      files->status = STOP;
      if (files->archive
          && files->archive->process
          && files->archive->process->running)	 
      {
         fr_process_stop (files->archive->process);
      }
      node = g_list_next (node);
   }

   get_dir_stop ();

   loading_stop = TRUE;
}


static void
cb_file_load_cancel (GtkWidget *widget, FilesLoader *files)
{
   files->status = CANCEL;
   if (files_loader_query_loading ())
      files_loader_stop ();
}


static void
cb_file_load_stop   (GtkWidget *widget, FilesLoader *files)
{
   files->status = STOP;
}


void
files_loader_create_progress_window (FilesLoader *files)
{
   GtkWidget *window;
   GtkWidget *vbox, *hbox;
   GtkWidget *label;
   GtkWidget *progressbar;
   GtkWidget *button;

   /* create dialog window */
   window = gimv_popup_window_new ();
   gimv_container_set_border_width (window, 3);
   gtk_window_set_title (GTK_WINDOW (window), _("*Loading Image Files* - GImageView - "));
   /* GTK4: gtk_window_set_position (GTK_WIN_POS_CENTER) is not available */
   vbox = gimv_vbox_new (FALSE, 0);
   gimv_container_add (GTK_WIDGET (window), vbox);

   /* label */
   label = gtk_label_new (_("Opening image files..."));
   gimv_box_pack_start (GTK_BOX (vbox), label, FALSE, FALSE, 0);

   /* progress bar */
   progressbar = gtk_progress_bar_new();
   gtk_progress_bar_set_show_text (GTK_PROGRESS_BAR (progressbar), TRUE);
   gimv_box_pack_start (GTK_BOX (vbox), progressbar, FALSE, FALSE, 0);

   /* hbox */
   hbox = gimv_hbox_new (TRUE, 0);
   gimv_container_add (GTK_WIDGET (vbox), hbox);

   /* cancel button */
   button = gtk_button_new_with_label (_("Skip"));
   gimv_container_set_border_width (button, 5);
   gimv_box_pack_start (GTK_BOX (hbox), button, TRUE, TRUE, 0);
   g_signal_connect (G_OBJECT (button), "clicked",
                       G_CALLBACK(cb_file_load_cancel), files);
 
   /* stop button */
   button = gtk_button_new_with_label (_("Stop"));
   gimv_container_set_border_width (button, 5);
   gimv_box_pack_start (GTK_BOX (hbox), button, TRUE, TRUE, 0);
   g_signal_connect (G_OBJECT (button), "clicked",
                       G_CALLBACK(cb_file_load_stop), files);


   files->window = window;
   files->progressbar = progressbar;

   gimv_widget_show_all (window);
}


void
files_loader_destroy_progress_window (FilesLoader *files)
{
   g_return_if_fail (files);

   if (files->window)
      gimv_widget_destroy (files->window);

   files->window      = NULL;
   files->progressbar = NULL;
}


void
files_loader_progress_update (FilesLoader *files,
                              gfloat progress,
                              const gchar *text)
{
   g_return_if_fail (files);

   if (files->progressbar) {
      gtk_window_present (GTK_WINDOW (files->window));
      gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR(files->progressbar), progress);
      gtk_progress_bar_set_text (GTK_PROGRESS_BAR(files->progressbar), text);
   }
}


gint
open_image_files_in_image_view (FilesLoader *files)
{
   gint listnum, pos;
   gint retval = FALSE;
   gfloat progress;
   gchar buf[32];
   GList *node;

   gimv_flush_events ();

   listnum = g_list_length (g_list_first(files->filelist));

   if (listnum < 1) {
      return FALSE;
   }

   retval = TRUE;

   if (listnum > 2) {
      files_loader_create_progress_window (files);
   } else {
      files->window = NULL;
      files->progressbar = NULL;
   }

   node = files->filelist;
   while (node) {
      gchar *filename = node->data;

      node = g_list_next (node);

      if (files->status == CANCEL || files->status == STOP) {
         retval = files->status;
         break;
      }

      /* Load Image */
      if (conf.disp_filename_stdout)
         g_print (_("filename = %s\n"), filename);

      /* Open Archive File */
      if (fr_archive_utils_get_file_name_ext (filename)) {
         g_print (_("The file is an archive: %s\n"), filename);
         open_archive_images (filename, NULL, NULL, LOAD_CACHE);

         /* open iamge window */
      } else {
         GimvImageInfo *info = gimv_image_info_get (filename);
         if (info)
            gimv_image_win_open_window (info);
      }

      pos = g_list_position (files->filelist, node) + 1;
      progress = (gfloat) pos / (gfloat) listnum;
      g_snprintf (buf, 32, "%d/%d files", pos, listnum);
      files_loader_progress_update (files, progress, buf);
   }

   files_loader_destroy_progress_window (files);

   return retval;
}


static GimvThumbWin *
select_thumbnail_window (GimvThumbWin *tw)
{
   GimvThumbWin *retval;
   GList *node;

   if (tw && g_list_find (gimv_thumb_win_get_list(), tw)) {
      retval = (GimvThumbWin *) tw;
   }
   else if (g_list_length (gimv_thumb_win_get_list()) < 1) {
      retval = gimv_thumb_win_open_window ();
   } else {
      node = g_list_last (gimv_thumb_win_get_list());
      retval = node->data;
   }

   return retval;
}


gint
open_image_files_in_thumbnail_view (FilesLoader *files,
                                    GimvThumbWin *tw, GimvThumbView *tv_org)
{
   GimvThumbWin  *tw_tmp;
   GimvThumbView *tv;

   if (g_list_length(files->filelist) < 1) {
      return FALSE;
   }

   /* select thumbnail window */
   tw_tmp = select_thumbnail_window (tw);
   if (conf.thumbwin_raise_window)
      gtk_window_present (GTK_WINDOW (tw_tmp));

   /* select notebook page and open files */
   tv = gimv_thumb_win_find_thumbtable (tw_tmp, GIMV_THUMB_WIN_CURRENT_PAGE);

   if (!tv_org && tv && tv->mode == GIMV_THUMB_VIEW_MODE_COLLECTION) {
      gimv_thumb_view_append_thumbnail (tv, files, FALSE);
   } else {
      if (tv_org)
         tv = tv_org;
      else
         tv = gimv_thumb_win_create_new_tab (tw_tmp);
      gimv_thumb_view_reload (tv, files, GIMV_THUMB_VIEW_MODE_COLLECTION);

      if (files->status == STOP || files->status < 0)
         return files->status;
   }

   gimv_thumb_win_set_statusbar_page_info (tw_tmp, GIMV_THUMB_WIN_CURRENT_PAGE);

   return TRUE;
}


gint
open_image_files (FilesLoader *files)
{
   if (g_list_length(files->filelist) < 1) {
      return FALSE;
   }

   if (conf.default_file_open_window == THUMBNAIL_WINDOW)
      return open_image_files_in_thumbnail_view (files, NULL, NULL);
   else
      return open_image_files_in_image_view (files);
}


gint
open_dir_images (const gchar   *dir,
                 GimvThumbWin  *tw,
                 GimvThumbView *tv_org,
                 ThumbLoadType  type,
                 ScanSubDirType scan_subdir)
{
   FilesLoader *files;
   GimvThumbWin *tw_tmp = NULL;
   GimvThumbView *tv;
   gint retval = FALSE, flags;
   gchar *dirname;
   gboolean open_in_one_tab = FALSE, no_images = FALSE;

   g_return_val_if_fail (dir && *dir, THUMB_LOAD_DONE);

   if (!(!tw && conf.default_dir_open_window == IMAGE_VIEW_WINDOW)
       && scan_subdir == SCAN_SUB_DIR_ONE_TAB)
   {
      open_in_one_tab = TRUE;
   }

   dirname = add_slash (dir);

   if (access (dirname, R_OK)) {
      gchar error_message[BUF_SIZE], *dir_internal;
      GtkWindow *window = tw ? GTK_WINDOW (tw) : NULL;

      dir_internal = charset_to_internal (dirname,
                                          conf.charset_filename,
                                          conf.charset_auto_detect_fn,
                                          conf.charset_filename_mode);
      g_snprintf (error_message, BUF_SIZE,
                  _("Permission denied: %s"),
                  dir_internal);
      gtkutil_message_dialog (_("Error!"), error_message, window);

      g_free (dir_internal);
      g_free (dirname);
      return NO_OPEN_FILE;
   }

   tv = gimv_thumb_view_find_opened_dir (dirname);
   if (!tv_org && tv && (tw || (!tw && conf.default_dir_open_window == THUMBNAIL_WINDOW))
       && scan_subdir != SCAN_SUB_DIR_ONE_TAB)
   {
      gint pagenum;
      tw_tmp = tv->tw;
      gtk_window_present (GTK_WINDOW (tw_tmp));
      pagenum = gtk_notebook_page_num (GTK_NOTEBOOK (tw_tmp->notebook),
                                       tv->container);
      gtk_notebook_set_current_page (GTK_NOTEBOOK (tw_tmp->notebook), pagenum);
      if (!scan_subdir) {
         g_free (dirname);
         return THUMB_LOAD_DONE;
      }
   }

   /* being opened already (the folder is read while the events go on: a
      click again on it in the directory view came here before its tab
      was made): not a second tab */
   if (!dirs_opening)
      dirs_opening = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
   if (g_hash_table_contains (dirs_opening, dirname)) {
      g_free (dirname);
      return THUMB_LOAD_DONE;
   }
   g_hash_table_add (dirs_opening, g_strdup (dirname));
   if (tw && !tv_org) {
      gchar *name = g_filename_display_name (dirname);
      gchar *text = g_strdup_printf (_("Reading the folder: %s"), name);
      gimv_thumb_win_show_note (tw, text);
      g_free (text);
      g_free (name);
   }

   /* allocate FilesLoader structure for this direcory */
   files = files_loader_new ();
   files->dirname = dirname;
   files->thumb_load_type = type;

   /* get files & directories list */
   flags = GETDIR_ENABLE_CANCEL;
   if (!scan_subdir || conf.recursive_follow_link)
      flags = flags | GETDIR_FOLLOW_SYMLINK;
   if (conf.read_dotfile)
      flags = flags | GETDIR_READ_DOT;
   if (conf.detect_filetype_by_ext)
      flags = flags | GETDIR_DETECT_EXT;
   if (conf.thumbview_show_archive)
      flags = flags | GETDIR_GET_ARCHIVE;
   if (conf.disp_filename_stdout)
      flags = flags | GETDIR_DISP_STDOUT;
   if (open_in_one_tab)
      flags = flags | GETDIR_RECURSIVE;

   get_dir (dirname, flags, &files->filelist, &files->dirlist);

   if (loading_stop) goto FUNC_END;

   if (tv && scan_subdir && scan_subdir != SCAN_SUB_DIR_ONE_TAB)
      goto OPEN_SUB_DIR;

   if (!conf.thumbwin_force_open_tab && g_list_length(files->filelist) < 1) {
      if (conf.disp_filename_stdout)
         g_print (_("No image files in this directory: %s\n"), dirname);
      /* said where it is seen too (below): nothing seemed to happen */
      no_images = TRUE;
      goto OPEN_SUB_DIR;
   }

   files->filelist = g_list_first (files->filelist);
   if (!tw && conf.default_dir_open_window == IMAGE_VIEW_WINDOW) {
      /* (!tw && conf.default_dir_open_window == THUMBNAIL_WINDOW)) { */
      retval = open_image_files_in_image_view (files);
   } else {
      tw_tmp = select_thumbnail_window (tw);
      if (conf.thumbwin_raise_window)
         gtk_window_present (GTK_WINDOW (tw_tmp));

      if (tv_org)
         tv = tv_org;
      else
         tv = gimv_thumb_win_create_new_tab (tw_tmp);

      if (open_in_one_tab) {
         gimv_thumb_view_reload (tv, files, GIMV_THUMB_VIEW_MODE_RECURSIVE_DIR);
      } else {
         gimv_thumb_view_reload (tv, files, GIMV_THUMB_VIEW_MODE_DIR);
      }

      /* error handling */
      if (files->status == STOP || files->status < 0) {
         retval = files->status;
      } else {
         retval = THUMB_LOAD_DONE;
      }
   }

   /* open directories recursively */
OPEN_SUB_DIR:
   if (scan_subdir && g_list_length(files->dirlist) > 0
       && files->status != STOP && files->status >= 0
       && !open_in_one_tab)
   {
      retval = open_dirs (files, tw_tmp, type, scan_subdir);
   }

FUNC_END:
   g_hash_table_remove (dirs_opening, dirname);

   /* free files (allocated at head of this function) */
   files_loader_delete (files);

   if (no_images && tw && !tv_org) {
      gchar *name = g_filename_display_name (dirname);
      NoImagesNote *note = g_new0 (NoImagesNote, 1);
      note->text = g_strdup_printf (_("No images in the folder (no tab opened): %s"), name);
      g_set_weak_pointer (&note->tw, tw);
      /* after the status bar is set by the click (the file in focus) */
      g_idle_add_full (G_PRIORITY_LOW, idle_no_images_note, note, NULL);
      g_free (name);
   }

   g_free (dirname);

   return retval;
}
/* END FIXME!! */


/******************************************************************************
 *  a folder of the directory view read in a thread: the window goes on.
 *  The names come first (the folder alone, no file looked at): shown in
 *  the tab at once; then the size and dates of each file (read one by one,
 *  slow on a hard disk not read for a while) fill in their rows, and the
 *  thumbnails are loaded (their cache is checked by the date).  A tab
 *  "being read" is shown when the names take a while.
 ******************************************************************************/

#define ASYNC_TAB_DELAY   250      /* ms: a quick folder gets no tab "being read" */
#define ASYNC_BATCH_USEC  100000   /* the stats sent every 0.1 s */
#define ASYNC_FIRST_BATCH 24       /* the first ones (the top of the view) at once */

typedef struct {
   gchar          *dirname;     /* with "/" */
   GimvThumbWin   *tw;          /* weak */
   GimvThumbView  *tv;          /* weak: the tab (being read, then shown) */
   gboolean        tab_shown;   /* (closed since: tv NULL) */
   guint           tab_timer;
   GetDirFlags     flags;
   gboolean        reverse;     /* the view sorted the other way: its top last */
   GCancellable   *cancel;
} AsyncOpen;

typedef enum { MSG_NAMES, MSG_STATS, MSG_DONE } AsyncMsgKind;

typedef struct {
   AsyncOpen    *ao;
   AsyncMsgKind  kind;
   GList        *filelist, *dirlist;   /* MSG_NAMES */
   GPtrArray    *paths;                /* MSG_STATS: with sts */
   GArray       *sts;
} AsyncMsg;


static void
async_open_free (AsyncOpen *ao)
{
   if (ao->tab_timer) g_source_remove (ao->tab_timer);
   g_clear_weak_pointer (&ao->tw);
   g_clear_weak_pointer (&ao->tv);
   g_clear_object (&ao->cancel);
   g_free (ao->dirname);
   g_free (ao);
}


static void
async_tab_closed (GtkWidget *container, AsyncOpen *ao)
{
   /* the tab closed: the reading is not wanted */
   g_cancellable_cancel (ao->cancel);
}


static gboolean
async_show_tab (gpointer data)
{
   AsyncOpen *ao = data;
   GimvThumbView *tv;
   gchar *name, *title;

   ao->tab_timer = 0;
   if (!ao->tw) return G_SOURCE_REMOVE;
   tv = gimv_thumb_win_create_new_tab (ao->tw);
   if (!tv) return G_SOURCE_REMOVE;
   g_set_weak_pointer (&ao->tv, tv);
   ao->tab_shown = TRUE;
   {
      gchar *plain = remove_slash (ao->dirname);
      gchar *base = g_path_get_basename (plain);
      name = g_filename_display_name (base);
      g_free (base);
      g_free (plain);
   }
   title = g_strdup_printf (_("%s (reading...)"), name);
   gimv_thumb_win_set_tab_label_text (tv->container, title);
   gimv_thumb_win_set_tab_label_state (tv->container, GIMV_TAB_STATE_LOADING);
   g_signal_connect (tv->container, "destroy", G_CALLBACK (async_tab_closed), ao);
   /* the folder in the bars, not those of an empty tab */
   gimv_thumb_win_location_entry_set_text (ao->tw, ao->dirname);
   g_free (title);
   title = g_filename_display_name (ao->dirname);
   g_free (name);
   name = g_strdup_printf (_("Reading the folder: %s"), title);
   gimv_thumb_win_show_note (ao->tw, name);
   g_free (title);
   g_free (name);
   return G_SOURCE_REMOVE;
}


static void
async_close_tab (AsyncOpen *ao)
{
   if (ao->tv && ao->tw)
      gimv_thumb_win_close_tab (ao->tw, gtk_notebook_page_num (GTK_NOTEBOOK (ao->tw->notebook),
                                                               ao->tv->container));
}


/* the names: in a tab at once, their stats to come */
static void
async_names (AsyncOpen *ao, GList *filelist, GList *dirlist)
{
   GimvThumbView *tv = ao->tv;
   gboolean closed = ao->tab_shown && !tv;

   g_hash_table_remove (dirs_opening, ao->dirname);
   if (ao->tab_timer) {
      g_source_remove (ao->tab_timer);
      ao->tab_timer = 0;
   }

   if (closed || g_cancellable_is_cancelled (ao->cancel) || !ao->tw) {
      g_cancellable_cancel (ao->cancel);
      async_close_tab (ao);
      g_list_free_full (filelist, g_free);
      g_list_free_full (dirlist, g_free);
      return;
   }

   if (!conf.thumbwin_force_open_tab && !filelist) {
      gchar *name = g_filename_display_name (ao->dirname);
      gchar *text = g_strdup_printf (_("No images in the folder (no tab opened): %s"), name);

      g_cancellable_cancel (ao->cancel);
      if (conf.disp_filename_stdout)
         g_print (_("No image files in this directory: %s\n"), ao->dirname);
      async_close_tab (ao);
      gimv_thumb_win_show_note (ao->tw, text);
      g_free (text);
      g_free (name);
      g_list_free_full (dirlist, g_free);
      return;
   }

   {
      FilesLoader *files = files_loader_new ();
      GList *node;

      files->dirname = ao->dirname;
      files->thumb_load_type = LOAD_CACHE;
      files->filelist = filelist;
      files->dirlist = dirlist;
      /* their stats later (the keys are the paths of the list) */
      files->known_stats = g_hash_table_new (g_str_hash, g_str_equal);
      for (node = filelist; node; node = g_list_next (node))
         g_hash_table_insert (files->known_stats, node->data,
                              (gpointer) &gimv_image_info_stat_later);

      if (conf.thumbwin_raise_window)
         gtk_window_present (GTK_WINDOW (ao->tw));
      if (tv) {
         g_signal_handlers_disconnect_by_func (tv->container, async_tab_closed, ao);
      } else {
         tv = gimv_thumb_win_create_new_tab (ao->tw);
         g_set_weak_pointer (&ao->tv, tv);
      }
      g_signal_connect (tv->container, "destroy", G_CALLBACK (async_tab_closed), ao);
      gimv_thumb_view_reload (tv, files, GIMV_THUMB_VIEW_MODE_DIR);
      files_loader_delete (files);
   }
}


static gboolean
async_dispatch (gpointer data)
{
   AsyncMsg *msg = data;
   AsyncOpen *ao = msg->ao;

   switch (msg->kind) {
   case MSG_NAMES:
      async_names (ao, msg->filelist, msg->dirlist);
      break;
   case MSG_STATS:
      if (ao->tv && !g_cancellable_is_cancelled (ao->cancel))
         gimv_thumb_view_set_stats (ao->tv, (const gchar * const *) msg->paths->pdata,
                                    (const struct stat *) (gpointer) msg->sts->data,
                                    msg->paths->len);
      g_ptr_array_unref (msg->paths);
      g_array_unref (msg->sts);
      break;
   case MSG_DONE:
      /* the ones not read (gone meanwhile, or stopped): as they are */
      if (ao->tv) {
         g_signal_handlers_disconnect_by_func (ao->tv->container, async_tab_closed, ao);
         gimv_thumb_view_stats_given_up (ao->tv);
      }
      async_open_free (ao);
      break;
   }
   g_free (msg);
   return G_SOURCE_REMOVE;
}


static void
async_post (AsyncOpen *ao, AsyncMsgKind kind, AsyncMsg *msg)
{
   if (!msg) msg = g_new0 (AsyncMsg, 1);
   msg->ao = ao;
   msg->kind = kind;
   g_main_context_invoke_full (NULL, G_PRIORITY_DEFAULT, async_dispatch, msg, NULL);
}


static gint
cmp_paths (gconstpointer a, gconstpointer b)
{
   return strcmp (a, b);
}


static gpointer
async_thread (gpointer data)
{
   AsyncOpen *ao = data;
   GCancellable *cancel = ao->cancel;
   GList *filelist = NULL, *dirlist = NULL, *node;
   GPtrArray *paths = g_ptr_array_new_with_free_func (g_free);
   AsyncMsg *msg;
   DIR *dp;
   struct dirent *entry;
   gboolean stdout_names = (ao->flags & GETDIR_DISP_STDOUT) != 0;

   if (stdout_names) fprintf (stdout, _("scandir = %s\n"), ao->dirname);

   /* the names: the type from the folder itself (d_type), a file looked at
      only when it does not say (a link: where it goes) */
   if ((dp = opendir (ao->dirname))) {
      while ((entry = readdir (dp)) && !g_cancellable_is_cancelled (cancel)) {
         gchar *path;
         gboolean is_dir;

         if (!strcmp (entry->d_name, ".") || !strcmp (entry->d_name, "..")) continue;
         if (!(ao->flags & GETDIR_READ_DOT) && entry->d_name[0] == '.') continue;
         path = g_strconcat (ao->dirname, entry->d_name, NULL);
#ifdef _DIRENT_HAVE_D_TYPE
         if (entry->d_type == DT_DIR)
            is_dir = TRUE;
         else if (entry->d_type == DT_REG)
            is_dir = FALSE;
         else
#endif
            is_dir = isdir (path);
         if (is_dir) {
            dirlist = g_list_prepend (dirlist, path);
         } else if (!(ao->flags & GETDIR_DETECT_EXT)
                    || gimv_image_detect_type_by_ext (path)
                    || ((ao->flags & GETDIR_GET_ARCHIVE)
                        && fr_archive_utils_get_file_name_ext (path))) {
            if (stdout_names) fprintf (stdout, _("filename = %s\n"), path);
            filelist = g_list_prepend (filelist, path);
         } else {
            g_free (path);
         }
      }
      closedir (dp);
   } else {
      g_warning ("cannot open directory: %s", ao->dirname);
   }
   filelist = g_list_sort (filelist, cmp_paths);
   dirlist = g_list_sort (dirlist, cmp_paths);
   for (node = filelist; node; node = g_list_next (node))
      g_ptr_array_add (paths, g_strdup (node->data));

   msg = g_new0 (AsyncMsg, 1);
   msg->filelist = filelist;
   msg->dirlist = dirlist;
   async_post (ao, MSG_NAMES, msg);

   /* their stats, in the order of the names (the top of the view first) */
   {
      GPtrArray *batch = NULL;
      GArray *sts = NULL;
      gint64 since = g_get_monotonic_time ();
      gboolean first = TRUE;
      guint i;

      for (i = 0; i < paths->len && !g_cancellable_is_cancelled (cancel); i++) {
         struct stat st;
         const gchar *path = g_ptr_array_index (paths, ao->reverse ? paths->len - 1 - i : i);

         if (stat (path, &st) < 0) continue;
         if (!batch) {
            batch = g_ptr_array_new_with_free_func (g_free);
            sts = g_array_new (FALSE, FALSE, sizeof (struct stat));
         }
         g_ptr_array_add (batch, g_strdup (path));
         g_array_append_val (sts, st);
         if ((first && batch->len >= ASYNC_FIRST_BATCH)
             || g_get_monotonic_time () - since >= ASYNC_BATCH_USEC)
         {
            msg = g_new0 (AsyncMsg, 1);
            msg->paths = batch;
            msg->sts = sts;
            async_post (ao, MSG_STATS, msg);
            batch = NULL;
            sts = NULL;
            first = FALSE;
            since = g_get_monotonic_time ();
         }
      }
      if (batch) {
         msg = g_new0 (AsyncMsg, 1);
         msg->paths = batch;
         msg->sts = sts;
         async_post (ao, MSG_STATS, msg);
      }
   }
   g_ptr_array_unref (paths);

   /* the last message: ao is freed there */
   async_post (ao, MSG_DONE, NULL);
   return NULL;
}


void
open_dir_images_async (const gchar *dir, GimvThumbWin *tw, ScanSubDirType scan_subdir)
{
   AsyncOpen *ao;
   GimvThumbView *tv;
   gchar *dirname;

   g_return_if_fail (dir && *dir);

   /* the others as they were: in the window, read and shown at once */
   if (!tw || scan_subdir != SCAN_SUB_DIR_NONE || !g_list_find (gimv_thumb_win_get_list (), tw)) {
      open_dir_images (dir, tw, NULL, LOAD_CACHE, scan_subdir);
      return;
   }

   dirname = add_slash (dir);
   if (access (dirname, R_OK)) {
      g_free (dirname);
      open_dir_images (dir, tw, NULL, LOAD_CACHE, scan_subdir);   /* says why */
      return;
   }

   /* open: shown */
   tv = gimv_thumb_view_find_opened_dir (dirname);
   if (tv) {
      gint pagenum = gtk_notebook_page_num (GTK_NOTEBOOK (tv->tw->notebook), tv->container);
      gtk_window_present (GTK_WINDOW (tv->tw));
      gtk_notebook_set_current_page (GTK_NOTEBOOK (tv->tw->notebook), pagenum);
      g_free (dirname);
      return;
   }

   if (!dirs_opening)
      dirs_opening = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
   if (g_hash_table_contains (dirs_opening, dirname)) {
      g_free (dirname);
      return;
   }
   g_hash_table_add (dirs_opening, g_strdup (dirname));

   {
      gchar *name = g_filename_display_name (dirname);
      gchar *text = g_strdup_printf (_("Reading the folder: %s"), name);
      gimv_thumb_win_show_note (tw, text);
      g_free (text);
      g_free (name);
   }

   /* the tables of the types by extension, made here (not in the thread) */
   gimv_mime_types_get_type_from_ext ("gimv-none");

   ao = g_new0 (AsyncOpen, 1);
   ao->dirname = dirname;
   g_set_weak_pointer (&ao->tw, tw);
   ao->cancel = g_cancellable_new ();
   ao->flags = GETDIR_FOLLOW_SYMLINK;
   if (conf.read_dotfile)          ao->flags |= GETDIR_READ_DOT;
   if (conf.detect_filetype_by_ext) ao->flags |= GETDIR_DETECT_EXT;
   if (conf.thumbview_show_archive) ao->flags |= GETDIR_GET_ARCHIVE;
   if (conf.disp_filename_stdout)   ao->flags |= GETDIR_DISP_STDOUT;
   {
      GimvSortFlag sort_flags = 0;
      gimv_thumb_win_get_sort_type (tw, &sort_flags);
      ao->reverse = (sort_flags & GIMV_SORT_REVERSE) != 0;
   }
   ao->tab_timer = g_timeout_add (ASYNC_TAB_DELAY, async_show_tab, ao);

   /* a thread of its own: not waiting behind the other work of gimv */
   g_thread_unref (g_thread_new ("gimv-open-dir", async_thread, ao));
}



static gint
progress_timeout (gpointer data)
{
   /* GTK4: activity mode of GtkProgress -> gtk_progress_bar_pulse () */
   gtk_progress_bar_pulse (GTK_PROGRESS_BAR (data));

   return (TRUE);
}



static void
cb_archive_action_started (FRArchive *archive,
                           FRAction action, 
                           gpointer data)
{
}


static void
cb_archive_action_performed (FRArchive *archive,
                             FRAction action, 
                             FRProcError error, 
                             gpointer data)
{
   GimvThumbWin *tw = data;
   GtkWindow *window = tw ? GTK_WINDOW (tw) : NULL;

   if (error != FR_PROC_ERROR_NONE) {
      if (error == FR_PROC_ERROR_COMMAND_NOT_FOUND) {
         gtkutil_message_dialog (_("Error!"),
                                 _("Command not found!\n"),
                                 window);
      } else if (error == FR_PROC_ERROR_STOPPED) {
         gtkutil_message_dialog (_("Canceled"),
                                 _("Processing the archive file was\n"
                                   "canceled by the user."),
                                 window);
      } else if (g_object_get_data (G_OBJECT (archive), "gimv-error-shown")) {
         /* told once for an archive */
         g_print (_("An error occurred while processing the archive file.\n"));
      } else {
         g_print (_("An error occurred while processing the archive file.\n"));
         g_object_set_data (G_OBJECT (archive), "gimv-error-shown",
                            GINT_TO_POINTER (1));
         gtkutil_message_dialog (_("Error!"),
                                 _("An error occurred while processing\n"
                                   "the archive file."),
                                 window);
      }
      goto ERROR;
   }

   switch (action) {
   case FR_ACTION_LIST:
      break;

   default:
      break;
   }

ERROR:
   gimv_main_quit ();
}


static void
cb_archive_destroy (FRArchive *archive,
                    gpointer data)
{
   gchar *temp_dir;
   temp_dir = g_object_get_data (G_OBJECT (archive), "temp-root");
   if (!temp_dir || !*temp_dir)
      temp_dir = g_object_get_data (G_OBJECT (archive), "temp-dir");

   if (!temp_dir || !*temp_dir) return;

   /* remove temporary files */
   if (isdir (temp_dir)) {
      remove_dir (temp_dir);
   }
}


gint
open_archive_images (const gchar *filename,
                     GimvThumbWin *tw, GimvThumbView *tv_org,
                     ThumbLoadType type)
{
   FRArchive *archive;
   GimvThumbWin *tw_tmp;
   GimvThumbView *tv;
   gboolean success;
   gchar *ext, *temp_dir;
   FilesLoader *files;
   GList *node;
   guint timer = 0;

   g_return_val_if_fail (filename, THUMB_LOAD_DONE);

   tv = gimv_thumb_view_find_opened_archive (filename);
   if (!tv_org && tv) {
      gint pagenum;
      tw_tmp = tv->tw;
      gtk_window_present (GTK_WINDOW (tw_tmp));
      pagenum = gtk_notebook_page_num (GTK_NOTEBOOK (tw_tmp->notebook),
                                       tv->container);
      gtk_notebook_set_current_page (GTK_NOTEBOOK (tw_tmp->notebook), pagenum);
      return THUMB_LOAD_DONE;
   }

   node = files_loader_list;
   while (node) {
      FilesLoader *fl = node->data;
      if (fl && fl->archive && !strcmp (fl->archive->filename, filename))
         return THUMB_LOAD_DONE;
      node = g_list_next (node);
   }

   ext = fr_archive_utils_get_file_name_ext (filename);
   g_return_val_if_fail (ext, THUMB_LOAD_DONE);

   archive = fr_archive_new ();
   g_return_val_if_fail (archive, THUMB_LOAD_DONE);

   /* set progress bar */
   if (tw) {
      gtk_progress_bar_pulse (GTK_PROGRESS_BAR (tw->progressbar));
      timer = g_timeout_add (50, (GSourceFunc)progress_timeout, tw->progressbar);
   }

   g_signal_connect (G_OBJECT (archive),
                       "start",
                       G_CALLBACK (cb_archive_action_started),
                       NULL);
   g_signal_connect (G_OBJECT (archive),
                       "done",
                       G_CALLBACK (cb_archive_action_performed),
                       tw);
   g_signal_connect (G_OBJECT (archive),
                       "destroy",
                       G_CALLBACK (cb_archive_destroy),
                       NULL);

   /* a folder of its own for each archive opened: the archive's name is
      not known before fr_archive_load (), and with it NULL here all the
      archives shared one folder (since 0.2.27).  A page of one (003.jpg)
      was then taken for the page of the same name of another extracted
      before, and an archive's folder removed was the folder of all. */
   {
      static guint serial = 0;
      gchar *n = g_strdup_printf ("%u", ++serial);
      temp_dir = g_build_filename (get_temp_dir_name (), n, filename, NULL);
      /* removed whole with the archive */
      g_object_set_data_full (G_OBJECT (archive), "temp-root",
                              g_build_filename (get_temp_dir_name (), n, NULL),
                              (GDestroyNotify) g_free);
      g_free (n);
   }
   g_object_set_data_full (G_OBJECT (archive), "temp-dir", temp_dir,
                             (GDestroyNotify) g_free);

   files = files_loader_new ();
   files->thumb_load_type = type;
   files->archive = archive;

   tw_tmp = select_thumbnail_window (tw);
   if (!tw_tmp) goto ERROR;

   if (tv_org)
      tv = tv_org;
   else
      tv = gimv_thumb_win_create_new_tab (tw_tmp);

   /* get file list from archive */
   success = fr_archive_load (archive, filename);
   if (!success) {
      GtkWindow *window = tw_tmp ? GTK_WINDOW (tw_tmp) : NULL;
      g_object_unref (G_OBJECT (archive));
      /* g_object_set_data (G_OBJECT (archive), "progress-bar", NULL); */
      gtkutil_message_dialog (_("Error!"),
                              _("Cannot load this archive file.\n"),
                              window);
      goto ERROR;
   }

   gimv_main ();   /* wait */

   if (archive->process->error == FR_PROC_ERROR_NONE) {
      gimv_thumb_view_reload (tv, files, GIMV_THUMB_VIEW_MODE_ARCHIVE);
   }

ERROR:
   files_loader_delete (files);      

   /* unset progress bar */
   if (tw) {
      if (timer)
         g_source_remove (timer);
      gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR(tw->progressbar), 0.0);
   }
   if (tw_tmp) {
      gimv_thumb_win_set_statusbar_page_info (tw_tmp,
                                              GIMV_THUMB_WIN_CURRENT_PAGE);
   }
   return THUMB_LOAD_DONE;
}


gint
open_dirs (FilesLoader *files, GimvThumbWin *tw,
           ThumbLoadType type, gboolean scan_subdir)
{
   gint i;
   gint listnum;
   gint retval = FALSE;
   LoadStatus status;

   if (g_list_length (files->dirlist) > 0) {
      listnum = g_list_length (g_list_first(files->dirlist));
      for (i = 0; i < listnum; i++) {

         gimv_flush_events ();

         status = open_dir_images (files->dirlist->data, tw, NULL,
                                   type, scan_subdir);

         if (files->status == STOP || files->status < 0
             || status == STOP || status < 0
             || loading_stop)
         {
            return files->status = STOP;
         } else {
            retval = status || retval;
         }

         files->dirlist = g_list_next (files->dirlist);
      }
   }

   return retval;
}


gint
open_images_dirs (GList *list, GimvThumbWin *tw,
                  ThumbLoadType type, gboolean scan_subdir)
{
   FilesLoader *files;
   GList *node;
   gchar *path;
   LoadStatus retval = FALSE;

   files = files_loader_new ();
   files->thumb_load_type = type;

   node = list;
   while (node) {
      path = node->data;
      if (isdir (path)) {
         files->dirlist = g_list_append (files->dirlist, g_strdup (path));
      } else if (file_exists (path)
                 && (!conf.detect_filetype_by_ext
                     || gimv_image_detect_type_by_ext (path)
                     || fr_archive_utils_get_file_name_ext (path)))
      {
         files->filelist = g_list_append (files->filelist, g_strdup (path));
      }
      node = g_list_next (node);
   }

   if (files->filelist) {
      if (tw)
         retval = open_image_files_in_thumbnail_view (files, tw, NULL);
      else
         retval = open_image_files (files);
   }

   if (files->dirlist)
      retval = open_dirs (files, tw, type, scan_subdir) || retval;

   files_loader_delete (files);

   return retval;
}


/*
 *  The file open dialog.
 *
 *  GTK4: GtkFileSelection is gone and GtkFileChooserDialog is deprecated
 *  since GTK 4.10.  GtkFileDialog, its replacement, can not have extra
 *  buttons and closes once files are chosen, so the former actions are
 *  chosen from the selection:
 *    - one file or archive:  opened as with the former "OK" button
 *                            (archives and images in a new window);
 *    - several files:        "Thumbnails of the selected files" when the
 *                            dialog was opened from a thumbnail window,
 *                            "Open selected files" otherwise.
 */
typedef struct _FileSel
{
   GtkFileDialog *dialog;
   GimvThumbWin  *tw;
} FileSel;


static gchar **
filebrowser_get_selections (GListModel *model)
{
   GPtrArray *array;
   guint i, n;

   if (!model) return NULL;

   n = g_list_model_get_n_items (model);
   array = g_ptr_array_new ();
   for (i = 0; i < n; i++) {
      GFile *file = g_list_model_get_item (model, i);
      gchar *path = file ? g_file_get_path (file) : NULL;

      if (path)
         g_ptr_array_add (array, path);
      if (file)
         g_object_unref (file);
   }

   if (array->len == 0) {
      g_ptr_array_free (array, TRUE);
      return NULL;
   }

   g_ptr_array_add (array, NULL);
   return (gchar **) g_ptr_array_free (array, FALSE);
}


static void
filebrowser_open_files (gchar **path, GimvThumbWin *tw, ImgWinType type)
{
   FilesLoader *files;
   gint i;

   if (!path) return;

   files = files_loader_new ();

   for (i = 0; path[i]; i++) {
      /* directories: opened in tabs of their own below */
      if (g_file_test (path[i], G_FILE_TEST_IS_DIR))
         continue;

      if (!(conf.detect_filetype_by_ext)
          || gimv_image_detect_type_by_ext (path[i])
          || fr_archive_utils_get_file_name_ext (path[i]))
      {
         files->filelist = g_list_append (files->filelist, g_strdup (path[i]));
      }
   }

   if (type == THUMBNAIL_WINDOW) {
      if (files->filelist) {
         files->status = THUMB_LOADING;
         open_image_files_in_thumbnail_view (files, tw, NULL);
      }
   } else if (files->filelist) {
      files->status = IMAGE_LOADING;
      open_image_files_in_image_view (files);
   }

   files_loader_delete (files);

   /* GTK4 port: "Thumbnails of the selected files" also opens the selected
      directories (each in a tab, as a double click in the directory view;
      the GTK 4 file chooser enters a directory on OK instead of returning
      it) */
   if (type == THUMBNAIL_WINDOW) {
      for (i = 0; path[i]; i++) {
         if (!g_file_test (path[i], G_FILE_TEST_IS_DIR)) continue;

         /* the thumbnail window may have been closed meanwhile */
         if (tw && !g_list_find (gimv_thumb_win_get_list (), tw))
            tw = NULL;

         open_dir_images (path[i], tw, NULL, LOAD_CACHE,
                          conf.scan_dir_recursive);
      }
   }
}


static void
filebrowser_open_file (const gchar *filename, GimvThumbWin *tw)
{
   GimvImageWin *iw;
   struct stat st;

   if (!filename) {
      g_print (_("No file name specified!\n"));
      return;
   }

   if (!stat(filename, &st)) {
      /* if path is directory */
      if (S_ISDIR(st.st_mode)) {
         open_dir_images(filename, tw, NULL, LOAD_CACHE,
                         conf.scan_dir_recursive);

         /* if path is archvie file */
      } else if (fr_archive_utils_get_file_name_ext (filename)) {
         open_archive_images (filename, tw, NULL, LOAD_CACHE);

         /* if path is file */
      } else if (!(conf.detect_filetype_by_ext)
                 || gimv_image_detect_type_by_ext (filename))
      {
         GimvImageInfo *info = gimv_image_info_get (filename);
         if (info)
            iw = gimv_image_win_open_window_auto (info);
      } else {
         g_print (_("Not an image file (or an unsupported format)!\n"));
      }
   }
}


static void
cb_filebrowser_ready (GObject *source, GAsyncResult *result, gpointer data)
{
   FileSel *filesel = data;
   GimvThumbWin *tw = filesel->tw;
   GListModel *files;
   gchar **path = NULL;
   GError *error = NULL;

   files = gtk_file_dialog_open_multiple_finish (GTK_FILE_DIALOG (source),
                                                 result, &error);
   g_clear_error (&error);   /* cancelled or dismissed */

   /* the thumbnail window may have been closed meanwhile */
   if (tw && !g_list_find (gimv_thumb_win_get_list (), tw))
      tw = NULL;
   if (tw && tw->open_dialog == filesel->dialog)
      tw->open_dialog = NULL;

   if (files) {
      path = filebrowser_get_selections (files);
      g_object_unref (files);
   }

   if (path && path[0] && !path[1]) {
      filebrowser_open_file (path[0], tw);
   } else if (path) {
      filebrowser_open_files (path, tw,
                              tw ? THUMBNAIL_WINDOW : IMAGE_VIEW_WINDOW);
   }

   g_strfreev (path);
   g_object_unref (filesel->dialog);
   g_free (filesel);
}


/*
 *  create_filebrowser:
 *     @ Show the file open dialog.
 *
 *  parent : The thumbnail window to open the files in (or NULL).
 */
void
create_filebrowser (gpointer parent)
{
   FileSel *filesel;
   GtkWindow *transient_for;

   filesel = g_new0 (FileSel, 1);
   filesel->dialog = gtk_file_dialog_new ();
   filesel->tw     = (GimvThumbWin *) parent;

   gtk_file_dialog_set_title (filesel->dialog, _("Load file(s)"));
   /* GtkFileSelection was not modal */
   gtk_file_dialog_set_modal (filesel->dialog, FALSE);

   /* GtkFileSelection started in the current directory, GtkFileChooser
      would show "Recent" */
   {
      gchar *cwd = g_get_current_dir ();
      GFile *folder = g_file_new_for_path (cwd);
      gtk_file_dialog_set_initial_folder (filesel->dialog, folder);
      g_object_unref (folder);
      g_free (cwd);
   }

   if (filesel->tw) {
      filesel->tw->open_dialog = filesel->dialog;
      transient_for = GTK_WINDOW (filesel->tw);
   } else {
      transient_for = gimv_get_default_transient_parent (NULL);
   }

   gtk_file_dialog_open_multiple (filesel->dialog, transient_for, NULL,
                                  cb_filebrowser_ready, filesel);
}



#ifdef GIMV_DEBUG
void
file_disp_loading_status (FilesLoader *files)
{
   g_print ("Loading ID: %p   ", files);
   g_print ("status ID: %d   ", files->status);

   switch (files->status) {
   case NO_OPEN_FILE:
      g_print ("Loading status: NO_OPEN_FILE\n");
      break;
   case END:
      g_print ("Loading status: END\n");
      break;
   case GETTING_FILELIST:
      g_print ("Loading status: GETTING_FILELIST\n");
      break;
   case IMAGE_LOADING:
      g_print ("Loading status: IMAGE_LOADING\n");
      break;
   case IMAGE_LOAD_DONE:
      g_print ("Loading status: IMAGE_LOAD_DONE\n");
      break;
   case THUMB_LOADING:
      g_print ("Loading status: THUMB_LOADING\n");
      break;
   case THUMB_LOAD_DONE:
      g_print ("Loading status: THUMB_LOAD_DONE\n");
      break;
   case CANCEL:
      g_print ("Loading status: CANCEL\n");
      break;
   case STOP:
      g_print ("Loading status: STOP\n");
      break;
   case CONTAINER_DESTROYED:
      g_print ("Loading status: CONTAINER_DESTROYED\n");
      break;
   case WINDOW_DESTROYED:
      g_print ("Loading status: WINDOW_DESTROYED\n");
      break;
   default:
      break;
   }
}
#endif /* GIMV_DEBUG */
