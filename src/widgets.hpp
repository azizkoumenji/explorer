// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "browser.hpp"

namespace explorer {

struct RowView {
    Browser* browser;
    GtkListItem* list_item;
    GtkWidget* box;
    GtkWidget* connectors;
    GtkWidget* icon;
    GtkWidget* label;
    GtkWidget* close;
    TreeRow row{};
};

GListModel* create_rows();
void replace_rows(GListModel* model, std::vector<TreeRow> rows);
const std::vector<TreeRow>& contents(GListModel* model);
GtkListItemFactory* row_factory(Browser& browser);
GtkWidget* button(const char* icon, const char* label, std::function<void()> click);
GtkWidget* text_button(const char* label, std::function<void()> click);
GtkWidget* menu_row(const std::string& title, const std::string& subtitle,
                    std::function<void()> click);
GtkWidget* label(const char* text, const char* css = nullptr);
GtkWidget* popover(GtkWidget* child);
GtkWidget* scroll_box(GtkWidget* child, int max_height = 420);
void margins(GtkWidget* widget, int inset);
void follow_system_appearance(GtkApplication* application);
void keep_close_button(GtkWidget* title_bar);
void attach_css(GdkDisplay* display);

} // namespace explorer
