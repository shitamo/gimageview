/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView: the list of new names of "gimv-ctl rename-list".  See
 * gimv_ctl_list.h.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include "gimv_ctl_list.h"

#include <string.h>
#include <sys/stat.h>


void
gimv_ctl_row_free (gpointer p)
{
   GimvCtlRow *row = p;

   if (!row) return;
   g_free (row->path);
   g_free (row->new_path);
   g_free (row);
}


static gboolean
good_name (const gchar *name)
{
   return name && *name && strcmp (name, ".") && strcmp (name, "..")
      && !strchr (name, '/');
}


GimvCtlRow *
gimv_ctl_row_new (const gchar *path, const gchar *new_name, const gchar *cwd,
                  guint line)
{
   GimvCtlRow *row = g_new0 (GimvCtlRow, 1);
   gchar *dir;
   struct stat st;

   row->line = line;
   row->path = g_canonicalize_filename (path, cwd);
   dir = g_path_get_dirname (row->path);

   if (!new_name || !*new_name) {
      row->state = GIMV_CTL_ROW_SAME;
   } else if (strchr (new_name, '/')) {
      /* a path: in the same folder */
      gchar *np = g_canonicalize_filename (new_name, cwd);
      gchar *ndir = g_path_get_dirname (np);
      gchar *base = g_path_get_basename (np);

      row->new_path = np;
      if (strcmp (ndir, dir))
         row->state = GIMV_CTL_ROW_OTHER_DIR;
      else if (!good_name (base))
         row->state = GIMV_CTL_ROW_BAD_NAME;
      g_free (ndir);
      g_free (base);
   } else if (!good_name (new_name)) {
      row->state = GIMV_CTL_ROW_BAD_NAME;
   } else {
      row->new_path = g_build_filename (dir, new_name, NULL);
   }

   if (row->state == GIMV_CTL_ROW_OK) {
      if (!strcmp (row->new_path, row->path))
         row->state = GIMV_CTL_ROW_SAME;
      else if (lstat (row->path, &st) < 0)
         row->state = GIMV_CTL_ROW_MISSING;
   }
   g_free (dir);
   return row;
}


GPtrArray *
gimv_ctl_list_parse (const gchar *text, const gchar *cwd)
{
   GPtrArray *rows = g_ptr_array_new_with_free_func (gimv_ctl_row_free);
   gchar **lines;
   guint i;

   if (!text) return rows;
   lines = g_strsplit (text, "\n", -1);
   for (i = 0; lines[i]; i++) {
      gchar *l = lines[i];
      gsize len = strlen (l);
      gchar **cols;

      if (len && l[len - 1] == '\r') l[len - 1] = '\0';
      if (!*l || *l == '#') continue;
      cols = g_strsplit (l, "\t", 3);
      if (!cols[1]) {
         GimvCtlRow *row = g_new0 (GimvCtlRow, 1);
         row->line = i + 1;
         row->path = g_canonicalize_filename (cols[0], cwd);
         row->state = GIMV_CTL_ROW_NO_NAME;
         g_ptr_array_add (rows, row);
      } else {
         g_ptr_array_add (rows, gimv_ctl_row_new (cols[0], cols[1], cwd, i + 1));
      }
      g_strfreev (cols);
   }
   g_strfreev (lines);
   return rows;
}


const gchar *
gimv_ctl_row_state_word (GimvCtlRowState state)
{
   switch (state) {
   case GIMV_CTL_ROW_OK:        return "ok";
   case GIMV_CTL_ROW_SAME:      return "same";
   case GIMV_CTL_ROW_NO_NAME:   return "no-name";
   case GIMV_CTL_ROW_MISSING:   return "missing";
   case GIMV_CTL_ROW_BAD_NAME:  return "bad-name";
   case GIMV_CTL_ROW_OTHER_DIR: return "other-folder";
   case GIMV_CTL_ROW_EXISTS:    return "exists";
   case GIMV_CTL_ROW_TWICE:     return "twice";
   case GIMV_CTL_ROW_ROUND:     return "round";
   default:                     return "?";
   }
}
