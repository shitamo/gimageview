# The tests: meson test -C _build
#
# Each test is a GLib test program (TAP output).  The tests of known bugs
# not fixed yet are reported as TODO; GIMV_TEST_KNOWN_BUGS=1 runs them.

test_env = environment()
test_env.set('TZ', 'UTC')
test_env.set('LC_ALL', 'C')
test_env.set('G_TEST_SRCDIR', meson.current_source_dir())
test_env.set('G_TEST_BUILDDIR', meson.current_build_dir())
test_env.set('GIMV_TEST_BUILD_ROOT', meson.project_build_root())
test_env.set('GIMV_TEST_GIMV', gimv_exe.full_path())
# no settings, caches or GIO modules of the user
test_env.set('GIO_USE_VFS', 'local')
test_env.set('GSETTINGS_BACKEND', 'memory')
if sqlite_dep.found()
  test_env.set('GIMV_TEST_INDEXER', gimv_indexer_exe.full_path())
  if opencv_dep.found()
    test_env.set('GIMV_TEST_FACES', gimv_faces_exe.full_path())
  endif
endif

test_kwargs = {
  'env' : test_env,
  'protocol' : 'tap',
  'args' : ['--tap'],
  # some load the plugins of the build tree
  'depends' : gimv_plugins,
}

test_inc = [top_inc, src_inc, index_inc, include_directories('.')]

# src/gimv_ctl_list.c (GLib only)
test('ctl-list',
  executable('test-ctl-list', 'test_ctl_list.c',
    objects : gimv_exe.extract_objects('gimv_ctl_list.c'),
    include_directories : test_inc,
    dependencies : [glib_dep]),
  kwargs : test_kwargs)

# src/fileutil.c (GLib only)
test('fileutil',
  executable('test-fileutil', 'test_fileutil.c',
    objects : gimv_exe.extract_objects('fileutil.c'),
    include_directories : test_inc,
    dependencies : [glib_dep]),
  kwargs : test_kwargs)

# src/charset.c (GLib only): file names not in the charset of the system
test('charset',
  executable('test-charset', 'test_charset.c',
    objects : gimv_exe.extract_objects('charset.c', 'japanese.c'),
    include_directories : test_inc,
    dependencies : [glib_dep]),
  kwargs : test_kwargs)

# src/gimv_books.c (GLib only): where the books were left
test('books',
  executable('test-books', 'test_books.c',
    objects : gimv_exe.extract_objects('gimv_books.c'),
    include_directories : test_inc,
    dependencies : [glib_dep]),
  kwargs : test_kwargs)

# src/gimv_cover.c: the covers of the books (folders, archives)
if libarchive_dep.found()
  test('cover',
    executable('test-cover', 'test_cover.c',
      objects : gimv_exe.extract_objects('gimv_cover.c', 'fileutil.c'),
      include_directories : test_inc,
      dependencies : [glib_dep, libarchive_dep]),
    kwargs : test_kwargs)
endif

# src/gimv_tiff_pages.c (GLib only): the pages of a TIFF file (several
# pages: opened as an archive)
test('tiff-pages',
  executable('test-tiff-pages', 'test_tiff_pages.c',
    objects : gimv_exe.extract_objects('gimv_tiff_pages.c'),
    include_directories : test_inc,
    dependencies : [glib_dep]),
  kwargs : test_kwargs)

# src/gimv_page_layout.c (GLib only): the layouts of pages side by side
test('page-layout',
  executable('test-page-layout', 'test_page_layout.c',
    objects : gimv_exe.extract_objects('gimv_page_layout.c'),
    include_directories : test_inc,
    dependencies : [glib_dep]),
  kwargs : test_kwargs)

# src/gimv_bookmark.c (GLib only)
test('bookmark',
  executable('test-bookmark', 'test_bookmark.c',
    objects : gimv_exe.extract_objects('gimv_bookmark.c'),
    include_directories : test_inc,
    dependencies : [glib_dep]),
  kwargs : test_kwargs)

# src/gimv_orient.c (gdk-pixbuf only)
test('orient',
  executable('test-orient', 'test_orient.c',
    objects : gimv_exe.extract_objects('gimv_orient.c'),
    include_directories : test_inc,
    dependencies : [glib_dep, pixbuf_dep]),
  kwargs : test_kwargs)

# src/gimv_dupl_scan.c, gimv_enlarged.c: the duplicate images (GLib, gdk-pixbuf)
test('dupl',
  executable('test-dupl', 'test_dupl.c',
    objects : gimv_exe.extract_objects('gimv_dupl_scan.c', 'gimv_dupl_classify.c', 'gimv_enlarged.c'),
    include_directories : test_inc,
    dependencies : [glib_dep, gio_dep, pixbuf_dep, m_dep]),
  kwargs : test_kwargs)

# plugins/archiver/lha-lh1.c: the -lh1- method of old LZH archives (GLib only)
test('lha',
  executable('test-lha', 'test_lha.c', '../plugins/archiver/lha-lh1.c',
    c_args : ['-DGIMV_LH1_ENCODER'],
    include_directories : test_inc + [include_directories('../plugins/archiver')],
    dependencies : [glib_dep]),
  kwargs : test_kwargs)

# src/gimv_exif.c (libexif, gexiv2): the EXIF data of every format
if exif_dep.found() and gexiv2_dep.found()
  test('exif',
    executable('test-exif', 'test_exif.c',
      objects : gimv_exe.extract_objects('gimv_exif.c'),
      include_directories : test_inc,
      dependencies : [glib_dep, pixbuf_dep, exif_dep, gexiv2_dep]),
    kwargs : test_kwargs)
endif

# gimv without its main (): for the plugins, which take their symbols
# from the program that loads them
gimv_test_core = static_library('gimv-test-core', gimv_main_source,
  objects : gimv_exe.extract_objects(gimv_sources),
  c_args : ['-Dmain=gimv_test_unused_main'],
  include_directories : [top_inc, src_inc, index_inc],
  dependencies : common_deps + [exif_dep, gexiv2_dep, sqlite_dep, jpeg_dep, libarchive_dep])

core_test_kwargs = {
  'link_whole' : gimv_test_core,
  'export_dynamic' : true,
  'include_directories' : test_inc,
  'dependencies' : common_deps + [exif_dep, gexiv2_dep, sqlite_dep, jpeg_dep, libarchive_dep],
}

test('image-loaders',
  executable('test-image-loaders', 'test_image_loaders.c', 'gimv_test_core.c',
    kwargs : core_test_kwargs),
  kwargs : test_kwargs)

test('file-ops',
  executable('test-file-ops', 'test_file_ops.c', 'gimv_test_core.c',
    kwargs : core_test_kwargs),
  kwargs : test_kwargs)

test('thumbnail-freedesktop',
  executable('test-thumbnail-freedesktop', 'test_thumbnail_freedesktop.c', 'gimv_test_core.c',
    kwargs : core_test_kwargs),
  kwargs : test_kwargs)

if sqlite_dep.found()
  test('index-db',
    executable('test-index-db', 'test_index_db.c',
      objects : gimv_exe.extract_objects(index_db_src),
      include_directories : test_inc,
      dependencies : [glib_dep, sqlite_dep]),
    kwargs : test_kwargs)

  # src/gimv_bookmark_cand.c (GLib and SQLite)
  test('bookmark-cand',
    executable('test-bookmark-cand', 'test_bookmark_cand.c',
      objects : gimv_exe.extract_objects('gimv_bookmark_cand.c'),
      include_directories : test_inc,
      dependencies : [glib_dep, sqlite_dep]),
    kwargs : test_kwargs)

  # src/indexer/gimv_index_keywords.c (GLib only)
  test('keywords',
    executable('test-keywords', 'test_keywords.c',
      objects : gimv_indexer_exe.extract_objects('indexer/gimv_index_keywords.c'),
      include_directories : test_inc,
      dependencies : [glib_dep]),
    kwargs : test_kwargs)

  test('indexer',
    executable('test-indexer', 'test_indexer.c',
      include_directories : test_inc,
      c_args : (exif_dep.found() ? ['-DHAVE_EXIF'] : []) + (gexiv2_dep.found() ? ['-DHAVE_GEXIV2'] : []),
      dependencies : [glib_dep, gio_dep, sqlite_dep, pixbuf_dep, exif_dep]),
    depends : gimv_indexer_exe,
    env : test_env,
    protocol : 'tap',
    args : ['--tap'],
    timeout : 120)

  # gimv-faces with the model files (skipped without them, see the file)
  faces_depends = [gimv_indexer_exe]
  if opencv_dep.found()
    faces_depends += gimv_faces_exe
  endif
  test('faces',
    executable('test-faces', 'test_faces.c',
      include_directories : test_inc,
      dependencies : [glib_dep, gio_dep, sqlite_dep, pixbuf_dep]),
    depends : faces_depends,
    env : test_env,
    protocol : 'tap',
    args : ['--tap'],
    timeout : 180)
endif

# gimv started on a virtual X display (xvfb-run -a): skipped without
# xvfb-run or Xlib
x11_dep = dependency('x11', required : false)
if x11_dep.found()
  startup_exe = executable('test-startup', 'test_startup.c',
    include_directories : test_inc,
    dependencies : [glib_dep, gio_dep, pixbuf_dep, x11_dep])
  xvfb_run = find_program('xvfb-run', required : false)
  test('startup', xvfb_run.found() ? xvfb_run : startup_exe,
    args : xvfb_run.found() ? ['-a', startup_exe.full_path(), '--tap'] : ['--tap'],
    depends : [gimv_exe, startup_exe] + gimv_plugins,
    env : test_env,
    protocol : 'tap',
    timeout : 180)
endif
