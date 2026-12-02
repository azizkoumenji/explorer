// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe_api.h"

#include <adwaita.h>
#include <gdk/wayland/gdkwayland.h>

#include <algorithm>
#include <cstdio>
#include <fcntl.h>
#include <memory>
#include <unistd.h>

namespace {

GtkWindow* window = nullptr;
GtkWidget* viewport = nullptr;
GtkWidget* notice = nullptr;
bool closing = false;
bool cover = false;
unsigned imported = 0;

bool open_probe(bool native) {
    if (window)
        return true;
    if (!gtk_init_check() || !GDK_IS_WAYLAND_DISPLAY(gdk_display_get_default()))
        return false;
    adw_init();
    window = GTK_WINDOW(adw_window_new());
    gtk_window_set_title(window, native ? "Explorer Native Wayland Probe" : "Explorer DMA-BUF Probe");
    gtk_window_set_default_size(window, 1120, 720);
    auto* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    auto* sidebar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_size_request(sidebar, 275, -1);
    auto* handle = gtk_window_handle_new();
    auto* top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
    auto* title = gtk_label_new(native ? "Native View" : "DMA-BUF Import");
    gtk_widget_add_css_class(title, "heading");
    gtk_widget_set_hexpand(title, true);
    gtk_box_append(GTK_BOX(top), title);
    auto* close = gtk_button_new_from_icon_name("window-close-symbolic");
    gtk_widget_set_tooltip_text(close, "Close Probe");
    gtk_widget_add_css_class(close, "flat");
    g_signal_connect_swapped(close, "clicked", G_CALLBACK(gtk_window_close), window);
    gtk_box_append(GTK_BOX(top), close);
    gtk_window_handle_set_child(GTK_WINDOW_HANDLE(handle), top);
    gtk_box_append(GTK_BOX(sidebar), handle);
    auto* entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Test focus and text input");
    gtk_widget_set_margin_start(entry, 8);
    gtk_widget_set_margin_end(entry, 8);
    gtk_box_append(GTK_BOX(sidebar), entry);
    auto* overlay = gtk_overlay_new();
    gtk_widget_set_hexpand(overlay, true);
    gtk_widget_set_vexpand(overlay, true);
    viewport = native ? gtk_drawing_area_new() : gtk_picture_new();
    gtk_widget_set_hexpand(viewport, true);
    gtk_widget_set_vexpand(viewport, true);
    if (!native)
        gtk_picture_set_content_fit(GTK_PICTURE(viewport), GTK_CONTENT_FIT_FILL);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), viewport);
    notice = gtk_label_new("Explorer controls");
    gtk_widget_add_css_class(notice, "title-1");
    gtk_widget_set_halign(notice, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(notice, GTK_ALIGN_CENTER);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), notice);
    gtk_widget_set_visible(notice, false);
    auto* button = gtk_toggle_button_new_with_label("Cover Web View");
    g_signal_connect(button, "toggled", reinterpret_cast<GCallback>(+[](GtkToggleButton* toggle, gpointer) {
        cover = gtk_toggle_button_get_active(toggle);
        gtk_widget_set_visible(notice, cover);
        if (GTK_IS_PICTURE(viewport))
            gtk_widget_set_opacity(viewport, cover ? 0.0 : 1.0);
    }), nullptr);
    gtk_widget_set_margin_start(button, 8);
    gtk_widget_set_margin_end(button, 8);
    gtk_box_append(GTK_BOX(sidebar), button);
    gtk_box_append(GTK_BOX(row), sidebar);
    gtk_box_append(GTK_BOX(row), overlay);
    adw_window_set_content(ADW_WINDOW(window), row);
    g_signal_connect(window, "close-request", reinterpret_cast<GCallback>(+[](GtkWindow*, gpointer) -> gboolean {
        closing = true;
        return TRUE;
    }), nullptr);
    gtk_window_present(window);
    return true;
}

void* display() {
    return gdk_wayland_display_get_wl_display(gdk_display_get_default());
}

void* parent_surface() {
    if (!window)
        return nullptr;
    auto* surface = gtk_native_get_surface(GTK_NATIVE(window));
    return surface ? gdk_wayland_surface_get_wl_surface(surface) : nullptr;
}

ExplorerProbeBounds bounds() {
    graphene_rect_t rectangle{};
    if (!viewport || !gtk_widget_compute_bounds(viewport, GTK_WIDGET(window), &rectangle) ||
        rectangle.size.width <= 1 || rectangle.size.height <= 1)
        return {275, 0, 845, 720, cover};
    double x = 0, y = 0;
    gtk_native_get_surface_transform(GTK_NATIVE(window), &x, &y);
    return {static_cast<int>(rectangle.origin.x - x),
            static_cast<int>(rectangle.origin.y - y),
            static_cast<int>(rectangle.size.width),
            static_cast<int>(rectangle.size.height), cover};
}

struct Lease {
    int fds[4]{-1, -1, -1, -1};
    void (*release)(void*);
    void* data;

    ~Lease() {
        for (int fd : fds)
            if (fd >= 0)
                close(fd);
    }
};

bool import_frame(const ExplorerProbeFrame* frame, void (*release)(void*), void* data) {
    if (!viewport || !GTK_IS_PICTURE(viewport) || !frame || !release ||
        !frame->planes || frame->planes > 4 || !frame->width || !frame->height ||
        frame->width > 8192 || frame->height > 8192)
        return false;
    auto lease = std::make_unique<Lease>();
    lease->release = release;
    lease->data = data;
    for (uint32_t i = 0; i < frame->planes; ++i) {
        if (frame->fds[i] < 0 || !frame->strides[i])
            return false;
        lease->fds[i] = fcntl(frame->fds[i], F_DUPFD_CLOEXEC, 0);
        if (lease->fds[i] < 0)
            return false;
    }
    auto* builder = gdk_dmabuf_texture_builder_new();
    gdk_dmabuf_texture_builder_set_display(builder, gtk_widget_get_display(viewport));
    gdk_dmabuf_texture_builder_set_width(builder, frame->width);
    gdk_dmabuf_texture_builder_set_height(builder, frame->height);
    gdk_dmabuf_texture_builder_set_fourcc(builder, frame->fourcc);
    gdk_dmabuf_texture_builder_set_modifier(builder, frame->modifier);
    gdk_dmabuf_texture_builder_set_n_planes(builder, frame->planes);
    for (uint32_t i = 0; i < frame->planes; ++i) {
        gdk_dmabuf_texture_builder_set_fd(builder, i, lease->fds[i]);
        gdk_dmabuf_texture_builder_set_stride(builder, i, frame->strides[i]);
        gdk_dmabuf_texture_builder_set_offset(builder, i, frame->offsets[i]);
    }
    GError* error = nullptr;
    auto* texture = gdk_dmabuf_texture_builder_build(builder, +[](gpointer data) {
        auto owned = std::unique_ptr<Lease>(static_cast<Lease*>(data));
        owned->release(owned->data);
    }, lease.get(), &error);
    g_object_unref(builder);
    if (!texture) {
        g_printerr("Explorer DMA-BUF import: %s\n", error ? error->message : "unsupported buffer");
        g_clear_error(&error);
        return false;
    }
    lease.release();
    gtk_picture_set_paintable(GTK_PICTURE(viewport), GDK_PAINTABLE(texture));
    g_object_unref(texture);
    if (++imported == 1 || imported % 60 == 0)
        std::printf("EXPLORER_DMABUF_FRAMES %u\n", imported);
    std::fflush(stdout);
    return true;
}

void close_probe() {
    if (window)
        gtk_window_destroy(window);
    window = nullptr;
    viewport = notice = nullptr;
}

} // namespace

extern "C" __attribute__((visibility("default"))) const ExplorerProbeApi* explorer_probe_api() {
    static const ExplorerProbeApi api{
        1, open_probe, display, parent_surface, bounds,
        [] { if (viewport) gtk_widget_queue_draw(viewport); },
        [] { return closing; },
        import_frame, close_probe,
    };
    return &api;
}
