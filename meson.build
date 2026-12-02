project(
  'explorer', 'cpp',
  version: '0.1.0-dev',
  license: 'GPL-3.0-or-later',
  meson_version: '>=1.3',
  default_options: ['cpp_std=c++20', 'warning_level=2', 'buildtype=debugoptimized'],
)

gtk = dependency('gtk4', version: '>=4.14')
adwaita = dependency('libadwaita-1', version: '>=1.5')
glib = dependency('glib-2.0', version: '>=2.74')
sqlite = dependency('sqlite3', version: '>=3.37')
threads = dependency('threads')

session = static_library(
  'explorer-session', 'src/session.cpp', 'src/store.cpp',
  dependencies: [glib, sqlite, threads],
)
model = declare_dependency(
  include_directories: include_directories('src'),
  link_with: session,
  dependencies: [glib, sqlite, threads],
)

executable(
  'explorer',
  'src/main.cpp', 'src/browser.cpp', 'src/widgets.cpp', 'src/dialogs.cpp', 'src/benchmark.cpp',
  dependencies: [gtk, adwaita, model],
  install: true,
)

shared_module(
  'explorer-wayland-probe', 'engine/gtk_probe.cpp',
  dependencies: [gtk, adwaita],
  install: false,
)

session_test = executable('session-test', 'tests/session.cpp', dependencies: model)
test('session and storage', session_test)

install_data('data/io.github.azizkoumenji.Explorer.desktop',
             install_dir: get_option('datadir') / 'applications')
