#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the GTK probe ABI on Wayland without launching Chromium."""

import argparse
import ctypes as c
import os
from pathlib import Path
import time

Release = c.CFUNCTYPE(None, c.c_void_p)


class Frame(c.Structure):
    _fields_ = [
        ("width", c.c_uint32), ("height", c.c_uint32), ("fourcc", c.c_uint32),
        ("planes", c.c_uint32), ("modifier", c.c_uint64), ("fds", c.c_int * 4),
        ("strides", c.c_uint32 * 4), ("offsets", c.c_uint32 * 4),
    ]


class Bounds(c.Structure):
    _fields_ = [(name, c.c_int) for name in ("x", "y", "width", "height")] + [("cover", c.c_bool)]


class Api(c.Structure):
    _fields_ = [
        ("version", c.c_uint32), ("open", c.CFUNCTYPE(c.c_bool, c.c_bool)),
        ("display", c.CFUNCTYPE(c.c_void_p)), ("parent", c.CFUNCTYPE(c.c_void_p)),
        ("bounds", c.CFUNCTYPE(Bounds)), ("redraw", c.CFUNCTYPE(None)),
        ("should_close", c.CFUNCTYPE(c.c_bool)),
        ("import_frame", c.CFUNCTYPE(c.c_bool, c.POINTER(Frame), Release, c.c_void_p)),
        ("close", c.CFUNCTYPE(None)),
    ]


def function(library, name, result, *arguments):
    symbol = getattr(library, name)
    symbol.restype = result
    symbol.argtypes = arguments
    return symbol


def settle(iterate, ms):
    end = time.monotonic() + ms / 1000
    while time.monotonic() < end:
        while iterate(None, 0):
            pass
        time.sleep(0.01)


def test_dmabuf(api, iterate):
    gbm = c.CDLL("libgbm.so.1")
    create_device = function(gbm, "gbm_create_device", c.c_void_p, c.c_int)
    destroy_device = function(gbm, "gbm_device_destroy", None, c.c_void_p)
    create_buffer = function(gbm, "gbm_bo_create", c.c_void_p, c.c_void_p, *([c.c_uint32] * 4))
    destroy_buffer = function(gbm, "gbm_bo_destroy", None, c.c_void_p)
    get_fd = function(gbm, "gbm_bo_get_fd", c.c_int, c.c_void_p)
    get_stride = function(gbm, "gbm_bo_get_stride", c.c_uint32, c.c_void_p)
    get_modifier = function(gbm, "gbm_bo_get_modifier", c.c_uint64, c.c_void_p)
    released = False

    @Release
    def release(_):
        nonlocal released
        released = True

    # DRM_FORMAT_ARGB8888 with GBM_BO_USE_RENDERING and GBM_BO_USE_LINEAR.
    for path in sorted(Path("/dev/dri").glob("renderD*")):
        try:
            render_fd = os.open(path, os.O_RDWR | os.O_CLOEXEC)
        except OSError:
            continue
        device = create_device(render_fd)
        try:
            if not device:
                continue
            format_code = 0x34325241
            buffer = create_buffer(device, 64, 64, format_code, (1 << 2) | (1 << 4))
            if not buffer:
                continue
            try:
                fd = get_fd(buffer)
                if fd < 0:
                    continue
                try:
                    frame = Frame(64, 64, format_code, 1, get_modifier(buffer),
                                  (fd, -1, -1, -1), (get_stride(buffer), 0, 0, 0), (0, 0, 0, 0))
                    accepted = api.import_frame(c.byref(frame), release, None)
                finally:
                    os.close(fd)
                if not accepted:
                    continue
                settle(iterate, 250)
                api.close()
                settle(iterate, 200)
                if not released:
                    raise RuntimeError("The GTK texture retained its buffer lease after closing.")
                print("GTK imported and released a GBM DMA-BUF.")
                return
            finally:
                destroy_buffer(buffer)
        finally:
            if device:
                destroy_device(device)
            os.close(render_fd)
    raise RuntimeError("No render node provided a DMA-BUF accepted by this Wayland session.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=["native", "capture"])
    parser.add_argument("--module", type=Path, default=Path("build/libexplorer-wayland-probe.so"))
    args = parser.parse_args()
    module = c.CDLL(str(args.module.resolve()))
    api = function(module, "explorer_probe_api", c.POINTER(Api))().contents
    glib = c.CDLL("libglib-2.0.so.0")
    iterate = function(glib, "g_main_context_iteration", c.c_int, c.c_void_p, c.c_int)
    if api.version != 1 or not api.open(args.mode == "native"):
        raise RuntimeError("The GTK probe ABI did not open a Wayland window.")
    try:
        settle(iterate, 200)
        area = api.bounds()
        if not api.display() or not api.parent() or area.width <= 400 or area.height <= 300:
            raise RuntimeError("The GTK probe is missing a Wayland parent or a usable viewport.")
        print(f"GTK {args.mode} host allocated a {area.width}×{area.height} Wayland viewport.")
        if args.mode == "capture":
            test_dmabuf(api, iterate)
    finally:
        api.close()


if __name__ == "__main__":
    main()
