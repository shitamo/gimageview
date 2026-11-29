/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * gimv-ctl: scripts ask the gimv running to do things, as gimv does them
 * (see src/gimv_ctl.c).  It carries the arguments, its folder and (for
 * "rename-list -") its standard input to gimv, and gives back what gimv
 * answers.  When no gimv is running it does nothing: it says so and ends
 * with the status 3.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "config.h"

#include <locale.h>
#include <stdio.h>
#include <string.h>

#include <gio/gio.h>
#include <glib/gi18n.h>

#include "gimv_ctl.h"


static void
usage (FILE *fp)
{
   fputs (_("Usage: gimv-ctl COMMAND [OPTION...] [ARGUMENT...]\n"
            "\n"
            "Asks the gimv running to do something, as gimv does it: the tags given by\n"
            "hand, the notes, the bookmarks and the thumbnails go with a file renamed,\n"
            "the index follows, no file is overwritten.  gimv must be running.\n"
            "\n"
            "Commands:\n"
            "  rename [--dry-run] PATH NEW-NAME\n"
            "      Renames a file (in its folder).\n"
            "  rename-list [--yes] [--dry-run] LIST|-\n"
            "      Renames the files of a list: a line a file, the path and the new name\n"
            "      separated by a tab (more columns are left alone; lines starting with\n"
            "      \"#\" and lines whose new name is the name now are left out).  The list\n"
            "      is shown in gimv to be confirmed; --yes renames without asking.\n"
            "  move [--yes] [--dry-run] PATH... FOLDER\n"
            "      Moves files into a folder (more than one: confirmed in gimv unless\n"
            "      --yes).\n"
            "  trash [--yes] [--dry-run] PATH...\n"
            "      Moves files to the trash (confirmed in gimv unless --yes).\n"
            "  undo\n"
            "      Gives back the last renaming or moving of gimv-ctl.\n"
            "  find [--name GLOB] [--tag TAG] [--not-tag TAG] [--person NAME]\n"
            "       [--auto-tag TAG] [--dir DIR] [--from DATE] [--to DATE]\n"
            "      Prints the paths of the images of the index that match all the\n"
            "      conditions (DATE: 2026, 2026-11, 2026-11-29 ...).\n"
            "  tags PATH...\n"
            "      Prints the tags of each image (a line: the path and the tags).\n"
            "  tag-add --tag TAG [--tag TAG]... PATH...\n"
            "  tag-remove --tag TAG [--tag TAG]... PATH...\n"
            "      Puts tags on images or takes them away.\n"
            "  comment PATH\n"
            "  comment-set PATH TEXT|-\n"
            "      Prints or sets the note of an image (\"\": none; -: the standard input).\n"
            "  bookmarks\n"
            "  bookmark-add PATH...\n"
            "  bookmark-remove PATH...\n"
            "      Prints the bookmarks (the path and the note), adds or removes them.\n"
            "  open [--dir] [--recursive] [--dot] [--ignore-ext] [--image|--thumbnail]\n"
            "       [--imagewin] [--thumbwin] [--wait] [PATH...]\n"
            "      Opens files and folders as \"gimv PATH...\" does (the options of\n"
            "      gimv -d -R -D -e -i -t -I -w); --wait: ends when the windows and\n"
            "      tabs showing the files are closed.\n"
            "  version\n"
            "      Prints the version of the gimv running.\n"
            "\n"
            "  --dry-run  shows what would be done, does nothing.\n"
            "\n"
            "Output: a line a file, a word and the paths separated by tabs:\n"
            "  renamed OLD NEW, moved OLD NEW, trashed PATH, tagged PATH, bookmarked PATH,\n"
            "  opened PATH, not-image PATH,\n"
            "  same PATH (nothing to change), error OLD NEW REASON, and what keeps a file\n"
            "  from being done: exists, twice, round, missing, bad-name, other-folder,\n"
            "  no-name (with the line of the list).\n"
            "\n"
            "Exit status: 0 done, 1 some could not be done, 2 wrong usage,\n"
            "3 gimv is not running, 4 cancelled in gimv.\n"), fp);
}


static gchar *
read_stdin (void)
{
   GString *s = g_string_new (NULL);
   gchar buf[8192];
   gsize n;

   while ((n = fread (buf, 1, sizeof (buf), stdin)) > 0)
      g_string_append_len (s, buf, n);
   return g_string_free (s, FALSE);
}


static gint
not_running (void)
{
   g_printerr (_("gimv-ctl: gimv is not running.  Start gimv, then run it again.\n"));
   return GIMV_CTL_NOT_RUNNING;
}


gint
main (gint argc, gchar *argv[])
{
   GDBusConnection *conn;
   GError *error = NULL;
   GVariantBuilder b;
   GVariant *ret;
   gchar *cwd, *input = NULL;
   const gchar *out, *err;
   gint status, i;

   setlocale (LC_ALL, "");
   bindtextdomain (GETTEXT_PACKAGE, LOCALEDIR);
   bind_textdomain_codeset (GETTEXT_PACKAGE, "UTF-8");
   textdomain (GETTEXT_PACKAGE);

   if (argc < 2) {
      usage (stderr);
      return GIMV_CTL_USAGE;
   }
   if (!strcmp (argv[1], "--help") || !strcmp (argv[1], "-h") || !strcmp (argv[1], "help")) {
      usage (stdout);
      return GIMV_CTL_OK;
   }

   conn = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, &error);
   if (!conn) {
      g_clear_error (&error);
      return not_running ();
   }

   /* "rename-list -", "comment-set PATH -": from the standard input */
   if (!strcmp (argv[1], "rename-list") || !strcmp (argv[1], "comment-set"))
      for (i = 2; i < argc; i++)
         if (!strcmp (argv[i], "-")) {
            input = read_stdin ();
            break;
         }

   g_variant_builder_init (&b, G_VARIANT_TYPE ("as"));
   for (i = 1; i < argc; i++) g_variant_builder_add (&b, "s", argv[i]);
   cwd = g_get_current_dir ();

   /* no time limit: gimv may ask the user first */
   ret = g_dbus_connection_call_sync (conn, GIMV_CTL_BUS_NAME, GIMV_CTL_PATH,
                                      GIMV_CTL_INTERFACE, "Run",
                                      g_variant_new ("(asss)", &b, cwd, input ? input : ""),
                                      G_VARIANT_TYPE ("(iss)"),
                                      G_DBUS_CALL_FLAGS_NO_AUTO_START, G_MAXINT,
                                      NULL, &error);
   g_free (cwd);
   g_free (input);
   if (!ret) {
      gint code = GIMV_CTL_FAILED;
      if (g_error_matches (error, G_DBUS_ERROR, G_DBUS_ERROR_SERVICE_UNKNOWN)
          || g_error_matches (error, G_DBUS_ERROR, G_DBUS_ERROR_NAME_HAS_NO_OWNER)
          || g_error_matches (error, G_DBUS_ERROR, G_DBUS_ERROR_UNKNOWN_OBJECT)) {
         code = not_running ();
      } else {
         g_printerr ("gimv-ctl: %s\n", error->message);
      }
      g_error_free (error);
      g_object_unref (conn);
      return code;
   }
   g_variant_get (ret, "(i&s&s)", &status, &out, &err);
   fputs (out, stdout);
   fputs (err, stderr);
   g_variant_unref (ret);
   g_object_unref (conn);
   return status;
}
