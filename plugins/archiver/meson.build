# Archives are read with libarchive (the lha/rar/tar/zip plugins of 0.2.27 ran
# the external programs and parsed their output).
if libarchive_dep.found()
  gimv_plugins += shared_module('gimv_libarchive_extarc', 'libarchive-ext.c', 'lha-lh1.c',
    dependencies : common_deps + [libarchive_dep, lhasa_dep],
    c_args : lhasa_dep.found() ? ['-DHAVE_LHASA'] : [],
    install_dir : plugindir / 'archiver',
    kwargs : plugin_kwargs)
endif

# a TIFF file of several pages: its pages as an archive (gdk-pixbuf reads
# only the first page)
if tiff_dep.found()
  gimv_plugins += shared_module('gimv_tiff_pages', 'tiff-pages.c',
    dependencies : common_deps + [tiff_dep],
    install_dir : plugindir / 'archiver',
    kwargs : plugin_kwargs)
endif
