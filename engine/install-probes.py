#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Install the Explorer-specific probe files into the pinned Chromium checkout."""

from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent


def change(tree, relative, replacements):
    path = tree / relative
    text = path.read_text()
    for before, after in replacements:
        if text.count(after) == 1:
            continue
        if text.count(before) != 1:
            raise RuntimeError(f"Unexpected Chromium source in {relative}")
        text = text.replace(before, after, 1)
    path.write_text(text)


def install(tree):
    expected = (HERE / "chromium.commit").read_text().strip()
    actual = subprocess.check_output(["git", "-C", tree, "rev-parse", "HEAD"], text=True).strip()
    if actual != expected:
        raise RuntimeError("Use the Chromium commit pinned in engine/chromium.commit")
    for source, target in {
        "probe_api.h": "base/explorer_probe_api.h",
        "load_probe.h": "base/explorer_load_probe.h",
        "capture_probe.h": "content/shell/browser/explorer_capture_probe.h",
        "capture_probe.cc": "content/shell/browser/explorer_capture_probe.cc",
        "native_probe.h": "ui/ozone/platform/wayland/host/explorer_native_probe.h",
        "native_probe.cc": "ui/ozone/platform/wayland/host/explorer_native_probe.cc",
    }.items():
        destination = tree / target
        destination.write_bytes((HERE / source).read_bytes())

    change(tree, "content/shell/browser/shell_browser_main_parts.cc", [
        (
            '#include "ui/linux/linux_ui.h"',
            '#include "base/explorer_load_probe.h"\n'
            '#include "content/shell/browser/explorer_capture_probe.h"\n'
            '#include "ui/linux/linux_ui.h"',
        ),
        ('return GURL("https://www.google.com/");', 'return GURL("about:blank");'),
        (
            "  Shell::CreateNewWindow(browser_context_.get(), GetStartupURL(), nullptr,\n"
            "                         gfx::Size());",
            "  auto* shell = Shell::CreateNewWindow(browser_context_.get(), GetStartupURL(), nullptr,\n"
            "                                      gfx::Size());\n"
            "#if BUILDFLAG(IS_LINUX)\n"
            "  explorer_probe::StartCapture(shell);\n"
            "#endif",
        ),
        (
            "  ui::LinuxUi::SetInstance(nullptr);",
            "  explorer_probe::StopCaptureProbe();\n"
            "  if (::explorer_probe::Native() && ::explorer_probe::Api())\n"
            "    ::explorer_probe::Api()->close();\n"
            "  ui::LinuxUi::SetInstance(nullptr);",
        ),
    ])
    change(tree, "content/shell/BUILD.gn", [
        (
            '    "//components/performance_manager",',
            '    "//components/performance_manager",\n'
            '    "//components/viz/host",\n'
            '    "//media/capture/mojom:video_capture_buffer",',
        ),
        (
            '  if (is_linux) {\n    deps += [ "//ui/linux:linux_ui_factory" ]',
            '  if (is_linux) {\n'
            '    sources += [ "browser/explorer_capture_probe.cc", "browser/explorer_capture_probe.h" ]\n'
            '    deps += [ "//ui/linux:linux_ui_factory" ]',
        ),
    ])
    change(tree, "ui/ozone/platform/wayland/host/wayland_connection.h", [
        (
            "  wl_display* display() const { return display_.get(); }",
            "  wl_display* display() const {\n"
            "    return explorer_display_ ? explorer_display_.get() : display_.get();\n"
            "  }",
        ),
        (
            "  wl::Object<wl_display> display_;",
            "  wl::Object<wl_display> display_;\n"
            "  raw_ptr<wl_display> explorer_display_;  // Borrowed from GDK.",
        ),
    ])
    change(tree, "ui/ozone/platform/wayland/host/wayland_connection.cc", [
        (
            '#include "ui/ozone/platform/wayland/host/wayland_connection.h"',
            '#include "ui/ozone/platform/wayland/host/wayland_connection.h"\n\n'
            '#include "base/explorer_load_probe.h"',
        ),
        (
            "  display_.reset(wl_display_connect(nullptr));\n  if (!display_) {",
            "  if (explorer_probe::Native()) {\n"
            "    const auto* api = explorer_probe::Api();\n"
            "    if (!api || !api->open(true))\n"
            "      return false;\n"
            "    explorer_display_ = static_cast<wl_display*>(api->display());\n"
            "    use_threaded_polling = false;\n"
            "  } else {\n"
            "    display_.reset(wl_display_connect(nullptr));\n"
            "  }\n"
            "  if (!display()) {",
        ),
    ])
    change(tree, "ui/ozone/platform/wayland/host/wayland_window_factory.cc", [
        (
            '#include "ui/ozone/platform/wayland/host/wayland_bubble.h"',
            '#include "base/explorer_load_probe.h"\n'
            '#include "ui/ozone/platform/wayland/host/explorer_native_probe.h"\n'
            '#include "ui/ozone/platform/wayland/host/wayland_bubble.h"',
        ),
        (
            "  std::unique_ptr<WaylandWindow> window;",
            "  if (properties.type == PlatformWindowType::kWindow && explorer_probe::Native()) {\n"
            "    auto child = std::make_unique<ExplorerNativeProbe>(delegate, connection);\n"
            "    if (!child->Initialize(std::move(properties)))\n"
            "      return nullptr;\n"
            "    return child;\n"
            "  }\n"
            "  std::unique_ptr<WaylandWindow> window;",
        ),
    ])
    change(tree, "ui/ozone/platform/wayland/BUILD.gn", [
        (
            '    "host/wayland_window_factory.cc",',
            '    "host/explorer_native_probe.cc",\n'
            '    "host/explorer_native_probe.h",\n'
            '    "host/wayland_window_factory.cc",',
        ),
    ])


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: install-probes.py CHROMIUM_SRC")
    install(Path(sys.argv[1]))
