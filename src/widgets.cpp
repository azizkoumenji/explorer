// SPDX-License-Identifier: GPL-3.0-or-later
#include "widgets.hpp"

#include <algorithm>
#include <utility>

namespace explorer {
namespace {

struct ExplorerRow {
    GObject parent;
    TreeRow row;
};
using ExplorerRowClass = GObjectClass;
G_DEFINE_TYPE(ExplorerRow, explorer_row, G_TYPE_OBJECT)
void explorer_row_class_init(ExplorerRowClass*) {}
void explorer_row_init(ExplorerRow*) {}

struct ExplorerRows {
    GObject parent;
    std::vector<TreeRow>* rows;
};
using ExplorerRowsClass = GObjectClass;

void explorer_rows_list_init(GListModelInterface* iface);
G_DEFINE_TYPE_WITH_CODE(ExplorerRows, explorer_rows, G_TYPE_OBJECT,
                        G_IMPLEMENT_INTERFACE(G_TYPE_LIST_MODEL, explorer_rows_list_init))

void explorer_rows_list_init(GListModelInterface* iface) {
    iface->get_item_type = [](GListModel*) { return explorer_row_get_type(); };
    iface->get_n_items = [](GListModel* model) {
        return static_cast<guint>(reinterpret_cast<ExplorerRows*>(model)->rows->size());
    };
    iface->get_item = [](GListModel* model, guint position) -> gpointer {
        auto& rows = *reinterpret_cast<ExplorerRows*>(model)->rows;
        if (position >= rows.size())
            return nullptr;
        auto* item = static_cast<ExplorerRow*>(g_object_new(explorer_row_get_type(), nullptr));
        item->row = rows[position];
        return item;
    };
}

void explorer_rows_class_init(ExplorerRowsClass* klass) {
    klass->finalize = [](GObject* model) {
        delete reinterpret_cast<ExplorerRows*>(model)->rows;
        G_OBJECT_CLASS(explorer_rows_parent_class)->finalize(model);
    };
}

void explorer_rows_init(ExplorerRows* self) {
    self->rows = new std::vector<TreeRow>();
}

void listen(GtkWidget* widget, std::function<void()> fn) {
    using Callback = std::function<void()>;
    auto* callback = new Callback(std::move(fn));
    g_signal_connect_data(widget, "clicked", reinterpret_cast<GCallback>(+[](GtkButton*, gpointer data) {
        // A handler can replace the entire sidebar and destroy its own button.
        auto invoke = *static_cast<Callback*>(data);
        invoke();
    }), callback, +[](gpointer data, GClosure*) { delete static_cast<Callback*>(data); },
    G_CONNECT_DEFAULT);
}

void draw_connectors(GtkDrawingArea* area, cairo_t* cr, int width, int height, gpointer data) {
    const auto& row = *static_cast<TreeRow*>(data);
    auto columns = std::min(row.depth, indent_columns);
    if (!columns)
        return;
    GdkRGBA foreground;
    gtk_widget_get_color(GTK_WIDGET(area), &foreground);
    cairo_set_source_rgba(cr, foreground.red, foreground.green, foreground.blue, 0.26);
    cairo_set_line_width(cr, 1);
    for (unsigned i = 0; i + 1 < columns; ++i) {
        if (!(row.continuing & (1u << i)))
            continue;
        double x = (i + 0.5) * 10 + 0.5;
        cairo_move_to(cr, x, 0);
        cairo_line_to(cr, x, height);
    }
    double x = (columns - 0.5) * 10 + 0.5;
    cairo_move_to(cr, x, 0);
    cairo_line_to(cr, x, height / 2.0);
    cairo_line_to(cr, width, height / 2.0);
    if (!row.last) {
        cairo_move_to(cr, x, height / 2.0);
        cairo_line_to(cr, x, height);
    }
    cairo_stroke(cr);
}

void update_color_scheme(AdwStyleManager* manager, GSettings* gnome_settings) {
    auto scheme = ADW_COLOR_SCHEME_PREFER_LIGHT;
    if (!adw_style_manager_get_system_supports_color_schemes(manager)) {
        // A Distrobox launch can lose the settings portal while retaining GNOME's settings.
        auto* color_scheme = g_settings_get_string(gnome_settings, "color-scheme");
        if (g_strcmp0(color_scheme, "prefer-dark") == 0)
            scheme = ADW_COLOR_SCHEME_FORCE_DARK;
        g_free(color_scheme);
    }
    adw_style_manager_set_color_scheme(manager, scheme);
}

} // namespace

GListModel* create_rows() {
    return G_LIST_MODEL(g_object_new(explorer_rows_get_type(), nullptr));
}

void replace_rows(GListModel* model, std::vector<TreeRow> rows) {
    auto& previous = *reinterpret_cast<ExplorerRows*>(model)->rows;
    auto removed = previous.size();
    previous = std::move(rows);
    g_list_model_items_changed(model, 0, removed, previous.size());
}

const std::vector<TreeRow>& contents(GListModel* model) {
    return *reinterpret_cast<ExplorerRows*>(model)->rows;
}

GtkListItemFactory* row_factory(Browser& browser) {
    auto* factory = gtk_signal_list_item_factory_new();
    g_signal_connect(factory, "setup", reinterpret_cast<GCallback>(+[](GtkSignalListItemFactory*, GtkListItem* item,
                                                       gpointer data) {
        auto* view = new RowView{};
        view->browser = static_cast<Browser*>(data);
        view->list_item = item;
        view->box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_widget_add_css_class(view->box, "explorer-tab");
        view->connectors = gtk_drawing_area_new();
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(view->connectors),
                                       draw_connectors, &view->row, nullptr);
        view->icon = gtk_image_new();
        view->label = label("");
        gtk_widget_set_hexpand(view->label, true);
        gtk_label_set_single_line_mode(GTK_LABEL(view->label), true);
        gtk_label_set_ellipsize(GTK_LABEL(view->label), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(view->label), 32);
        view->close = button("window-close-symbolic", "Close Tab", [view] {
            if (view->row.id)
                view->browser->close_tab(view->row.id);
        });
        gtk_widget_add_css_class(view->close, "tab-action");
        gtk_widget_set_focus_on_click(view->close, false);
        gtk_box_append(GTK_BOX(view->box), view->connectors);
        gtk_box_append(GTK_BOX(view->box), view->icon);
        gtk_box_append(GTK_BOX(view->box), view->label);
        gtk_box_append(GTK_BOX(view->box), view->close);
        gtk_list_item_set_child(item, view->box);
        auto* gesture = gtk_gesture_click_new();
        gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture), GDK_BUTTON_SECONDARY);
        g_signal_connect(gesture, "pressed", reinterpret_cast<GCallback>(+[](GtkGestureClick* click, int,
                                                            double x, double y, gpointer data) {
            auto& row = *static_cast<RowView*>(data);
            if (row.row.id)
                row.browser->item_menu(row.box, row.row.id, x, y);
            gtk_gesture_set_state(GTK_GESTURE(click), GTK_EVENT_SEQUENCE_CLAIMED);
        }), view);
        gtk_widget_add_controller(view->box, GTK_EVENT_CONTROLLER(gesture));
        g_object_set_data(G_OBJECT(item), "explorer-row", view);
        view->browser->track_row(*view);
    }), &browser);
    g_signal_connect(factory, "bind", reinterpret_cast<GCallback>(+[](GtkSignalListItemFactory*, GtkListItem* item) {
        auto& view = *static_cast<RowView*>(g_object_get_data(G_OBJECT(item), "explorer-row"));
        auto* record = static_cast<ExplorerRow*>(gtk_list_item_get_item(item));
        view.browser->bind_row(view, record->row);
    }), nullptr);
    g_signal_connect(factory, "unbind", reinterpret_cast<GCallback>(+[](GtkSignalListItemFactory*, GtkListItem* item) {
        auto* view = static_cast<RowView*>(g_object_get_data(G_OBJECT(item), "explorer-row"));
        view->row = {};
    }), nullptr);
    g_signal_connect(factory, "teardown", reinterpret_cast<GCallback>(+[](GtkSignalListItemFactory*, GtkListItem* item) {
        auto* view = static_cast<RowView*>(g_object_steal_data(G_OBJECT(item), "explorer-row"));
        view->browser->forget_row(*view);
        gtk_list_item_set_child(item, nullptr);
        delete view;
    }), nullptr);
    return factory;
}

GtkWidget* button(const char* icon, const char* caption, std::function<void()> click) {
    auto* widget = gtk_button_new_from_icon_name(icon);
    gtk_widget_add_css_class(widget, "flat");
    gtk_widget_set_tooltip_text(widget, caption);
    gtk_accessible_update_property(GTK_ACCESSIBLE(widget), GTK_ACCESSIBLE_PROPERTY_LABEL,
                                   caption, -1);
    listen(widget, std::move(click));
    return widget;
}

GtkWidget* text_button(const char* title, std::function<void()> click) {
    auto* widget = gtk_button_new_with_label(title);
    listen(widget, std::move(click));
    return widget;
}

GtkWidget* menu_row(const std::string& title, const std::string& subtitle,
                    std::function<void()> click) {
    auto* widget = gtk_button_new();
    gtk_widget_add_css_class(widget, "flat");
    auto* captions = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    auto append = [&](const std::string& value, const char* css) {
        auto* text = label(value.c_str(), css);
        gtk_label_set_ellipsize(GTK_LABEL(text), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(text), 38);
        gtk_box_append(GTK_BOX(captions), text);
    };
    append(title, nullptr);
    if (!subtitle.empty())
        append(subtitle, "dim-label");
    gtk_button_set_child(GTK_BUTTON(widget), captions);
    listen(widget, std::move(click));
    return widget;
}

GtkWidget* label(const char* text, const char* css) {
    auto* widget = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(widget), 0);
    if (css)
        gtk_widget_add_css_class(widget, css);
    return widget;
}

GtkWidget* popover(GtkWidget* child) {
    auto* widget = gtk_popover_new();
    gtk_popover_set_child(GTK_POPOVER(widget), child);
    return widget;
}

GtkWidget* scroll_box(GtkWidget* child, int max_height) {
    auto* scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroll), true);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroll), max_height);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), child);
    return scroll;
}

void margins(GtkWidget* widget, int inset) {
    gtk_widget_set_margin_start(widget, inset);
    gtk_widget_set_margin_end(widget, inset);
    gtk_widget_set_margin_top(widget, inset);
    gtk_widget_set_margin_bottom(widget, inset);
}

void follow_system_appearance(GtkApplication* application) {
    auto* manager = adw_style_manager_get_default();
    adw_style_manager_set_color_scheme(manager, ADW_COLOR_SCHEME_PREFER_LIGHT);

    auto* source = g_settings_schema_source_get_default();
    if (!source)
        return;
    auto* schema = g_settings_schema_source_lookup(source, "org.gnome.desktop.interface", true);
    if (!schema)
        return;
    auto* settings = g_settings_schema_has_key(schema, "color-scheme")
        ? g_settings_new_full(schema, nullptr, nullptr)
        : nullptr;
    g_settings_schema_unref(schema);
    if (!settings)
        return;

    g_object_set_data_full(G_OBJECT(application), "explorer-appearance", settings, g_object_unref);
    g_signal_connect_object(settings, "changed::color-scheme",
        reinterpret_cast<GCallback>(+[](GSettings* settings, const char*, AdwStyleManager* manager) {
            update_color_scheme(manager, settings);
        }), manager, G_CONNECT_DEFAULT);
    g_signal_connect_object(manager, "notify::system-supports-color-schemes",
        reinterpret_cast<GCallback>(+[](AdwStyleManager* manager, GParamSpec*, GSettings* settings) {
            update_color_scheme(manager, settings);
        }), settings, G_CONNECT_DEFAULT);
    update_color_scheme(manager, settings);
}

void keep_close_button(GtkWidget* title_bar) {
    g_object_bind_property_full(gtk_widget_get_settings(title_bar), "gtk-decoration-layout",
        title_bar, "decoration-layout", G_BINDING_SYNC_CREATE,
        +[](GBinding*, const GValue* source, GValue* destination, gpointer) -> gboolean {
            const char* layout = g_value_get_string(source);
            auto* sides = g_strsplit(layout ? layout : "", ":", 2);
            auto* start = g_strsplit(sides[0] ? sides[0] : "", ",", -1);
            bool close_on_start = g_strv_contains(start, "close");
            g_value_set_static_string(destination, close_on_start ? "close:" : ":close");
            g_strfreev(start);
            g_strfreev(sides);
            return TRUE;
        }, nullptr, nullptr, nullptr);
}

void attach_css(GdkDisplay* display) {
    auto* css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, R"CSS(
        .explorer-sidebar { background: @sidebar_bg_color; color: @sidebar_fg_color; }
        .explorer-title { min-height: 34px; }
        .explorer-tab { min-height: 34px; }
        .explorer-tree { background: transparent; }
        .explorer-tree row { padding: 0 5px; border-radius: 6px; }
        .explorer-tree row .tab-action { min-width: 22px; min-height: 24px; padding: 0; opacity: 0; }
        .explorer-tree row:hover .tab-action,
        .explorer-tree row:focus-within .tab-action { opacity: 1; }
        .explorer-tab.active { background: alpha(@accent_bg_color, .17); border-radius: 6px; }
        .explorer-tab.active-branch { color: @accent_color; }
        .explorer-tab .unloaded { opacity: .60; }
        .explorer-pins button { min-width: 25px; padding: 0; }
        .explorer-pin-browser { min-height: 40px; }
        .explorer-pin-space { min-height: 28px; }
        .explorer-view { background: @view_bg_color; }
        .explorer-peek { background: @window_bg_color; border-radius: 12px;
                         border: 1px solid alpha(@window_fg_color, .16);
                         box-shadow: 0 8px 32px alpha(black, .28); }
    )CSS");
    gtk_style_context_add_provider_for_display(display, GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
}

} // namespace explorer
