// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
#include "widgets.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace explorer {
namespace {

struct Trial {
    Browser* browser;
    unsigned frame = 0;
    Id first_space;
    Id other_space;
    const char* measure = nullptr;
    std::int64_t sent = 0;
    std::int64_t last_frame = 0;
    bool reported_geometry = false;
};

void timing(const char* event, std::int64_t elapsed) {
    std::printf("EXPLORER_EVENT {\"event\":\"%s\",\"ms\":%.3f}\n", event, elapsed / 1000.0);
    std::fflush(stdout);
}

void verify_menu_width(GtkMenuButton* menu) {
    auto* scroll = gtk_popover_get_child(gtk_menu_button_get_popover(menu));
    auto* viewport = gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(scroll));
    auto* entries = gtk_viewport_get_child(GTK_VIEWPORT(viewport));
    int menu_width = 0;
    int entries_width = 0;
    gtk_widget_measure(scroll, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &menu_width, nullptr, nullptr);
    gtk_widget_measure(entries, GTK_ORIENTATION_HORIZONTAL, -1, nullptr, &entries_width, nullptr, nullptr);
    g_assert_cmpint(entries_width, >, 0);
    g_assert_cmpint(menu_width, >=, entries_width);
}

} // namespace

void Browser::start_benchmark() {
    auto other = model_.data().spaces.upper_bound(model_.active_space());
    if (other == model_.data().spaces.end())
        other = model_.data().spaces.begin();
    auto* trial = new Trial{this, 0, model_.active_space(), other->first};
    gtk_widget_add_tick_callback(GTK_WIDGET(window_), +[](GtkWidget* widget, GdkFrameClock* clock,
                                                          gpointer data) -> gboolean {
        auto& step = *static_cast<Trial*>(data);
        auto& self = *step.browser;
        auto now = g_get_monotonic_time();
        auto frame_time = gdk_frame_clock_get_frame_time(clock);
        if (gtk_widget_get_width(self.viewport_) <= 0)
            return G_SOURCE_CONTINUE;
        if (!step.reported_geometry) {
            graphene_rect_t page{}, sidebar{};
            if (!gtk_widget_compute_bounds(self.viewport_, widget, &page) ||
                !gtk_widget_compute_bounds(self.sidebar_, widget, &sidebar))
                return G_SOURCE_CONTINUE;
            if (page.size.width <= 0)
                return G_SOURCE_CONTINUE;
            // Compare against split allocation, which excludes window-manager shadows.
            auto app_width = gtk_widget_get_width(GTK_WIDGET(self.split_));
            auto app_height = gtk_widget_get_height(GTK_WIDGET(self.split_));
            bool flush = std::abs(sidebar.origin.x + sidebar.size.width - page.origin.x) < 1.1 &&
                         std::abs(page.origin.x + page.size.width - app_width) < 1.1 &&
                         std::abs(page.origin.y) < 1.1 &&
                         std::abs(page.size.height - app_height) < 1.1;
            std::printf("EXPLORER_EVENT {\"event\":\"geometry\",\"flush\":%s,\"realized\":%zu,\"rows\":%zu}\n",
                        flush ? "true" : "false", self.realized_.size(), contents(self.rows_).size());
            timing("ready", now - self.started_);
            step.reported_geometry = true;
        }
        ++step.frame;
        if (step.measure) {
            timing(step.measure, now - step.sent);
            step.measure = nullptr;
        }
        if (step.frame > 10 && step.last_frame)
            timing("frame", frame_time - step.last_frame);
        step.last_frame = frame_time;
        if (step.frame == 225) {
            self.switch_space(step.first_space);
            verify_menu_width(self.main_menu_);
            verify_menu_width(self.space_menu_);
            bool visible = self.model_.data().sidebar_visible;
            self.model_.set_sidebar_visible(false);
            self.apply_sidebar();
            g_assert_false(adw_overlay_split_view_get_show_sidebar(self.split_));
            self.focus_address();
            g_assert_true(adw_overlay_split_view_get_show_sidebar(self.split_));
            g_assert_true(adw_overlay_split_view_get_collapsed(self.split_));
            self.temporary_sidebar_ = false;
            self.model_.set_sidebar_visible(visible);
            self.apply_sidebar();
            self.open_peek("explorer://fixture/article");
            g_assert_nonnull(self.peek_);
            self.close_peek();
            g_assert_null(self.peek_);
            self.persist();
            self.writer_.flush();
            timing("idle", 0);
            return G_SOURCE_REMOVE;
        }
        if (step.frame > 10 && step.frame % 6 == 0) {
            const auto& rows = contents(self.rows_);
            if (!rows.empty()) {
                step.sent = g_get_monotonic_time();
                self.select_regular(step.frame * 31 % rows.size());
                step.measure = "activate";
            }
        } else if (step.frame > 10 && step.frame % 13 == 0) {
            step.sent = g_get_monotonic_time();
            self.switch_space(self.model_.active_space() == step.first_space ? step.other_space : step.first_space);
            step.measure = "space";
        } else if (step.frame % 11 == 0) {
            auto start = g_get_monotonic_time();
            self.model_.search("fixture tab 9999", 50);
            timing("search-model", g_get_monotonic_time() - start);
        } else if (step.frame > 10) {
            auto* adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(self.scroll_));
            double value = gtk_adjustment_get_value(adjustment);
            double end = gtk_adjustment_get_upper(adjustment) - gtk_adjustment_get_page_size(adjustment);
            double next = std::min(value + 40, end);
            gtk_adjustment_set_value(adjustment, next < value ? 0 : next);
        }
        return G_SOURCE_CONTINUE;
    }, trial, +[](gpointer data) { delete static_cast<Trial*>(data); });
}

} // namespace explorer
