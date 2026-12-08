gimv_sources = files(
  'gimv_gtk4_compat.c', 'gimv_list_view.c', 'gimv_object.c', 'gimv_dnd_compat.c',
  'menu.c',
  'gimv_dlist.c', 'gimv_elist.c', 'gimv_marshal.c',
  'gimv_scrolled.c', 'gimv_zalbum.c', 'gimv_zlist.c',
  'argparse.c', 'auto_completion.c', 'charset.c', 'cursors.c',
  'dirview2.c', 'dither.c', 'dnd.c', 'exif_view.c', 'gimv_info_panel.c', 'gimv_exif.c', 'fileload.c', 'fileutil.c',
  'fr-archive.c', 'fr-command.c', 'fr-process.c', 'gfileutil.c',
  'gimv_anim.c', 'gimv_bookmark.c', 'gimv_bookmark_edit.c', 'gimv_wrap_box.c', 'gimv_comment.c', 'gimv_comment_view.c', 'gimv_file_comment.c', 'gimv_names_utf8.c', 'gimv_rename_files.c', 'gimv_page_layout.c', 'gimv_books.c', 'gimv_cover.c', 'gimv_tiff_pages.c', 'gimv_page_layout_dialog.c', 'gimv_media_tags.c', 'gimv_dupl_scan.c', 'gimv_dupl_classify.c', 'gimv_enlarged.c',
  'gimv_dupl_win.c', 'gimv_dupl_compare.c', 'gimv_compare_view.c', 'gimv_ctl.c', 'gimv_ctl_list.c', 'gimv_icon_stock.c', 'gimv_color_scheme.c', 'gimv_image.c', 'gimv_image_info.c',
  'gimv_image_loader.c', 'gimv_image_saver.c', 'gimv_image_view.c',
  'gimv_image_win.c', 'gimv_io.c', 'gimv_io_file.c', 'gimv_io_mem.c',
  'gimv_mime_types.c', 'gimv_nav_win.c', 'gimv_plugin.c', 'gimv_prefs.c',
  'gimv_prefs_ui_utils.c', 'gimv_prefs_win.c', 'gimv_print.c', 'gimv_save_dialog.c', 'gimv_resize_dialog.c', 'gimv_crop.c', 'gimv_join_dialog.c', 'gimv_find_popover.c', 'gimv_shortcuts_win.c', 'gimv_slideshow.c', 'gimv_thumb.c', 'gimv_orient.c',
  'gimv_thumb_async.c', 'gimv_thumb_cache.c', 'gimv_thumb_clean.c', 'gimv_thumb_view.c', 'gimv_thumb_win.c',
  'gtk_prop.c', 'gtkutils.c', 'help.c', 'pixbuf_utils.c',
  'prefs.c', 'text_viewer.c', 'utils.c', 'gimv_xpm.c',
  'image_view_draw.c',
  'japanese.c', 'thumbnail_view_album.c',
  'prefs_ui/prefs_ui_common.c', 'prefs_ui/prefs_ui_etc.c',
  'prefs_ui/prefs_ui_imagewin.c', 'prefs_ui/prefs_ui_movie.c',
  'prefs_ui/prefs_ui_progs.c', 'prefs_ui/prefs_ui_thumbalbum.c',
  'prefs_ui/prefs_ui_thumbwin.c', 'prefs_ui/prefs_ui_plugin.c')

index_inc = include_directories('indexer')
index_db_src = files('indexer/gimv_index_db.c')

if sqlite_dep.found()
  gimv_sources += files('gimv_index.c', 'gimv_index_search.c', 'gimv_index_view.c', 'gimv_index_tags.c', 'gimv_index_notice.c', 'gimv_index_newimg.c', 'gimv_index_missing.c', 'gimv_bookmark_missing.c', 'gimv_bookmark_cand.c', 'gimv_index_faces.c', 'gimv_index_faces_win.c', 'gimv_face_panel.c', 'prefs_ui/prefs_ui_index.c') + index_db_src
  gimv_indexer_exe = executable('gimv-indexer', files('indexer/gimv_indexer.c', 'indexer/gimv_index_keywords.c') + index_db_src,
    include_directories : [top_inc, index_inc],
    dependencies : [glib_dep, sqlite_dep, exif_dep, gexiv2_dep, m_dep],
    install : true,
    install_dir : get_option('libexecdir') / 'gimageview')
  if opencv_dep.found()
    gimv_faces_exe = executable('gimv-faces', files('faces/gimv_faces.cpp'),
      dependencies : [glib_dep, sqlite_dep, opencv_dep],
      cpp_args : ['-O2'],
      install : true,
      install_dir : get_option('libexecdir') / 'gimageview')
  endif
endif

# scripts ask the gimv running (src/gimv_ctl.c) to do things
gimv_ctl_exe = executable('gimv-ctl', files('ctl/gimv_ctl_client.c'),
  include_directories : [top_inc, src_inc],
  dependencies : [glib_dep, gio_dep],
  install : true)

# main () is in gimageview.c: kept apart so that the tests can link the
# objects of gimv without it (see tests/meson.build)
gimv_main_source = files('gimageview.c')

gimv_exe = executable('gimv', gimv_sources + gimv_main_source,
  include_directories : [top_inc, src_inc, index_inc],
  dependencies : common_deps + [exif_dep, gexiv2_dep, sqlite_dep, jpeg_dep, libarchive_dep],
  export_dynamic : true,
  install : true)
