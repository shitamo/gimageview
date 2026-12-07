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
 * $Id: fileutil.c,v 1.19 2004/09/21 08:44:31 makeinu Exp $
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <dirent.h>
#include <unistd.h>
#include <pwd.h>
#include <grp.h>
#include <locale.h>
#include <glib.h>

#include "fileutil.h"

#ifndef FALSE
#  define FALSE   (0)
#endif

#ifndef TRUE
#  define TRUE    (!FALSE)
#endif

#ifndef BUF_SIZE
#  define BUF_SIZE 4096
#endif

#ifndef MAX_PATH_LEN
#  define MAX_PATH_LEN 1024
#endif


/*
 *  file_exists:
 *     @ check whether path is exist.
 *
 *  path   : path to check.
 *  Return : return TRUE if exist, and return FALSE if not exist.
 */
int
file_exists (const char *path)
{
   struct stat st;

   if ((!path) || (!*path))
      return FALSE;
   if (stat(path, &st) < 0)
      return FALSE;
   return TRUE;
}


/*
 *  isfile:
 *     @ check whether path is file.
 *
 *  path   : path to check.
 *  Return : return TRUE if path is file, and return FALSE if not.
 */
int
isfile (const char *path)
{
   struct stat st;

   if ((!path) || (!*path))
      return FALSE;
   if (stat(path, &st) < 0)
      return FALSE;
   if (S_ISREG(st.st_mode))
      return TRUE;
   return FALSE;
}


/*
 *  isdir:
 *     @ check whether path is directory.
 *
 *  path   : path to check.
 *  Return : return TRUE if path is directory, and return FALSE if not.
 */
int
isdir (const char *path)
{
   struct stat st;

   if ((!path) || (!*path))
      return FALSE;
   if (stat(path, &st) < 0)
      return FALSE;
   if (S_ISDIR(st.st_mode))
      return TRUE;
   return FALSE;
}


/*
 *  islink:
 *     @ check whether path is link.
 *
 *  path   : path to check.
 *  Return : return 1 if path is link, and return 0 if not.
 */
int
islink(const char *path)
{
   struct stat st;

   if (lstat(path, &st) < 0)
      return FALSE;
   if (S_ISLNK(st.st_mode))
      return TRUE;
   return FALSE;
}


/*
 *  iswritable:
 *     @ check whether path is writable.
 *
 *  path   : path to check.
 *  Return : return TRUE if path is writable, and return FALSE if not.
 */
int
iswritable (const char *path)
{
   uid_t uid = getuid();
   gid_t gid = getgid();
   struct stat st;

   if (stat(path, &st))
      return FALSE;

   if (!S_ISDIR (st.st_mode))
      return FALSE;

   if(uid == st.st_uid && (st.st_mode & S_IWUSR))
      return TRUE;
   else if (gid == st.st_gid && (st.st_mode & S_IWGRP))
      return TRUE;
   else if (st.st_mode & S_IWOTH)
      return TRUE;

   return FALSE;
}


int
isexecutable (const char *path)
{
   struct stat st;

   if (stat(path, &st))
      return FALSE;

   if (st.st_mode & S_IXUSR
       || st.st_mode & S_IXGRP
       || st.st_mode & S_IXOTH)
   {
      return TRUE;
   }

   return FALSE;
}


/*
 *  Return: negative value if it is not directory.
 *          0 if has no sub directory.
            positive value if has sub directory.
 */
int
has_subdirs (const char *path)
{
   struct stat st;

   if ((!path) || (!*path))
      return -1;
   if (stat(path, &st) < 0)
      return -1;
   if (!S_ISDIR(st.st_mode))
      return -1;

   return st.st_nlink - 2;
}


/*
 *  fileutil_makedir:
 *     @ make one directory.
 *
 *  dir    : directory to make.
 *  Return : return TURE if success, and return FALSE if fail.
 */
int
makedir (const char *dir)
{
   if ((!dir) || (!*dir))
      return FALSE;
   if (!mkdir(dir, S_IRWXU))
      return TRUE;
   return FALSE;
}


/*
 *  mkdirs:
 *     @ make directory recursively. similar to "mkdir -p" shell command.
 *     @ The path string until last "/" character will be intented as directory.
 *
 *  path   : src path.
 *  Return : return TRUE if success, and return FALSE if fail.
 */
int
mkdirs (const char *path)
{
   /* each directory up to the last "/" (any length: it was copied into a
    * buffer of MAX_PATH_LEN, past its end for a longer path) */
   char *ss = g_strdup (path);
   char *p;
   int ok = TRUE;

   for (p = ss; *p && ok; p++) {
      if (p[1] != '/') continue;
      p[1] = '\0';
      if (!file_exists (ss))
         ok = makedir (ss);
      else if (!isdir (ss))
         ok = FALSE;
      p[1] = '/';
   }
   g_free (ss);
   return ok;
}


int
ensure_dir_exists (const char *a_path)
{
   if (!a_path) return FALSE;

   if (!isdir (a_path)) {
      char *path = g_strdup (a_path);
      char *p = path;

      while (*p != '\0') {
         p++;
         if ((*p == '/') || (*p == '\0')) {
            int end = TRUE;

            if (*p != '\0') {
               *p = '\0';
               end = FALSE;
            }

            if (!isdir (path)) {
               if (mkdir (path, 0755) < 0) {
                  g_free (path);
                  return FALSE;
               }
            }
            if (!end) *p = '/';
         }
      }
      g_free (path);
   }

   return TRUE;
}


int
get_file_mtime (const char *path)
{
   struct stat st;

   if (! path || ! *path) return 0; 

   if (stat(path, &st))
      return 0;

   return st.st_mtime;
}


/*
 *  fileutile_size2str:
 *     @ add the thousands separator of the locale (1,234,567 / 1.234.567),
 *       or "," when the locale has none (C, POSIX).
 *  size   :
 *  space  : right aligned in 13 columns
 *  Return : a new string
 */
char *
fileutil_size2str (size_t size, int space)
{
   struct lconv *lc = localeconv ();
   gchar *str;

   if (lc && lc->thousands_sep && *lc->thousands_sep) {
      str = g_strdup_printf ("%'lu", (unsigned long) size);
   } else {
      gchar tmp[32];
      GString *s = g_string_new (NULL);
      gsize len, i;

      g_snprintf (tmp, sizeof (tmp), "%lu", (unsigned long) size);
      len = strlen (tmp);
      for (i = 0; i < len; i++) {
         if (i > 0 && (len - i) % 3 == 0)
            g_string_append_c (s, ',');
         g_string_append_c (s, tmp[i]);
      }
      str = g_string_free (s, FALSE);
   }

   if (space) {
      gchar *spaced = g_strdup_printf ("%13s", str);
      g_free (str);
      return spaced;
   }
   return str;
}


/*
 *  fileutile_time2str:
 *  time   :
 *  Return :
 */
char *
fileutil_time2str (time_t time)
{
   struct tm *jst = localtime (&time);
   char *week[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
   char timestamp[256];

   g_snprintf (timestamp, 256, "%4d/%02d/%02d %s %02d:%02d",
               jst->tm_year+1900, jst->tm_mon+1, jst->tm_mday,
               week[jst->tm_wday], jst->tm_hour, jst->tm_min);

   return g_strdup (timestamp);
}


/* the names of the user and group ids, remembered: the detail view asks
 * for every file, and each getpwuid () reads /etc/passwd again (80,000
 * files took seconds) */
static gchar *
id_name (gboolean group, guint id)
{
   static GMutex lock;
   static GHashTable *names[2];
   gchar *name;

   g_mutex_lock (&lock);
   if (!names[group])
      names[group] = g_hash_table_new_full (g_direct_hash, g_direct_equal,
                                            NULL, g_free);
   name = g_hash_table_lookup (names[group], GUINT_TO_POINTER (id));
   if (!name) {
      if (group) {
         struct group *gr = getgrgid ((gid_t) id);
         name = gr ? g_strdup (gr->gr_name) : g_strdup_printf ("%u", id);
      } else {
         struct passwd *pw = getpwuid ((uid_t) id);
         name = pw ? g_strdup (pw->pw_name) : g_strdup_printf ("%u", id);
      }
      g_hash_table_insert (names[group], GUINT_TO_POINTER (id), name);
   }
   name = g_strdup (name);
   g_mutex_unlock (&lock);

   return name;
}


/*
 *  fileutile_uid2str:
 *  uid    :
 *  Return :
 */
char *
fileutil_uid2str (uid_t uid)
{
   return id_name (FALSE, uid);
}


/*
 *  fileutile_gid2str:
 *  gid    :
 *  Return :
 */
char *
fileutil_gid2str (gid_t gid)
{
   return id_name (TRUE, gid);
}


/*
 *  fileutile_mode2str:
 *  mode   :
 *  Return :
 */
char *
fileutil_mode2str (mode_t mode)
{
   char permission[11] = {"----------"};

   switch (mode & S_IFMT){
   case S_IFREG:
      permission[0] = '-';
      break;
   case S_IFLNK:
      permission[0] = 'l';
      break;
   case S_IFDIR:
      permission[0] = 'd';
      break;
   default:
      permission[0] = '?';
      break;
   }

   if (mode & S_IRUSR)
      permission[1] = 'r';
   if (mode & S_IWUSR)
      permission[2] = 'w';
   if (mode & S_IXUSR)
      permission[3] = 'x';

   if (mode & S_IRGRP)
      permission[4] = 'r';
   if (mode & S_IWGRP)
      permission[5] = 'w';
   if (mode & S_IXGRP)
      permission[6] = 'x';

   if (mode & S_IROTH)
      permission[7] = 'r';
   if (mode & S_IWOTH)
      permission[8] = 'w';
   if (mode & S_IXOTH)
      permission[9] = 'x';

   /* as ls -l: "s" / "t" with the execute bit, "S" / "T" without */
   if (mode & S_ISUID)
      permission[3] = (mode & S_IXUSR) ? 's' : 'S';
   if (mode & S_ISGID)
      permission[6] = (mode & S_IXGRP) ? 's' : 'S';
   if (mode & S_ISVTX)
      permission[9] = (mode & S_IXOTH) ? 't' : 'T';

   permission[10] = 0;

   return g_strdup (permission);
}


/*
 *  fileutil_home2tilde:
 *     @ If path string include HOME DIR, convert it to "~/".
 *     @ The returned string should be freed when no longer needed.
 *
 *  path   : src path.
 *  Return : Short path.
 *           @ If HOME DIR is not included in path string , return src path.
 */
char *
fileutil_home2tilde (const char *path)
{
   const char *home = getenv ("HOME");
   size_t len;

   if (!home || !*home) return g_strdup (path);

   /* (it was written with BUF_SIZE into a buffer of MAX_PATH_LEN) */
   len = strlen (home);
   if (strlen (path) > len
       && !strncmp (path, home, len)
       && path[len] == '/')
   {
      return g_strconcat ("~/", path + len + 1, NULL);
   }

   return g_strdup (path);
}


/*
 *  fileutil_dir_basename:
 *     @ Return directory name (strip parent direcory name).
 *     @ The returned string should be freed when no longer needed.
 *
 *  path   : src path.
 *  Return : Base directory name.
 */
const char *
fileutil_basename (const char *path)
{
   const char *sep;

   g_return_val_if_fail (path, NULL);

   sep = strrchr (path, G_DIR_SEPARATOR);
   return sep ? sep + 1 : path;
}


char *
fileutil_dir_basename (const char *path)
{
   char *basename = NULL;
   char *tmpstr = NULL, *endchr = NULL;
   char *retval;

   if (!path)
      return NULL;

   tmpstr = g_strdup (path);
   endchr = strrchr(tmpstr, '/');

   if (endchr && endchr[1]) {
      basename = endchr + 1;
   } else if (endchr) {
      *endchr = '\0';
      endchr = strrchr(tmpstr, '/');
      if (endchr && endchr[1])
         basename = endchr + 1;
      else if (!endchr)
         basename = tmpstr;
   } else {
      g_free (tmpstr);
      return NULL;
   }

   retval = g_strdup (basename ? basename : "");
   g_free (tmpstr);

   return retval;
}


char *
fileutil_get_extention (const char *filename)
{
   char *ext;

   if (!filename)
      return NULL;

   ext = strrchr(filename, '.');
   /* a dot in a directory name (e.g. "foo.app/bar") is not an extension */
   if (ext && !strchr (ext, '/'))
      ext = ext + 1;
   else
      return NULL;

   if (*ext == '\0')
      return NULL;
   else
      return ext;
}


int
fileutil_extension_is (const char *filename, const char *ext)
{
   int len1, len2;

   if (!filename) return FALSE;
   if (!*filename) return FALSE;
   if (!ext) return FALSE;
   if (!*ext) return FALSE;

   len1 = strlen (filename);
   len2 = strlen (ext);

   if (len1 < len2) return FALSE;

   return !g_ascii_strcasecmp (filename + len1 - len2, ext);
}


int
fileutil_name_compare (const char *a, const char *b, int numeric, int ignore_case)
{
   const unsigned char *p = (const unsigned char *) a;
   const unsigned char *q = (const unsigned char *) b;
   int zeros = 0;          /* "1" before "01": when all else is the same */

   g_return_val_if_fail (a && b, 0);

   while (*p && *q) {
      if (numeric && g_ascii_isdigit (*p) && g_ascii_isdigit (*q)) {
         const unsigned char *p0 = p, *q0 = q, *ps, *qs;
         size_t lp, lq;

         while (*p == '0') p++;
         while (*q == '0') q++;
         ps = p;
         qs = q;
         while (g_ascii_isdigit (*p)) p++;
         while (g_ascii_isdigit (*q)) q++;
         lp = p - ps;
         lq = q - qs;
         if (lp != lq)
            return lp < lq ? -1 : 1;
         if (lp) {
            int c = memcmp (ps, qs, lp);
            if (c) return c < 0 ? -1 : 1;
         }
         if (!zeros && (ps - p0) != (qs - q0))
            zeros = (ps - p0) < (qs - q0) ? -1 : 1;
         continue;
      } else {
         int cp = ignore_case ? g_ascii_tolower (*p) : *p;
         int cq = ignore_case ? g_ascii_tolower (*q) : *q;
         if (cp != cq)
            return cp < cq ? -1 : 1;
         p++;
         q++;
      }
   }
   if (*p || *q)
      return *p ? 1 : -1;
   if (zeros)
      return zeros;
   /* the same but for the case */
   return ignore_case ? strcmp (a, b) : 0;
}


/*
 * In a trash folder (the freedesktop.org trash: the one of the home folder,
 * and $topdir/.Trash-$uid or $topdir/.Trash/$uid of other disks)?
 * Thumbnails of these are not kept: they would stay after the trash is
 * emptied.
 */
static gboolean
all_digits (const gchar *s, gsize len)
{
   gsize i;

   if (len == 0) return FALSE;
   for (i = 0; i < len; i++)
      if (!g_ascii_isdigit (s[i])) return FALSE;
   return TRUE;
}


gboolean
path_is_in_trash (const gchar *path)
{
   gchar *home_trash;
   const gchar *p, *next;
   gsize len;
   gboolean in;

   if (!path || !*path) return FALSE;

   home_trash = g_build_filename (g_get_user_data_dir (), "Trash", NULL);
   len = strlen (home_trash);
   in = !strncmp (path, home_trash, len) && (path[len] == '/' || !path[len]);
   g_free (home_trash);
   if (in) return TRUE;

   for (p = path; *p; p = next) {
      while (*p == '/') p++;
      next = strchr (p, '/');
      if (!next) next = p + strlen (p);
      len = next - p;

      if (len > 7 && !strncmp (p, ".Trash-", 7) && all_digits (p + 7, len - 7))
         return TRUE;
      if (len == 6 && !strncmp (p, ".Trash", 6) && *next == '/') {
         const gchar *q = next + 1, *end = strchr (q, '/');
         if (!end) end = q + strlen (q);
         if (all_digits (q, end - q)) return TRUE;
      }
   }
   return FALSE;
}
