/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * The tests of src/gimv_tiff_pages.c: the pages of a TIFF file counted from
 * the chain of its image headers (a TIFF file of several pages is opened as
 * an archive).  The files are made here byte by byte.
 */

#include <string.h>
#include <glib.h>
#include <glib/gstdio.h>

#include "gimv_tiff_pages.h"

static gchar *dir;


static void
put (GByteArray *b, guint64 v, gint bytes, gboolean be)
{
   gint i;
   for (i = 0; i < bytes; i++) {
      guint8 c = be ? (v >> (8 * (bytes - 1 - i))) & 0xff : (v >> (8 * i)) & 0xff;
      g_byte_array_append (b, &c, 1);
   }
}


/* a TIFF file of IFDs of one entry each: 'p' a page (ImageWidth), 'r' a
   reduced image (NewSubfileType 1), 'o' the old SubfileType 2; loop: the
   last IFD points back to the first */
static gchar *
make (const gchar *name, const gchar *ifds, gboolean be, gboolean big, gboolean loop)
{
   GByteArray *b = g_byte_array_new ();
   gsize n = strlen (ifds), i, esize = big ? 20 : 12, osize = big ? 8 : 4, csize = big ? 8 : 2;
   gsize head = big ? 16 : 8, isize = csize + esize + osize;
   gchar *path = g_build_filename (dir, name, NULL);

   g_byte_array_append (b, (const guint8 *) (be ? "MM" : "II"), 2);
   put (b, big ? 43 : 42, 2, be);
   if (big) {
      put (b, 8, 2, be);
      put (b, 0, 2, be);
   }
   put (b, head, osize, be);
   for (i = 0; i < n; i++) {
      guint tag = ifds[i] == 'p' ? 256 : ifds[i] == 'r' ? 254 : 255;
      guint64 next = i + 1 < n ? head + (i + 1) * isize : (loop ? head : 0);

      put (b, 1, csize, be);                        /* one entry */
      put (b, tag, 2, be);
      put (b, ifds[i] == 'r' ? 4 : 3, 2, be);       /* LONG, SHORT */
      put (b, 1, osize, be);                        /* count */
      if (ifds[i] == 'r')
         put (b, 1, 4, be);
      else
         put (b, ifds[i] == 'o' ? 2 : 100, 2, be), put (b, 0, 2, be);
      if (big) put (b, 0, 4, be);
      put (b, next, osize, be);
   }
   g_assert_true (g_file_set_contents (path, (const gchar *) b->data, b->len, NULL));
   g_byte_array_free (b, TRUE);
   return path;
}


static void
check (const gchar *name, const gchar *ifds, gboolean be, gboolean big, gboolean loop,
       guint pages)
{
   gchar *path = make (name, ifds, be, big, loop);

   g_assert_cmpuint (gimv_tiff_pages_count (path, 0), ==, pages);
   g_assert_cmpint (gimv_tiff_pages_many (path), ==, pages >= 2);
   /* all of them counted after many () counted up to 2 (and kept) */
   g_assert_cmpuint (gimv_tiff_pages_number (path), ==, pages >= 2 ? pages : 0);
   g_assert_cmpuint (gimv_tiff_pages_number (path), ==, pages >= 2 ? pages : 0);
   g_unlink (path);
   g_free (path);
}


static void
test_count (void)
{
   check ("one.tif",   "p",     FALSE, FALSE, FALSE, 1);
   check ("three.tif", "ppp",   FALSE, FALSE, FALSE, 3);
   check ("mm.tiff",   "pp",    TRUE,  FALSE, FALSE, 2);
   check ("big.tif",   "ppp",   FALSE, TRUE,  FALSE, 3);
   check ("bigmm.tif", "pp",    TRUE,  TRUE,  FALSE, 2);
   /* a page with its thumbnail: one page */
   check ("thumb.tif", "pr",    FALSE, FALSE, FALSE, 1);
   check ("old.tif",   "po",    TRUE,  FALSE, FALSE, 1);
   check ("two.tif",   "prpr",  FALSE, FALSE, FALSE, 2);
   /* made to loop: gone over once */
   check ("loop.tif",  "p",     FALSE, FALSE, TRUE,  1);
   check ("loop2.tif", "pp",    FALSE, FALSE, TRUE,  2);
}


static void
test_not_tiff (void)
{
   gchar *path = g_build_filename (dir, "png.tif", NULL);

   g_assert_true (g_file_set_contents (path, "\x89PNG\r\n\x1a\n....", 12, NULL));
   g_assert_cmpuint (gimv_tiff_pages_count (path, 0), ==, 0);
   g_assert_false (gimv_tiff_pages_many (path));
   g_assert_cmpuint (gimv_tiff_pages_number (path), ==, 0);
   g_unlink (path);
   g_assert_false (gimv_tiff_pages_many (path));   /* gone */
   g_free (path);

   g_assert_true (gimv_tiff_pages_ext ("/a/b.TIF"));
   g_assert_true (gimv_tiff_pages_ext ("b.tiff"));
   g_assert_false (gimv_tiff_pages_ext ("/a.tif/b.png"));
   g_assert_false (gimv_tiff_pages_ext ("tif"));
}


/* the answer kept follows the file when it changes */
static void
test_changed (void)
{
   gchar *path = make ("c.tif", "p", FALSE, FALSE, FALSE);

   g_assert_false (gimv_tiff_pages_many (path));
   g_free (path);
   path = make ("c.tif", "pppp", FALSE, FALSE, FALSE);   /* another size */
   g_assert_true (gimv_tiff_pages_many (path));
   g_assert_cmpuint (gimv_tiff_pages_number (path), ==, 4);
   g_unlink (path);
   g_free (path);
}


int
main (int argc, char **argv)
{
   gint ret;

   g_test_init (&argc, &argv, NULL);
   dir = g_dir_make_tmp ("gimv-tiff-pages-XXXXXX", NULL);

   g_test_add_func ("/tiff-pages/count", test_count);
   g_test_add_func ("/tiff-pages/not-tiff", test_not_tiff);
   g_test_add_func ("/tiff-pages/changed", test_changed);

   ret = g_test_run ();
   g_rmdir (dir);
   g_free (dir);
   return ret;
}
