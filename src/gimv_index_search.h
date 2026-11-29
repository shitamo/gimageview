/* -*- Mode: C; tab-width: 3; indent-tabs-mode: nil; c-basic-offset: 3 -*- */

/*
 * GImageView
 * Copyright (C) 2026 shitamo
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

/*
 * The search window: images of the index by several tags at once (all of
 * them, and none of those excluded) and a period; the tags of the images
 * found, with their numbers, to narrow it further.  Searches can be kept
 * (bookmarks).
 */

#ifndef __GIMV_INDEX_SEARCH_H__
#define __GIMV_INDEX_SEARCH_H__

#include "gimv_thumb_win.h"

/* the results go to a tab of tw */
void gimv_index_search_open (GimvThumbWin *tw);

/* "f.id IN (...)" (files f) for a key of the search: a tag put by a person
 * or a keyword (and the tags below it), "person/NAME", ",TAG" (of a rule);
 * the parameters (strings) appended to args */
gchar *gimv_index_search_key_sql (const gchar *key, gboolean exclude, GPtrArray *args);

#endif /* __GIMV_INDEX_SEARCH_H__ */
