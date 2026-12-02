// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef EXPLORER_PROBE_API_H_
#define EXPLORER_PROBE_API_H_

#include <stdint.h>

// C ABI between the locally built GTK probe module and Chromium's C++ toolchain.
struct ExplorerProbeFrame {
    uint32_t width;
    uint32_t height;
    uint32_t fourcc;
    uint32_t planes;
    uint64_t modifier;
    int fds[4];
    uint32_t strides[4];
    uint32_t offsets[4];
};

struct ExplorerProbeBounds {
    int x;
    int y;
    int width;
    int height;
    bool cover;
};

struct ExplorerProbeApi {
    uint32_t version;
    bool (*open)(bool native_view);
    void* (*display)();
    void* (*parent_surface)();
    ExplorerProbeBounds (*bounds)();
    void (*parent_redraw)();
    bool (*should_close)();
    bool (*import_frame)(const ExplorerProbeFrame*, void (*release)(void*), void*);
    void (*close)();
};

#endif
