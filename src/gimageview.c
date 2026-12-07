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
 * $Id: gimageview.c,v 1.50 2004/02/24 18:04:19 makeinu Exp $
 */

#include <stdlib.h>
#include <string.h>
#include <locale.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gimageview.h"
#include "gimv_ctl.h"
#include "gimv_color_scheme.h"
#include "menu.h"

#include "argparse.h"
#include "charset.h"
#include "dirview.h"
#include "fileload.h"
#include "fileutil.h"
#include "gfileutil.h"
#include "gimv_image.h"
#include "gimv_icon_stock.h"
#include "gimv_image_win.h"
#include "gimv_plugin.h"
#include "gimv_slideshow.h"
#include "gimv_thumb_cache.h"
#include "gimv_thumb_win.h"
#include "prefs.h"
#include "gimv_books.h"
#ifdef ENABLE_INDEX
#include "gimv_index.h"
#endif

#include "fr-archive.h"

/* private functions */
void                gimageview_init         (gint    *argc,
                                             gchar   *argv[]);
static FilesLoader *get_files_from_argument (gint     argc,
                                             gchar   *argv[],
                                             gint     remaining);
static gint         idle_open_image_startup (gpointer data);
static gint         idle_slideshow_startup  (gpointer data);


extern ArgsVal args_val;


void
gimv_charset_init (void)
{
   charset_set_locale_charset (conf.charset_locale);
   charset_set_internal_charset (conf.charset_internal);
   conf.charset_auto_detect_fn
      = charset_get_auto_detect_func (conf.charset_auto_detect_lang);
}


gchar *
gimv_filename_to_locale (const gchar *filename)
{
	return charset_internal_to_locale (filename);
}


gchar *
gimv_filename_to_internal (const gchar *filename)
{
	return charset_to_internal (filename,
                               conf.charset_filename,
                               conf.charset_auto_detect_fn,
                               conf.charset_filename_mode);
}


static void
load_css_file (const gchar *filename, guint priority)
{
   GtkCssProvider *provider;
   GdkDisplay *display;

   if (!filename || !g_file_test (filename, G_FILE_TEST_IS_REGULAR))
      return;

   display = gdk_display_get_default ();
   if (!display) return;

   provider = gtk_css_provider_new ();
   gtk_css_provider_load_from_path (provider, filename);
   gtk_style_context_add_provider_for_display (display,
                                               GTK_STYLE_PROVIDER (provider),
                                               priority);
   g_object_unref (provider);
}


void
gimageview_init (gint *argc, gchar *argv[])
{
   gchar buf[MAX_PATH_LEN];

   /* set locale */
   setlocale (LC_ALL, "");
   bindtextdomain (PACKAGE, LOCALEDIR);
   bind_textdomain_codeset (PACKAGE, "UTF-8");
   textdomain (PACKAGE);

   /* Gtk Initialize */
   /* GTK4: gtk_init () takes no arguments and doesn't parse the command
      line any more: all arguments are handled by arg_parse (). */
   g_set_prgname ("gimv");
   g_set_application_name ("GImageView");
   gtk_init ();

   /* the icons of GImageView itself, for those the icon theme lacks
    * (placed straight in the directory: "unthemed", looked at last) */
   g_snprintf (buf, MAX_PATH_LEN, "%s/icons", DATADIR);
   gtk_icon_theme_add_search_path (gtk_icon_theme_get_for_display (gdk_display_get_default ()),
                                   buf);

   /* style: GTK4 has no gtkrc, load CSS files instead */
   g_snprintf (buf, MAX_PATH_LEN, "%s/%s", DATADIR, GIMV_GTK_CSS);
   load_css_file (buf, GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
   g_snprintf (buf, MAX_PATH_LEN, "%s/%s/%s",
               g_getenv ("HOME"), GIMV_RC_DIR, GIMV_USER_GTK_CSS);
   load_css_file (buf, GTK_STYLE_PROVIDER_PRIORITY_USER);

   /* load config */
   prefs_load_config ();

   /* how GTK draws (no window drawn yet) */
   prefs_apply_renderer ();

   /* light / dark colors (GTK4 port) */
   gimv_color_scheme_apply ();
   gimv_theme_colors_init ();

   /* key bindings of the menus (GTK2: gtk_accel_map_load ()) */
   g_snprintf (buf, MAX_PATH_LEN, "%s/%s/%s", g_getenv("HOME"),
               GIMV_RC_DIR, GIMV_KEYACCEL_RC);
   gimv_accel_map_load (buf);

   /* gimv_image_init (); */

   /* load plugins */
   gimv_plugin_init ();

   /* load icons */
   gimv_icon_stock_init (conf.iconset);

   /* charset conversion related setting */
   gimv_charset_init ();
}


void
gimv_quit (void)
{
   GimvThumbWin *tw;
   GimvImageWin *iw;
   GList *node;

   node = g_list_last (gimv_thumb_win_get_list());

   if (node) {
      tw = node->data;
      if (tw && conf.thumbwin_save_win_state)
         gimv_thumb_win_save_state (tw);
   }

   node = g_list_last (gimv_image_win_get_list());

   if (node) {
      iw = node->data;
      if (iw && conf.imgwin_save_win_state)
         gimv_image_win_save_state (iw);
   }

   /* save config to disk */
   prefs_save_config ();
   gimv_books_save ();
   {
      gchar buf[MAX_PATH_LEN];
      g_snprintf (buf, MAX_PATH_LEN, "%s/%s/%s", g_getenv("HOME"),
                  GIMV_RC_DIR, GIMV_KEYACCEL_RC);
      gimv_accel_map_save (buf);
   }

   remove_temp_dir ();

#ifdef ENABLE_INDEX
   gimv_index_quit ();
#endif

   gimv_main_quit ();
}


/*
 * A URI given on the command line (the desktop file passes %U) to a path:
 * file:// and the FUSE paths of GIO as they are; trash:/// (the trash of
 * Thunar, Nautilus, ...) to the file in the trash.  NULL: not a URI.
 */
static gchar *
trash_name_to_path (const gchar *name)
{
   GString *s;
   const gchar *p;

   if (name[0] != '\\') {
      /* in the trash of the home folder: its name ('`' escapes a first
         '\' or '`') */
      if (name[0] == '`') name++;
      return g_build_filename (g_get_user_data_dir (), "Trash", "files",
                               name, NULL);
   }

   /* in the trash of another disk: the full path, each '/' as '\', '\'
      and '`' escaped by '`' (as gvfs names them) */
   s = g_string_new (NULL);
   for (p = name; *p; p++) {
      if (*p == '`' && p[1]) {
         g_string_append_c (s, *++p);
      } else if (*p == '\\') {
         g_string_append_c (s, '/');
      } else {
         g_string_append_c (s, *p);
      }
   }
   return g_string_free (s, FALSE);
}


static gchar *
local_path_from_uri (const gchar *arg)
{
   gchar *scheme, *path = NULL;
   GFile *file;

   /* a file named like a URI is the file */
   if (file_exists (arg) || isdir (arg)) return NULL;
   scheme = g_uri_parse_scheme (arg);
   if (!scheme) return NULL;

   file = g_file_new_for_uri (arg);
   path = g_file_get_path (file);
   if (path && !file_exists (path) && !isdir (path))
      g_clear_pointer (&path, g_free);

   if (!path && !g_ascii_strcasecmp (scheme, "trash")) {
      gchar *rest, *slash, *first, *top_uri, *sub = NULL;
      GFile *top;
      GFileInfo *info;

      /* the item in the trash (the first part) and the path inside it */
      rest = g_uri_unescape_string (arg + strlen ("trash://"), NULL);
      first = rest;
      while (*first == '/') first++;
      slash = strchr (first, '/');
      if (slash) {
         *slash = '\0';
         sub = slash + 1;
      }

      if (*first) {
         /* gvfs tells where the item is ... */
         gchar *esc = g_uri_escape_string (first, NULL, FALSE);
         top_uri = g_strconcat ("trash:///", esc, NULL);
         g_free (esc);
         top = g_file_new_for_uri (top_uri);
         info = g_file_query_info (top, G_FILE_ATTRIBUTE_STANDARD_TARGET_URI,
                                   G_FILE_QUERY_INFO_NONE, NULL, NULL);
         if (info) {
            const gchar *target = g_file_info_get_attribute_string
               (info, G_FILE_ATTRIBUTE_STANDARD_TARGET_URI);
            if (target) path = g_filename_from_uri (target, NULL, NULL);
            g_object_unref (info);
         }
         g_object_unref (top);
         g_free (top_uri);

         /* ... or, without gvfs, its name */
         if (!path) path = trash_name_to_path (first);

         if (sub && *sub) {
            gchar *full = g_build_filename (path, sub, NULL);
            g_free (path);
            path = full;
         }
      }
      g_free (rest);
   }

   g_object_unref (file);
   g_free (scheme);

   /* a URI not reachable as a file stays as it was (reported as before) */
   return path ? path : g_strdup (arg);
}


static FilesLoader *
get_files_from_argument (gint argc, gchar *argv[], gint remaining)
{
   FilesLoader *files = NULL;
   gchar *path;
   gint i;

   files = files_loader_new ();

#ifdef GIMV_DEBUG
   g_print ("Program start\n");
   file_disp_loading_status (files);
#endif /* GIMV_DEBUG */

   for (i = remaining; i < argc; i++) {
      if (conf.conv_rel_path_to_abs) {
         path = relpath2abs (argv[i]);
      } else {
         path = g_strdup (argv[i]);
      }

      /* store dir list */
      if (isdir (path)) {
         files->dirlist = g_list_append (files->dirlist, path);

         /* detect image file by file name extension */
      } else if (file_exists (path)
                 && (args_val.ignore_ext
                     || gimv_image_detect_type_by_ext (path)
                     || fr_archive_utils_get_file_name_ext (path)))
      {
         files->filelist = g_list_append (files->filelist, path);
      } else {
         g_free (path);
      }
   }

   return files;
}


static gint
idle_open_image_startup (gpointer data)
{
   gboolean quit_main = FALSE;
   FilesLoader *files = (FilesLoader *) data;
   LoadStatus status = FALSE;

   status = open_image_files(files);
   if (args_val.read_dir) {
      status = open_dirs (files, NULL, LOAD_CACHE, args_val.read_dir_recursive)
         || status;
   }

   if (!status) {
      if (!conf.startup_no_warning) {
         g_warning (_("No image file specified!"));
         if (!conf.startup_read_dir)
            g_warning (_("To scan a directory, use the \"-d\" option."));
      }
      /* quit if no window opened */
      if (!gimv_thumb_win_get_list() && !gimv_image_win_get_list()) {
         if (!conf.startup_no_warning)
            g_warning (_("No window is open! Quitting..."));
         quit_main = TRUE;
      }
   }

   files_loader_delete (files);

   /* reset config */
   prefs_load_config ();

   if (quit_main)
      gimv_main_quit ();

   return FALSE;
}


static gint
idle_slideshow_startup (gpointer data)
{
   GimvSlideShow *slideshow = (GimvSlideShow *) data;

   /* reset config */
   prefs_load_config ();

   gimv_slideshow_play (slideshow);

   return FALSE;
}


static void
startup_slideshow (FilesLoader *files)
{
   GimvSlideShow *slideshow;
   GList *list, *filelist;

   /* get file list from directories */
   if (args_val.read_dir) {
      GList *tmplist = g_list_copy (files->dirlist);
      gint flags = 0;

      if (!args_val.ignore_ext)
         flags = flags | GETDIR_DETECT_EXT;
      if (args_val.read_dot)
         flags = flags | GETDIR_READ_DOT;
      if (args_val.read_dir_recursive) {
         flags = flags | GETDIR_RECURSIVE;
         if (conf.recursive_follow_link)
            flags = flags | GETDIR_FOLLOW_SYMLINK;
      }
      if (conf.disp_filename_stdout)
         flags = flags | GETDIR_DISP_STDOUT;

      for (list = tmplist; list; list = g_list_next (list)) {
         gchar *dirname = list->data;
         GList *filelist = NULL, *dirlist = NULL;
         if (dirname && *dirname) {
            get_dir (dirname, flags, &filelist, &dirlist);
            files->filelist = g_list_concat (files->filelist, filelist);
            files->dirlist = g_list_concat (files->dirlist, dirlist);
         }
      }
      g_list_free (tmplist);
   }

   filelist = NULL;
   for (list = files->filelist; list; list = g_list_next (list)) {
      GimvImageInfo *info = gimv_image_info_get (list->data);

      if (info)
         filelist = g_list_append (filelist, info);
   }

   /* init slideshow */
   slideshow = gimv_slideshow_new_with_filelist (filelist, filelist);
   gimv_slideshow_open_window (slideshow);
   gimv_slideshow_set_interval (slideshow, args_val.slideshow_interval * 1000);
   /* files->filelist = NULL; */

   /*
   if (g_list_length (slideshow->filelist) < 1)
   arg_help (argv, stderr);
   */

   g_idle_add (idle_slideshow_startup, slideshow);

   files_loader_delete (files);
}


#ifdef ENABLE_SPLASH
gint splash_timer_id;
static GtkWidget *splash_window = NULL;
static void splash_watch_toplevels (gboolean watch);

static gboolean
timeout_splash (GtkWidget *splash)
{
   g_return_val_if_fail (splash, FALSE);

   if (splash_window == splash) {
      splash_window = NULL;
      splash_watch_toplevels (FALSE);
   }
   gimv_widget_destroy (splash);
   splash_timer_id = -1;

   return FALSE;
}


static void
show_splash ()
{
   GtkWidget *window;
   GtkWidget *pixmap;

   pixmap = gimv_icon_stock_get_widget ("gimageview");

   window = gimv_popup_window_new ();
   /* GTK4: windows can't be positioned (GTK_WIN_POS_CENTER); the window
      is undecorated already */
   gtk_window_set_decorated (GTK_WINDOW (window), FALSE);

   gimv_container_add (GTK_WIDGET (window), pixmap);
   gimv_icon_stock_free_icon ("gimageview");

   gtk_widget_set_visible(pixmap, TRUE);
   gtk_window_present (GTK_WINDOW (window));
   splash_window = window;
   splash_watch_toplevels (TRUE);

   gimv_flush_events ();

   splash_timer_id
      = g_timeout_add (1500,
                         (GSourceFunc) timeout_splash,
                         (gpointer) window);
}


/*
 *  GTK4: the GTK2 splash was a popup (override-redirect) window that stayed
 *  above the windows opened after it.  A GTK4 toplevel is covered by them,
 *  so while the splash is shown, make it transient for each new window and
 *  raise it again once that window is mapped.
 */
static gulong splash_toplevels_id = 0;

static gboolean
idle_splash_raise (gpointer data)
{
   if (splash_window)
      gtk_window_present (GTK_WINDOW (splash_window));
   return G_SOURCE_REMOVE;
}


static void
cb_splash_parent_mapped (GtkWidget *parent, gpointer data)
{
   g_idle_add (idle_splash_raise, NULL);
}


static void
cb_splash_toplevels_changed (GListModel *toplevels, guint position,
                             guint removed, guint added, gpointer data)
{
   guint i;

   if (!splash_window) return;

   for (i = position; i < position + added; i++) {
      GtkWidget *win = g_list_model_get_item (toplevels, i);

      if (win && win != splash_window && GTK_IS_WINDOW (win)
          && !gtk_window_get_transient_for (GTK_WINDOW (win)))
      {
         if (!gtk_window_get_transient_for (GTK_WINDOW (splash_window)))
            gtk_window_set_transient_for (GTK_WINDOW (splash_window),
                                          GTK_WINDOW (win));
         g_signal_connect_object (win, "map",
                                  G_CALLBACK (cb_splash_parent_mapped),
                                  splash_window, 0);
      }
      if (win) g_object_unref (win);
   }
}


static void
splash_watch_toplevels (gboolean watch)
{
   GListModel *toplevels = gtk_window_get_toplevels ();

   if (watch && !splash_toplevels_id) {
      splash_toplevels_id
         = g_signal_connect (toplevels, "items-changed",
                             G_CALLBACK (cb_splash_toplevels_changed), NULL);
   } else if (!watch && splash_toplevels_id) {
      g_signal_handler_disconnect (toplevels, splash_toplevels_id);
      splash_toplevels_id = 0;
   }
}
#endif



/******************************************************************************
 *
 *   main
 *
 ******************************************************************************/
gint
main (gint argc, gchar *argv[])
{
   GimvImageWin *iw = NULL;
   GimvThumbWin *tw = NULL;
   gint remaining;
   gboolean open_thumbwin = FALSE;
   FilesLoader *files = NULL;

   gimageview_init (&argc, argv);

   if (argc == 1) {
      open_thumbwin = TRUE;
   }

   /* override config by argument while start up*/
   arg_parse (argc, argv, &remaining);

   /* URIs (trash:///... from a file manager) to paths */
   for (gint i = remaining; i < argc; i++) {
      gchar *path = local_path_from_uri (argv[i]);
      if (path) argv[i] = path;   /* kept until the end */
   }

   /* one gimv: the one running opens the files (-N: another one) */
   if (!args_val.new_instance && !args_val.start_only) {
      GPtrArray *fw = g_ptr_array_new_with_free_func (g_free);
      gint i, status;

      g_ptr_array_add (fw, g_strdup ("open"));
      /* only to a gimv on this display with these settings; kept open
         there until closed, then this one ends (as it would on its own) */
      g_ptr_array_add (fw, g_strdup ("--display"));
      g_ptr_array_add (fw, gimv_ctl_display_name ());
      g_ptr_array_add (fw, g_strdup ("--config"));
      g_ptr_array_add (fw, gimv_ctl_config_dir ());
      g_ptr_array_add (fw, g_strdup ("--hold"));
      if (args_val.read_dir)           g_ptr_array_add (fw, g_strdup ("--dir"));
      if (args_val.read_dir_recursive) g_ptr_array_add (fw, g_strdup ("--recursive"));
      if (args_val.read_dot)           g_ptr_array_add (fw, g_strdup ("--dot"));
      if (args_val.ignore_ext)         g_ptr_array_add (fw, g_strdup ("--ignore-ext"));
      if (args_val.open_in == 1)       g_ptr_array_add (fw, g_strdup ("--image"));
      if (args_val.open_in == 2)       g_ptr_array_add (fw, g_strdup ("--thumbnail"));
      if (args_val.open_imagewin)      g_ptr_array_add (fw, g_strdup ("--imagewin"));
      if (args_val.open_thumbwin)      g_ptr_array_add (fw, g_strdup ("--thumbwin"));
      g_ptr_array_add (fw, g_strdup ("--"));
      for (i = remaining; i < argc; i++)
         g_ptr_array_add (fw, g_strdup (argv[i]));
      g_ptr_array_add (fw, NULL);

      status = gimv_ctl_forward ((gchar **) fw->pdata);
      g_ptr_array_unref (fw);
      if (status >= 0)
         exit (status);
   }

#ifdef ENABLE_SPLASH
   if (conf.startup_show_splash)
      show_splash ();
#endif

   /* open window if specified by config or argument */
   if (args_val.open_thumbwin || open_thumbwin) {
      tw = gimv_thumb_win_open_window ();
   }
   if (args_val.open_imagewin) {
      iw = gimv_image_win_open_window (NULL);
   }


   /* set FilesLoader struct data for opening files */
   files = get_files_from_argument (argc, argv, remaining);
   if (!files && !gimv_thumb_win_get_list() && !gimv_image_win_get_list()) {
      exit (1);
   } else if (tw && files && files->dirlist) {
      GList *list = g_list_last (files->dirlist);
      gchar *dirname = NULL;

      if (list) dirname = list->data;
      if (dirname) dirview_change_root (tw->dv, dirname);
   }

   /* exec slide show if specified by argument */
   if (args_val.exec_slideshow) {
      startup_slideshow (files);

   /* check filelist & dirlist and open image files */
   } else {
      g_idle_add (idle_open_image_startup, files);
   }

   (void) iw;

#ifdef ENABLE_INDEX
   /* the indexer only runs while gimv runs */
   gimv_index_init ();
#endif

   /* scripts ask it to do things (gimv-ctl) */
   gimv_ctl_init ();

   /* main roop */
   gimv_main ();

   return 0;
}
