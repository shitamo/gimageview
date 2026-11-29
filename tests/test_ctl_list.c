/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * Tests of src/gimv_ctl_list.c: the list of new names of "gimv-ctl
 * rename-list" (the path now and the new name by a tab).
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#include <string.h>
#include <glib.h>
#include <glib/gstdio.h>

#include "gimv_ctl_list.h"
#include "gimv_test.h"

static gchar *top;


static void
touch (const gchar *rel)
{
   g_autofree gchar *path = g_build_filename (top, rel, NULL);
   g_autofree gchar *dir = g_path_get_dirname (path);

   g_mkdir_with_parents (dir, 0700);
   g_assert_true (g_file_set_contents (path, "x", 1, NULL));
}


static GimvCtlRow *
row (GPtrArray *rows, guint i)
{
   g_assert_cmpuint (i, <, rows->len);
   return g_ptr_array_index (rows, i);
}


static gchar *
at (const gchar *rel)
{
   return g_build_filename (top, rel, NULL);
}


/* the states found by the line alone; the paths made absolute */
static void
test_parse (void)
{
   const gchar *text =
      "# the path now\tthe new name\tmore\n"
      "\n"
      "_010.jpg\ttrip_010.jpg\tname cut\t2026-11-29\n"
      "trip_003.jpg\ttrip_003.jpg\n"                    /* the same: left */
      "sub/_001.jpg\t\n"                         /* no new name written: left */
      "gone.jpg\tnew.jpg\n"
      "_010.jpg\t..\n"
      "_010.jpg\t../other/x.jpg\n"
      "_010.jpg\tsub2/x.jpg\n"
      "no-tab.jpg\r\n"
      "sub/_001.jpg\tsub/trip_001.jpg\r\n";        /* a path in the same folder */
   g_autoptr (GPtrArray) rows = NULL;
   g_autofree gchar *p10 = at ("_010.jpg"), *n10 = at ("trip_010.jpg");
   g_autofree gchar *p1 = at ("sub/_001.jpg"), *n1 = at ("sub/trip_001.jpg");

   touch ("_010.jpg");
   touch ("trip_003.jpg");
   touch ("sub/_001.jpg");

   rows = gimv_ctl_list_parse (text, top);
   g_assert_cmpuint (rows->len, ==, 9);

   g_assert_cmpint (row (rows, 0)->state, ==, GIMV_CTL_ROW_OK);
   g_assert_cmpuint (row (rows, 0)->line, ==, 3);
   g_assert_cmpstr (row (rows, 0)->path, ==, p10);
   g_assert_cmpstr (row (rows, 0)->new_path, ==, n10);

   g_assert_cmpint (row (rows, 1)->state, ==, GIMV_CTL_ROW_SAME);
   g_assert_cmpint (row (rows, 2)->state, ==, GIMV_CTL_ROW_SAME);
   g_assert_cmpint (row (rows, 3)->state, ==, GIMV_CTL_ROW_MISSING);
   g_assert_cmpint (row (rows, 4)->state, ==, GIMV_CTL_ROW_BAD_NAME);
   g_assert_cmpint (row (rows, 5)->state, ==, GIMV_CTL_ROW_OTHER_DIR);
   g_assert_cmpint (row (rows, 6)->state, ==, GIMV_CTL_ROW_OTHER_DIR);
   g_assert_cmpint (row (rows, 7)->state, ==, GIMV_CTL_ROW_NO_NAME);
   g_assert_cmpuint (row (rows, 7)->line, ==, 10);

   g_assert_cmpint (row (rows, 8)->state, ==, GIMV_CTL_ROW_OK);
   g_assert_cmpstr (row (rows, 8)->path, ==, p1);
   g_assert_cmpstr (row (rows, 8)->new_path, ==, n1);
}


/* one file, as "gimv-ctl rename" gives it */
static void
test_row_new (void)
{
   g_autofree gchar *sub = at ("sub");
   g_autofree gchar *p = at ("sub/_001.jpg"), *n = at ("sub/x_001.jpg");
   GimvCtlRow *r;

   touch ("sub/_001.jpg");
   r = gimv_ctl_row_new ("_001.jpg", "x_001.jpg", sub, 0);
   g_assert_cmpint (r->state, ==, GIMV_CTL_ROW_OK);
   g_assert_cmpstr (r->path, ==, p);
   g_assert_cmpstr (r->new_path, ==, n);
   gimv_ctl_row_free (r);

   r = gimv_ctl_row_new (p, "a/b.jpg", top, 0);
   g_assert_cmpint (r->state, ==, GIMV_CTL_ROW_OTHER_DIR);
   gimv_ctl_row_free (r);

   r = gimv_ctl_row_new (p, "", top, 0);
   g_assert_cmpint (r->state, ==, GIMV_CTL_ROW_SAME);
   gimv_ctl_row_free (r);

   g_assert_cmpstr (gimv_ctl_row_state_word (GIMV_CTL_ROW_EXISTS), ==, "exists");
   g_assert_cmpstr (gimv_ctl_row_state_word (GIMV_CTL_ROW_OTHER_DIR), ==, "other-folder");
}


gint
main (gint argc, gchar *argv[])
{
   gint ret;

   g_test_init (&argc, &argv, NULL);
   top = g_dir_make_tmp ("gimv-test-ctl-XXXXXX", NULL);
   g_assert_nonnull (top);

   g_test_add_func ("/ctl-list/parse", test_parse);
   g_test_add_func ("/ctl-list/row-new", test_row_new);
   ret = g_test_run ();

   gimv_test_rm_rf (top);
   g_free (top);
   return ret;
}
