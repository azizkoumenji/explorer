# Explorer

Explorer is an open-source browser project for GNOME on Linux. Its C++ shell uses GTK 4 and libadwaita. The left sidebar holds Spaces, Essentials, folders and browser controls. The viewport fills the entire area to its right.

Flatpak is the release packaging target.

See [project status](docs/project-status.md), the [roadmap](docs/roadmap.md), and the [benchmark suite](docs/benchmark-suite.md) for the current milestone and contributor handoff.

The current draft runs the shell with synthetic pages. The pinned Chromium `content_shell` build is used by two separate Wayland experiments. Regular HTTP and HTTPS addresses can be stored and routed from the shell. Rendering those pages in Explorer is still pending.

## Build the shell

Install a C++20 compiler, Meson 1.3+, Ninja, GTK 4.14+, libadwaita 1.5+, and SQLite 3.37+. Use development packages for the libraries. On GNOME OS, the build and tests can run in a Debian Distrobox.

```sh
meson setup build --buildtype=release
meson compile -C build
meson test -C build --print-errorlogs
```

Create an isolated 10,000-tab session and open it. Each invocation of `--seed-fixture` requires a directory without an existing Explorer session.

```sh
fixture=$(mktemp -d)
./build/explorer --seed-fixture 10000 "$fixture"
./build/explorer --state-dir="$fixture"
```

| Action | Shortcut |
| --- | --- |
| Toggle the sidebar | F9 |
| Focus the address field | Ctrl+L |
| Fullscreen | F11 |
| New tab | Ctrl+T |
| Search tabs, Spaces and commands | Ctrl+K |
| Change Space | Ctrl+Alt+Left / Right |
| Close selected tab | Ctrl+W |
| Undo the last tab change | Ctrl+Shift+T |

Use the Spaces menu or a horizontal touchpad swipe over the sidebar. Right-click a tab or folder to organize it. Settings include profile assignment, domain routing, keeping Essentials awake, and sharing Browser Essentials definitions while tracking page state separately by profile. File import previews a local Explorer backup and merges its records into new Spaces and profiles. Export writes a new file.

The default session lives under `$XDG_STATE_HOME/explorer` (usually `~/.local/state/explorer`). The fixture and engine commands below use isolated state.

## Measure the shell

Install Weston and D-Bus tools. The harness starts a headless Wayland compositor and creates disposable sessions with 1,000 and 10,000 synthetic tabs. It measures the sidebar layout, realized rows, frame intervals, activation and Space switching, model search, and PSS and CPU usage during a quiet minute.

```sh
dbus-run-session -- python3 scripts/benchmark.py
```

The harness measures the GTK process and fixture workload. Use the [release gates](docs/release-gates.md) to evaluate the Chromium integration and the installed browser on GNOME Wayland.

## Build the Chromium probes

The checkout uses the exact tag and source commit in [engine/chromium.version](engine/chromium.version) and [engine/chromium.commit](engine/chromium.commit). Chromium's source and dependencies go under the ignored `.engine/` directory. Consult the upstream build instructions for host dependencies and disk requirements. [Chromium Linux build instructions](https://chromium.googlesource.com/chromium/src/+/HEAD/docs/linux/build_instructions.md)

```sh
bash engine/bootstrap.sh
bash engine/build.sh
```

The first engine build can take hours. `EXPLORER_ENGINE_JOBS` sets parallelism and defaults to two jobs. `bash engine/build.sh --generate-only` validates and generates the GN build. Use dedicated checkout directories for revision comparisons.

From a GNOME Wayland session with a compatible GPU and a working Chromium sandbox, run the probes one at a time. The fixture is local and each launch receives a temporary Chromium profile.

```sh
bash engine/run.sh capture
bash engine/run.sh native
```

The capture path imports Chromium compositor buffers into a GTK texture. The native path places a Chromium-owned Wayland surface next to the GTK sidebar. The animated fixture exposes rendering, scaling, scrolling, mouse, focus and text input behavior. Runtime acceptance is pending for both candidates.

To check the GTK part of either probe independently, run `python3 engine/check-gtk-bridge.py native` or `python3 engine/check-gtk-bridge.py capture` from a Wayland session. The capture check uses a real GPU buffer allocated through GBM.

## Contribute

See [CONTRIBUTING.md](CONTRIBUTING.md) for development and review, and [SECURITY.md](SECURITY.md) for private reporting. Explorer code is GPL-3.0-or-later. Chromium and its dependencies retain their respective licenses.
