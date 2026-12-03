// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
#include "widgets.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <utility>

namespace explorer {
namespace {

constexpr int visible_page_limit = 12;
constexpr auto fixture_start = "explorer://fixture/start";

GtkWidget* box(GtkOrientation orientation, int spacing = 0) {
    return gtk_box_new(orientation, spacing);
}

void append(GtkWidget* container, GtkWidget* child) {
    gtk_box_append(GTK_BOX(container), child);
}

void clear(GtkWidget* box) {
    while (auto* child = gtk_widget_get_first_child(box))
        gtk_box_remove(GTK_BOX(box), child);
}

GtkWidget* heading(const char* title) {
    auto* result = label(title, "heading");
    gtk_widget_set_hexpand(result, true);
    return result;
}

const char* icon_for(const Item& item) {
    if (item.kind == Kind::folder)
        return item.expanded ? "folder-open-symbolic" : "folder-symbolic";
    if (item.url.ends_with("/inbox"))
        return "mail-unread-symbolic";
    if (item.url.ends_with("/calendar"))
        return "x-office-calendar-symbolic";
    if (item.url.ends_with("/reading"))
        return "view-list-symbolic";
    if (item.url.ends_with("/notes"))
        return "document-edit-symbolic";
    return "web-browser-symbolic";
}

void configure_entry(GtkWidget* entry, const char* description) {
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), description);
    gtk_accessible_update_property(GTK_ACCESSIBLE(entry), GTK_ACCESSIBLE_PROPERTY_LABEL,
                                   description, -1);
    gtk_widget_set_hexpand(entry, true);
}

GtkMenuButton* menu_button(const char* icon, const char* description) {
    auto* menu = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu), icon);
    gtk_widget_set_tooltip_text(menu, description);
    gtk_accessible_update_property(GTK_ACCESSIBLE(menu), GTK_ACCESSIBLE_PROPERTY_LABEL,
                                   description, -1);
    gtk_widget_add_css_class(menu, "flat");
    return GTK_MENU_BUTTON(menu);
}

GtkWidget* sidebar_menu(GtkWidget* entries) {
    auto* scroll = scroll_box(entries);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(scroll), true);
    return popover(scroll);
}

void activate_menu_row(GtkWidget* box, GtkMenuButton* menu, const std::string& name,
                       const std::string& subtitle, std::function<void()> activate) {
    append(box, menu_row(name, subtitle, [menu, fn = std::move(activate)] {
        gtk_menu_button_popdown(menu);
        fn();
    }));
}

const char* page_title(std::string_view url) {
    if (url.ends_with("/start"))
        return "Welcome to Explorer";
    if (url.ends_with("/article"))
        return "Reading in Explorer";
    if (url.ends_with("/inbox"))
        return "Inbox";
    if (url.ends_with("/calendar"))
        return "Calendar";
    if (url.ends_with("/reading"))
        return "Reading List";
    return "Synthetic Page";
}

} // namespace

Browser::Browser(GtkApplication* application, const std::filesystem::path& state_file,
                 Session session, bool benchmark, std::int64_t started)
    : app_(application), model_(std::move(session)), writer_(state_file),
      benchmark_(benchmark), started_(started) {
    for (const auto& [id, space] : model_.data().spaces)
        last_space_by_profile_.try_emplace(space.profile, id);
    connect_actions();
    write_check_ = g_timeout_add_seconds(2, +[](gpointer data) -> gboolean {
        auto& self = *static_cast<Browser*>(data);
        auto error = self.writer_.error();
        if (!error.empty() && error != self.error_)
            self.toast("Session save failed. " + error);
        self.error_ = std::move(error);
        return G_SOURCE_CONTINUE;
    }, this);
}

Browser::~Browser() {
    if (write_check_)
        g_source_remove(write_check_);
    if (scroll_write_)
        g_source_remove(scroll_write_);
    if (window_) {
        dismiss_context();
        close_peek();
        gtk_window_destroy(window_);
    }
    g_clear_object(&rows_);
}

void Browser::connect_actions() {
    action("sidebar", "F9", [this] { present(); toggle_sidebar(); });
    action("focus-address", "<Ctrl>l", [this] { present(); focus_address(); });
    action("fullscreen", "F11", [this] { present(); toggle_fullscreen(); });
    action("new-tab", "<Ctrl>t", [this] { present(); new_tab(); });
    action("search", "<Ctrl>k", [this] { present(); command_palette(); });
    action("settings", "<Ctrl>comma", [this] { present(); settings(); });
    action("back", "<Alt>Left", [this] { if (window_) traverse(-1); });
    action("forward", "<Alt>Right", [this] { if (window_) traverse(1); });
    action("reload", "<Ctrl>r", [this] { if (window_) refresh_page(); });
    action("close-tab", "<Ctrl>w", [this] { if (window_) close_tab(model_.space().selected); });
    action("undo-close", "<Ctrl><Shift>t", [this] {
        present();
        if (model_.undo()) {
            repaint();
            persist();
        }
    });
    action("previous-space", "<Ctrl><Alt>Left", [this] { present(); adjacent_space(-1); });
    action("next-space", "<Ctrl><Alt>Right", [this] { present(); adjacent_space(1); });
    action("next-tab", "<Ctrl>Tab", [this] {
        present();
        const auto& rows = contents(rows_);
        auto current = std::ranges::find(rows, model_.space().selected, &TreeRow::id);
        if (!rows.empty())
            select_regular((static_cast<std::size_t>(std::distance(rows.begin(), current)) + 1) %
                           rows.size());
    });
    for (int i = 1; i <= 9; ++i) {
        auto name = "tab-" + std::to_string(i);
        auto shortcut = "<Alt>" + std::to_string(i);
        action(name.c_str(), shortcut.c_str(), [this, i] { present(); select_regular(i - 1); });
    }
}

void Browser::action(const char* name, const char* accelerator, Command command) {
    auto* installed = g_simple_action_new(name, nullptr);
    auto* handler = new Command(std::move(command));
    g_signal_connect_data(installed, "activate", reinterpret_cast<GCallback>(+[](GSimpleAction*, GVariant*,
                                                               gpointer data) {
        (*static_cast<Command*>(data))();
    }), handler, +[](gpointer data, GClosure*) { delete static_cast<Command*>(data); },
    G_CONNECT_DEFAULT);
    g_action_map_add_action(G_ACTION_MAP(app_), G_ACTION(installed));
    auto detailed = std::string("app.") + name;
    const char* accelerators[] = {accelerator, nullptr};
    gtk_application_set_accels_for_action(app_, detailed.c_str(), accelerators);
    g_object_unref(installed);
}

void Browser::present() {
    if (!window_)
        build_window();
    // Repeated shortcut invocations do not need another compositor activation.
    if (!gtk_widget_get_mapped(GTK_WIDGET(window_)) || !gtk_window_is_active(window_))
        gtk_window_present(window_);
}

void Browser::build_window() {
    attach_css(gdk_display_get_default());
    window_ = GTK_WINDOW(adw_application_window_new(app_));
    gtk_window_set_title(window_, "Explorer");
    gtk_window_set_default_size(window_, 1240, 800);
    gtk_widget_set_size_request(GTK_WIDGET(window_), 420, 400);
    g_signal_connect(window_, "close-request", reinterpret_cast<GCallback>(+[](GtkWindow*, gpointer data) -> gboolean {
        auto& self = *static_cast<Browser*>(data);
        self.dismiss_context();
        self.close_peek();
        self.save_scroll();
        self.persist();
        self.window_ = nullptr;
        g_clear_object(&self.rows_);
        return GDK_EVENT_PROPAGATE;
    }), this);
    auto* keys = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    g_signal_connect(keys, "key-pressed", reinterpret_cast<GCallback>(+[](GtkEventControllerKey*, guint key,
                                                        guint, GdkModifierType, gpointer data) -> gboolean {
        auto& self = *static_cast<Browser*>(data);
        if (key != GDK_KEY_Escape)
            return GDK_EVENT_PROPAGATE;
        if (self.peek_) {
            self.close_peek();
            return GDK_EVENT_STOP;
        }
        if (self.temporary_sidebar_) {
            self.temporary_sidebar_ = false;
            self.apply_sidebar();
            return GDK_EVENT_STOP;
        }
        return GDK_EVENT_PROPAGATE;
    }), this);
    gtk_widget_add_controller(GTK_WIDGET(window_), GTK_EVENT_CONTROLLER(keys));

    split_ = ADW_OVERLAY_SPLIT_VIEW(adw_overlay_split_view_new());
    adw_overlay_split_view_set_sidebar_position(split_, GTK_PACK_START);
    adw_overlay_split_view_set_min_sidebar_width(split_, 288);
    adw_overlay_split_view_set_max_sidebar_width(split_, 344);
    adw_overlay_split_view_set_sidebar_width_fraction(split_, .25);
    adw_overlay_split_view_set_enable_show_gesture(split_, false);
    adw_overlay_split_view_set_enable_hide_gesture(split_, false);
    sidebar_ = build_sidebar();
    viewport_ = build_viewport();
    adw_overlay_split_view_set_sidebar(split_, sidebar_);
    adw_overlay_split_view_set_content(split_, viewport_);
    toasts_ = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
    adw_toast_overlay_set_child(toasts_, GTK_WIDGET(split_));
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(window_), GTK_WIDGET(toasts_));
    bulk_ = false;
    fullscreen_ = false;
    temporary_sidebar_ = false;
    restore_scroll_ = model_.space().scroll;
    repaint();
    apply_sidebar();
    if (model_.data().keep_essentials) {
        gtk_widget_add_tick_callback(GTK_WIDGET(window_), +[](GtkWidget*, GdkFrameClock*,
                                                              gpointer data) -> gboolean {
            auto& self = *static_cast<Browser*>(data);
            self.warm_essentials();
            return G_SOURCE_REMOVE;
        }, this, nullptr);
    }
    if (benchmark_)
        start_benchmark();
}

GtkWidget* Browser::build_sidebar() {
    auto* bar = box(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(bar, "explorer-sidebar");
    auto* handle = gtk_window_handle_new();
    auto* header = box(GTK_ORIENTATION_HORIZONTAL, 5);
    margins(header, 6);
    gtk_widget_add_css_class(header, "explorer-title");
    gtk_window_handle_set_child(GTK_WINDOW_HANDLE(handle), header);
    auto* start_controls = gtk_window_controls_new(GTK_PACK_START);
    keep_close_button(start_controls);
    append(header, start_controls);
    append(header, button("sidebar-show-symbolic", "Hide Sidebar (F9)", [this] { toggle_sidebar(); }));
    space_menu_ = menu_button("pan-down-symbolic", "Spaces");
    auto* space_caption = box(GTK_ORIENTATION_HORIZONTAL, 5);
    space_label_ = label("", "heading");
    gtk_label_set_ellipsize(GTK_LABEL(space_label_), PANGO_ELLIPSIZE_END);
    gtk_label_set_max_width_chars(GTK_LABEL(space_label_), 20);
    append(space_caption, space_label_);
    append(space_caption, gtk_image_new_from_icon_name("pan-down-symbolic"));
    gtk_menu_button_set_child(space_menu_, space_caption);
    append(header, GTK_WIDGET(space_menu_));
    auto* drag_area = box(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_hexpand(drag_area, true);
    append(header, drag_area);
    main_menu_ = menu_button("open-menu-symbolic", "Main Menu");
    auto* commands = box(GTK_ORIENTATION_VERTICAL, 1);
    activate_menu_row(commands, main_menu_, "New Tab", "Ctrl+T", [this] { new_tab(); });
    activate_menu_row(commands, main_menu_, "Search Tabs", "Ctrl+K", [this] { command_palette(); });
    activate_menu_row(commands, main_menu_, "New Folder", "", [this] {
        prompt("New Folder", "Folder name", {}, [this](std::string name) {
            model_.add_folder(model_.active_space(), std::move(name));
            repaint();
            persist();
        });
    });
    activate_menu_row(commands, main_menu_, "Select Tabs", "", [this] { set_bulk(!bulk_); });
    activate_menu_row(commands, main_menu_, "Undo Tab Change", "Ctrl+Shift+T", [this] {
        if (model_.undo()) {
            repaint();
            persist();
        }
    });
    activate_menu_row(commands, main_menu_, "Archive", "", [this] { show_items("Archive", Kind::tab, true); });
    activate_menu_row(commands, main_menu_, "Bookmarks", "", [this] { show_items("Bookmarks", Kind::bookmark, false); });
    activate_menu_row(commands, main_menu_, "Tab Resources", "", [this] { resources(); });
    activate_menu_row(commands, main_menu_, "Export Session", "", [this] { pick_session_file(false); });
    activate_menu_row(commands, main_menu_, "Import Session", "", [this] { pick_session_file(true); });
    activate_menu_row(commands, main_menu_, "Settings", "", [this] { settings(); });
    gtk_menu_button_set_popover(main_menu_, sidebar_menu(commands));
    append(header, GTK_WIDGET(main_menu_));
    gtk_widget_set_direction(header, GTK_TEXT_DIR_LTR);
    auto* end_controls = gtk_window_controls_new(GTK_PACK_END);
    keep_close_button(end_controls);
    append(header, end_controls);
    append(bar, handle);

    auto* toolbar = box(GTK_ORIENTATION_VERTICAL, 6);
    margins(toolbar, 8);
    auto* navigation = box(GTK_ORIENTATION_HORIZONTAL, 2);
    back_ = button("go-previous-symbolic", "Back (Alt+Left)", [this] { traverse(-1); });
    forward_ = button("go-next-symbolic", "Forward (Alt+Right)", [this] { traverse(1); });
    append(navigation, back_);
    append(navigation, forward_);
    append(navigation, button("view-refresh-symbolic", "Reload (Ctrl+R)", [this] { refresh_page(); }));
    auto* spacer = box(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_set_hexpand(spacer, true);
    append(navigation, spacer);
    append(navigation, button("system-search-symbolic", "Search Tabs (Ctrl+K)", [this] { command_palette(); }));
    append(navigation, button("tab-new-symbolic", "New Tab (Ctrl+T)", [this] { new_tab(); }));
    append(toolbar, navigation);
    auto* address_bar = box(GTK_ORIENTATION_HORIZONTAL, 3);
    site_ = GTK_WIDGET(menu_button("dialog-information-symbolic", "Site Information"));
    append(address_bar, site_);
    address_ = gtk_entry_new();
    configure_entry(address_, "Search or enter address");
    g_signal_connect(address_, "activate", reinterpret_cast<GCallback>(+[](GtkEntry* entry, gpointer data) {
        auto& self = *static_cast<Browser*>(data);
        auto input = gtk_editable_get_text(GTK_EDITABLE(entry));
        auto url = address_url(input, self.model_.data().search_url);
        if (url.empty()) {
            self.toast("Enter an HTTP or HTTPS address or a search term.");
            return;
        }
        self.navigate(url, self.new_address_);
    }), this);
    append(address_bar, address_);
    append(toolbar, address_bar);
    append(bar, toolbar);

    auto* pinned = box(GTK_ORIENTATION_VERTICAL, 7);
    gtk_widget_set_margin_start(pinned, 8);
    gtk_widget_set_margin_end(pinned, 8);
    gtk_widget_set_margin_bottom(pinned, 8);
    browser_pins_ = box(GTK_ORIENTATION_VERTICAL, 3);
    space_pins_ = box(GTK_ORIENTATION_VERTICAL, 3);
    append(pinned, browser_pins_);
    append(pinned, space_pins_);
    append(bar, pinned);
    gtk_widget_add_css_class(pinned, "explorer-pins");
    append(bar, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    bulk_bar_ = box(GTK_ORIENTATION_HORIZONTAL, 2);
    margins(bulk_bar_, 5);
    append(bulk_bar_, button("go-jump-symbolic", "Move Selected", [this] {
        choose_destination(selection(), false);
    }));
    append(bulk_bar_, button("edit-copy-symbolic", "Copy Selected", [this] {
        choose_destination(selection(), true);
    }));
    append(bulk_bar_, button("package-x-generic-symbolic", "Archive Selected Tabs", [this] {
        model_.archive(selection());
        repaint();
        persist();
    }));
    append(bulk_bar_, button("edit-clear-all-symbolic", "Close Selected", [this] {
        model_.remove(selection());
        repaint();
        persist();
    }));
    append(bulk_bar_, button("object-select-symbolic", "Done Selecting", [this] { set_bulk(false); }));
    append(bar, bulk_bar_);
    gtk_widget_set_visible(bulk_bar_, false);

    rows_ = create_rows();
    list_ = GTK_LIST_VIEW(gtk_list_view_new(GTK_SELECTION_MODEL(gtk_no_selection_new(
        G_LIST_MODEL(g_object_ref(rows_)))), row_factory(*this)));
    gtk_widget_add_css_class(GTK_WIDGET(list_), "explorer-tree");
    gtk_list_view_set_single_click_activate(list_, true);
    gtk_accessible_update_property(GTK_ACCESSIBLE(list_), GTK_ACCESSIBLE_PROPERTY_LABEL,
                                   "Tabs and folders", -1);
    g_signal_connect(list_, "activate", reinterpret_cast<GCallback>(+[](GtkListView*, guint position, gpointer data) {
        auto& self = *static_cast<Browser*>(data);
        if (self.bulk_ || position >= contents(self.rows_).size())
            return;
        auto id = contents(self.rows_)[position].id;
        const auto* item = self.model_.item(id);
        if (item->kind == Kind::folder) {
            self.save_scroll();
            self.model_.toggle_folder(id);
            self.refresh_rows();
            self.persist();
        } else {
            self.show_tab(id);
        }
    }), this);
    scroll_ = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll_), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll_), GTK_WIDGET(list_));
    auto* adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll_));
    g_signal_connect(adjustment, "value-changed", reinterpret_cast<GCallback>(+[](GtkAdjustment*, gpointer data) {
        auto& self = *static_cast<Browser*>(data);
        if (!self.window_ || self.setting_scroll_ || self.restore_scroll_)
            return;
        self.save_scroll();
        self.schedule_persist();
    }), this);
    auto* empty = adw_status_page_new();
    adw_status_page_set_icon_name(ADW_STATUS_PAGE(empty), "tab-new-symbolic");
    adw_status_page_set_title(ADW_STATUS_PAGE(empty), "No Tabs");
    adw_status_page_set_child(ADW_STATUS_PAGE(empty), text_button("New Tab", [this] { new_tab(); }));
    gtk_widget_add_css_class(empty, "compact");
    tree_stack_ = gtk_stack_new();
    gtk_stack_add_named(GTK_STACK(tree_stack_), scroll_, "tabs");
    gtk_stack_add_named(GTK_STACK(tree_stack_), empty, "empty");
    gtk_widget_set_vexpand(tree_stack_, true);
    append(bar, tree_stack_);

    auto* swipe = gtk_event_controller_scroll_new(GTK_EVENT_CONTROLLER_SCROLL_BOTH_AXES);
    g_signal_connect(swipe, "scroll-begin", reinterpret_cast<GCallback>(+[](GtkEventControllerScroll*, gpointer data) {
        auto& self = *static_cast<Browser*>(data);
        self.swipe_x_ = self.swipe_y_ = 0;
        self.recent_input_ = 0;
    }), this);
    g_signal_connect(swipe, "scroll", reinterpret_cast<GCallback>(+[](GtkEventControllerScroll* controller,
                                                    double dx, double dy, gpointer data) -> gboolean {
        auto& self = *static_cast<Browser*>(data);
        auto* event = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(controller));
        if (!event || gdk_scroll_event_get_direction(event) != GDK_SCROLL_SMOOTH ||
            std::abs(dx) <= std::abs(dy) * 1.5) {
            self.swipe_y_ += std::abs(dy);
            return GDK_EVENT_PROPAGATE;
        }
        self.swipe_x_ += dx;
        if (!self.recent_input_ && std::abs(self.swipe_x_) > std::max(3.0, self.swipe_y_ * 2)) {
            self.recent_input_ = self.swipe_x_ > 0 ? 1 : -1;
            self.adjacent_space(self.recent_input_);
        }
        return GDK_EVENT_STOP;
    }), this);
    gtk_event_controller_set_propagation_phase(swipe, GTK_PHASE_CAPTURE);
    gtk_widget_add_controller(bar, GTK_EVENT_CONTROLLER(swipe));
    return bar;
}

GtkWidget* Browser::build_viewport() {
    auto* overlay = gtk_overlay_new();
    gtk_widget_add_css_class(overlay, "explorer-view");
    gtk_widget_set_halign(overlay, GTK_ALIGN_FILL);
    gtk_widget_set_valign(overlay, GTK_ALIGN_FILL);
    body_ = box(GTK_ORIENTATION_VERTICAL);
    gtk_widget_set_hexpand(body_, true);
    gtk_widget_set_vexpand(body_, true);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), body_);
    reveal_ = button("sidebar-show-symbolic", "Show Sidebar (F9)", [this] {
        if (fullscreen_) {
            fullscreen_ = false;
            gtk_window_unfullscreen(window_);
        }
        model_.set_sidebar_visible(true);
        temporary_sidebar_ = false;
        apply_sidebar();
        persist();
    });
    gtk_widget_remove_css_class(reveal_, "flat");
    gtk_widget_add_css_class(reveal_, "osd");
    gtk_widget_set_halign(reveal_, GTK_ALIGN_START);
    gtk_widget_set_valign(reveal_, GTK_ALIGN_START);
    margins(reveal_, 8);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), reveal_);
    gtk_widget_set_visible(reveal_, false);
    auto* motion = gtk_event_controller_motion_new();
    g_signal_connect(motion, "motion", reinterpret_cast<GCallback>(+[](GtkEventControllerMotion*, double x,
                                                     double y, gpointer data) {
        auto& self = *static_cast<Browser*>(data);
        if (!adw_overlay_split_view_get_show_sidebar(self.split_))
            gtk_widget_set_visible(self.reveal_, x < 42 && y < 64);
    }), this);
    g_signal_connect(motion, "leave", reinterpret_cast<GCallback>(+[](GtkEventControllerMotion*, gpointer data) {
        auto& self = *static_cast<Browser*>(data);
        gtk_widget_set_visible(self.reveal_, false);
    }), this);
    gtk_widget_add_controller(overlay, GTK_EVENT_CONTROLLER(motion));
    return overlay;
}

void Browser::apply_sidebar() {
    if (!window_)
        return;
    bool docked = model_.data().sidebar_visible && !fullscreen_;
    adw_overlay_split_view_set_collapsed(split_, !docked);
    adw_overlay_split_view_set_show_sidebar(split_, docked || temporary_sidebar_);
    gtk_widget_set_visible(reveal_, false);
}

void Browser::toggle_sidebar() {
    if (temporary_sidebar_) {
        temporary_sidebar_ = false;
    } else if (fullscreen_) {
        temporary_sidebar_ = true;
    } else {
        model_.set_sidebar_visible(!model_.data().sidebar_visible);
    }
    apply_sidebar();
    persist();
}

void Browser::focus_address() {
    if (!adw_overlay_split_view_get_show_sidebar(split_)) {
        temporary_sidebar_ = true;
        apply_sidebar();
    }
    gtk_widget_grab_focus(address_);
    gtk_editable_select_region(GTK_EDITABLE(address_), 0, -1);
}

void Browser::toggle_fullscreen() {
    temporary_sidebar_ = false;
    fullscreen_ = !fullscreen_;
    if (fullscreen_)
        gtk_window_fullscreen(window_);
    else
        gtk_window_unfullscreen(window_);
    apply_sidebar();
}

void Browser::toast(const std::string& message) const {
    if (window_)
        adw_toast_overlay_add_toast(toasts_, adw_toast_new(message.c_str()));
    else
        g_printerr("Explorer: %s\n", message.c_str());
}

void Browser::persist() {
    if (scroll_write_) {
        g_source_remove(scroll_write_);
        scroll_write_ = 0;
    }
    writer_.queue(model_.data());
}

void Browser::schedule_persist() {
    if (scroll_write_)
        return;
    scroll_write_ = g_timeout_add(200, +[](gpointer data) -> gboolean {
        auto& self = *static_cast<Browser*>(data);
        self.scroll_write_ = 0;
        self.persist();
        return G_SOURCE_REMOVE;
    }, this);
}

void Browser::save_scroll() {
    if (window_ && !restore_scroll_)
        model_.set_scroll(gtk_adjustment_get_value(
            gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll_))));
}

void Browser::repaint(bool tree, bool grids) {
    if (!window_)
        return;
    if (tree)
        refresh_rows();
    if (grids)
        refresh_pins();
    refresh_space_menu();
    refresh_page();
}

void Browser::refresh_rows() {
    dismiss_context();
    setting_scroll_ = true;
    auto tree = model_.tree();
    gtk_stack_set_visible_child_name(GTK_STACK(tree_stack_), tree.empty() ? "empty" : "tabs");
    replace_rows(rows_, std::move(tree));
    setting_scroll_ = false;
    if (restore_scroll_) {
        gtk_widget_add_tick_callback(scroll_, +[](GtkWidget* widget, GdkFrameClock*, gpointer data) -> gboolean {
            auto& self = *static_cast<Browser*>(data);
            if (self.restore_scroll_) {
                auto* adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(widget));
                self.setting_scroll_ = true;
                gtk_adjustment_set_value(adjustment, *self.restore_scroll_);
                self.setting_scroll_ = false;
                self.restore_scroll_.reset();
            }
            return G_SOURCE_REMOVE;
        }, this, nullptr);
        if (contents(rows_).empty())
            restore_scroll_.reset();
    }
}

void Browser::track_row(RowView& row) {
    realized_.push_back(&row);
}

void Browser::forget_row(RowView& row) {
    std::erase(realized_, &row);
}

void Browser::bind_row(RowView& view, const TreeRow& row) {
    view.row = row;
    const auto* entry = model_.item(row.id);
    if (!entry)
        return;
    gtk_label_set_text(GTK_LABEL(view.label), entry->title.c_str());
    gtk_image_set_from_icon_name(GTK_IMAGE(view.icon), icon_for(*entry));
    gtk_widget_set_tooltip_text(view.box, entry->title.c_str());
    gtk_list_item_set_accessible_label(view.list_item, entry->title.c_str());
    gtk_widget_set_visible(view.close, entry->kind == Kind::tab && !bulk_);
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(view.connectors),
                                       std::min(row.depth, indent_columns) * 10);
    gtk_widget_queue_draw(view.connectors);
    update_row_status(view);
}

void Browser::update_row_status(RowView& view) {
    const auto* entry = model_.item(view.row.id);
    if (!entry)
        return;
    auto style = [](GtkWidget* widget, const char* css, bool show) {
        if (show)
            gtk_widget_add_css_class(widget, css);
        else
            gtk_widget_remove_css_class(widget, css);
    };
    style(view.box, "active", entry->id == model_.space().selected);
    style(view.box, "active-branch", view.row.contains_active && !entry->expanded);
    if (entry->kind == Kind::tab && !pages_.contains({model_.space().profile, entry->id}))
        gtk_widget_add_css_class(view.icon, "unloaded");
    else
        gtk_widget_remove_css_class(view.icon, "unloaded");
}

void Browser::refresh_pins() {
    dismiss_context();
    pin_buttons_.clear();
    for (Kind kind : {Kind::browser_pin, Kind::space_pin}) {
        auto* container = kind == Kind::browser_pin ? browser_pins_ : space_pins_;
        bool browser = kind == Kind::browser_pin;
        clear(container);
        append(container, heading(browser ? "Browser Essentials" : "Space Essentials"));
        auto pins = model_.pins(kind);
        if (pins.empty())
            continue;
        auto* grid = gtk_grid_new();
        gtk_grid_set_column_spacing(GTK_GRID(grid), 4);
        gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
        gtk_grid_set_column_homogeneous(GTK_GRID(grid), true);
        const std::size_t columns = browser ? 5 : 7;
        const auto max_visible = 2 * columns;
        const auto visible = pins.size() > max_visible ? max_visible - 1 : pins.size();
        for (std::size_t i = 0; i < visible; ++i) {
            auto id = pins[i];
            const auto& item = *model_.item(id);
            auto* pin = button(icon_for(item), item.title.c_str(), [this, id] { show_tab(id); });
            auto* image = gtk_button_get_child(GTK_BUTTON(pin));
            if (GTK_IS_IMAGE(image))
                gtk_image_set_pixel_size(GTK_IMAGE(image), browser ? 20 : 15);
            gtk_widget_add_css_class(pin, browser ? "explorer-pin-browser" : "explorer-pin-space");
            pin_buttons_.emplace_back(id, pin);
            auto* right = gtk_gesture_click_new();
            gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(right), GDK_BUTTON_SECONDARY);
            using Target = std::pair<Browser*, Id>;
            auto* target = new Target(this, id);
            g_signal_connect_data(right, "pressed", reinterpret_cast<GCallback>(+[](GtkGestureClick* gesture, int,
                                                                    double x, double y, gpointer data) {
                auto [browser, id] = *static_cast<Target*>(data);
                browser->item_menu(gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture)), id, x, y);
                gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
            }), target, +[](gpointer data, GClosure*) { delete static_cast<Target*>(data); },
            G_CONNECT_DEFAULT);
            gtk_widget_add_controller(pin, GTK_EVENT_CONTROLLER(right));
            gtk_grid_attach(GTK_GRID(grid), pin, i % columns, i / columns, 1, 1);
        }
        if (visible < pins.size()) {
            auto* overflow = button("view-more-symbolic", "More Essentials",
                                    [this, kind] { show_essentials(kind); });
            gtk_grid_attach(GTK_GRID(grid), overflow, visible % columns,
                            visible / columns, 1, 1);
        }
        gtk_widget_set_hexpand(grid, true);
        append(container, grid);
    }
    update_pin_status();
}

void Browser::update_pin_status() {
    for (auto [id, widget] : pin_buttons_)
        if (id == model_.space().selected)
            gtk_widget_add_css_class(widget, "suggested-action");
        else
            gtk_widget_remove_css_class(widget, "suggested-action");
}

void Browser::refresh_space_menu() {
    auto* spaces = box(GTK_ORIENTATION_VERTICAL, 2);
    gtk_label_set_text(GTK_LABEL(space_label_), model_.space().name.c_str());
    auto tooltip = "Spaces · " + model_.space().name;
    gtk_widget_set_tooltip_text(GTK_WIDGET(space_menu_), tooltip.c_str());
    for (const auto& [id, space] : model_.data().spaces) {
        auto profile = model_.data().profiles.at(space.profile).name;
        auto title = space.name;
        if (id == model_.active_space())
            profile += " · Current";
        activate_menu_row(spaces, space_menu_, title, profile, [this, id] { switch_space(id); });
    }
    append(spaces, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    activate_menu_row(spaces, space_menu_, "New Space", "", [this] {
        prompt("New Space", "Space name", {}, [this](std::string name) {
            if (auto id = model_.new_space(std::move(name)))
                switch_space(id);
        });
    });
    activate_menu_row(spaces, space_menu_, "Space Settings", "", [this] { settings(); });
    gtk_menu_button_set_popover(space_menu_, sidebar_menu(spaces));
}

void Browser::switch_space(Id id) {
    if (id == model_.active_space())
        return;
    save_scroll();
    if (!model_.switch_space(id))
        return;
    close_peek();
    last_space_by_profile_[model_.space().profile] = id;
    restore_scroll_ = model_.space().scroll;
    repaint();
    schedule_persist();
}

void Browser::adjacent_space(int direction) {
    const auto& spaces = model_.data().spaces;
    auto next = spaces.find(model_.active_space());
    if (direction > 0) {
        if (++next == spaces.end())
            next = spaces.begin();
    } else {
        if (next == spaces.begin())
            next = spaces.end();
        --next;
    }
    switch_space(next->first);
}

void Browser::select_regular(std::size_t index) {
    const auto& rows = contents(rows_);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[(i + index) % rows.size()];
        if (model_.item(row.id)->kind == Kind::tab) {
            show_tab(row.id);
            return;
        }
    }
}

void Browser::close_tab(Id id) {
    if (!id || !model_.belongs(id, model_.active_space()))
        return;
    save_scroll();
    bool selected = model_.space().selected == id;
    const auto& rows = contents(rows_);
    auto position = std::ranges::find(rows, id, &TreeRow::id);
    auto next = position;
    if (position != rows.end())
        ++next;
    model_.remove({id});
    if (selected) {
        auto selectable = [this](const TreeRow& row) {
            return model_.belongs(row.id, model_.active_space());
        };
        next = std::find_if(next, rows.end(), selectable);
        if (next != rows.end())
            model_.select(next->id);
        else if (auto first = std::ranges::find_if(rows, selectable); first != rows.end())
            model_.select(first->id);
    }
    repaint();
    persist();
}

Browser::PageKey Browser::page_key() const {
    return {model_.space().profile, model_.space().selected};
}

std::string Browser::current_url() const {
    if (auto page = pages_.find(page_key()); page != pages_.end())
        return page->second.history.at(page->second.position);
    if (const auto* item = model_.item(model_.space().selected))
        return item->url;
    return {};
}

void Browser::refresh_page() {
    if (!window_)
        return;
    auto selected = model_.space().selected;
    if (selected && model_.item(selected)) {
        auto [it, inserted] = pages_.try_emplace(page_key(), Page{{model_.item(selected)->url}});
        it->second.used = g_get_monotonic_time();
    }
    trim_pages();
    auto url = current_url();
    new_address_ = false;
    gtk_editable_set_text(GTK_EDITABLE(address_), url.c_str());
    auto page = pages_.find(page_key());
    gtk_widget_set_sensitive(back_, page != pages_.end() && page->second.position > 0);
    gtk_widget_set_sensitive(forward_, page != pages_.end() &&
                            page->second.position + 1 < page->second.history.size());
    auto* site = box(GTK_ORIENTATION_VERTICAL, 3);
    auto trusted = origin(url);
    if (trusted.empty())
        trusted = fixture_url(url) ? "Local fixture" : "New Tab";
    append(site, heading(trusted.c_str()));
    auto profile = model_.data().profiles.at(model_.space().profile).name;
    append(site, label(profile.c_str(), "dim-label"));
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(site_), popover(site));
    clear(body_);
    append(body_, page_widget(url, false));
    for (auto* row : realized_) {
        if (!row->row.id)
            continue;
        row->row.contains_active = false;
        for (const auto* cursor = model_.item(selected); cursor && cursor->parent;
             cursor = model_.item(cursor->parent)) {
            if (cursor->parent == row->row.id) {
                row->row.contains_active = true;
                break;
            }
        }
        if (auto* item = model_.item(row->row.id); item && item->id == selected) {
            gtk_label_set_text(GTK_LABEL(row->label), item->title.c_str());
            gtk_list_item_set_accessible_label(row->list_item, item->title.c_str());
        }
        update_row_status(*row);
    }
    update_pin_status();
}

void Browser::warm_essentials() {
    if (!model_.data().keep_essentials)
        return;
    for (const auto& [id, item] : model_.data().items) {
        if (item.kind == Kind::space_pin) {
            auto profile = model_.data().spaces.at(item.scope).profile;
            pages_.try_emplace(PageKey{profile, id}, Page{{item.url}});
        } else if (item.kind == Kind::browser_pin) {
            if (model_.data().shared_essentials && item.scope == 0) {
                for (const auto& [profile, ignored] : model_.data().profiles)
                    pages_.try_emplace(PageKey{profile, id}, Page{{item.url}});
            } else if (!model_.data().shared_essentials && item.scope) {
                pages_.try_emplace(PageKey{item.scope, id}, Page{{item.url}});
            }
        }
    }
}

void Browser::trim_pages() {
    for (auto it = pages_.begin(); it != pages_.end();) {
        auto [profile, id] = it->first;
        const auto* item = model_.item(id);
        bool valid = item && !item->archived &&
                     (item->kind == Kind::browser_pin
                        ? (item->scope == (model_.data().shared_essentials ? 0 : profile))
                        : (model_.data().spaces.at(item->scope).profile == profile));
        if (!valid)
            it = pages_.erase(it);
        else
            ++it;
    }
    if (pages_.size() <= visible_page_limit)
        return;
    std::vector<PageKey> sleeping;
    for (const auto& [key, page] : pages_) {
        const auto& tab = *model_.item(key.second);
        bool essential = tab.kind == Kind::browser_pin || tab.kind == Kind::space_pin;
        if (key != page_key() && !tab.awake && !(essential && model_.data().keep_essentials))
            sleeping.push_back(key);
    }
    std::ranges::sort(sleeping, [this](const PageKey& a, const PageKey& b) {
        return pages_.at(a).used < pages_.at(b).used;
    });
    for (auto key : sleeping) {
        if (pages_.size() <= visible_page_limit)
            break;
        pages_.erase(key);
    }
}

void Browser::show_tab(Id id) {
    if (!model_.select(id))
        return;
    close_peek();
    temporary_sidebar_ = false;
    apply_sidebar();
    refresh_page();
    schedule_persist();
}

void Browser::new_tab() {
    focus_address();
    new_address_ = true;
    gtk_editable_set_text(GTK_EDITABLE(address_), "");
}

void Browser::navigate(const std::string& url, bool new_tab) {
    auto selected = model_.space().selected;
    auto* item = model_.item(selected);
    if (!item || new_tab) {
        auto title = fixture_url(url) ? std::string(page_title(url)) : hostname(url);
        auto id = model_.add_tab(model_.active_space(), url, title,
                                 item && item->kind == Kind::tab ? item->parent : 0);
        if (!id)
            return;
        model_.reveal(id);
        model_.select(id);
        refresh_rows();
    } else {
        auto [it, inserted] = pages_.try_emplace(page_key(), Page{{item->url}});
        auto& page = it->second;
        if (page.history[page.position] != url) {
            page.history.resize(page.position + 1);
            page.history.push_back(url);
            page.position++;
            if (page.history.size() > 128) {
                page.history.erase(page.history.begin());
                page.position--;
            }
        }
        model_.update_tab(selected, url, fixture_url(url) ? page_title(url) : hostname(url));
    }
    show_tab(model_.space().selected);
    persist();
}

void Browser::traverse(int direction) {
    if (auto it = pages_.find(page_key()); it != pages_.end()) {
        auto& page = it->second;
        if (direction < 0 && page.position > 0)
            --page.position;
        else if (direction > 0 && page.position + 1 < page.history.size())
            ++page.position;
        else
            return;
        const auto& url = page.history[page.position];
        model_.update_tab(model_.space().selected, url, fixture_url(url) ? page_title(url) : hostname(url));
        refresh_page();
        persist();
    }
}

GtkWidget* Browser::page_widget(const std::string& url, bool preview) {
    auto* page = gtk_scrolled_window_new();
    gtk_widget_set_vexpand(page, true);
    gtk_widget_set_hexpand(page, true);
    auto* panel = box(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_halign(panel, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(panel, GTK_ALIGN_CENTER);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(page), panel);
    margins(panel, 22);
    if (url.empty()) {
        auto* title = label("New Tab", "title-1");
        gtk_widget_set_halign(title, GTK_ALIGN_CENTER);
        append(panel, title);
        append(panel, text_button("Enter an Address", [this] { focus_address(); }));
    } else if (!fixture_url(url)) {
        auto* title = label("Web content unavailable", "title-2");
        gtk_widget_set_halign(title, GTK_ALIGN_CENTER);
        append(panel, title);
        auto* address = label(url.c_str(), "dim-label");
        gtk_label_set_max_width_chars(GTK_LABEL(address), 50);
        gtk_label_set_ellipsize(GTK_LABEL(address), PANGO_ELLIPSIZE_END);
        gtk_label_set_selectable(GTK_LABEL(address), true);
        append(panel, address);
    } else {
        auto* title = label(page_title(url), "title-1");
        gtk_widget_set_halign(title, GTK_ALIGN_CENTER);
        append(panel, title);
        auto* subtitle = label("Local test page", "dim-label");
        gtk_widget_set_halign(subtitle, GTK_ALIGN_CENTER);
        append(panel, subtitle);
        if (!preview) {
            append(panel, text_button("Read an Article", [this] {
                link("explorer://fixture/article", false, false);
            }));
            append(panel, text_button("Open Article in Peek", [this] {
                link("explorer://fixture/article", false, true);
            }));
            append(panel, text_button("Open Article in a Tab", [this] {
                link("explorer://fixture/article", true, false);
            }));
        }
    }
    return page;
}

void Browser::link(const std::string& url, bool regular_tab, bool peek) {
    auto* current = model_.item(model_.space().selected);
    auto essential = current && (current->kind == Kind::browser_pin || current->kind == Kind::space_pin);
    if (peek || (essential && !regular_tab))
        open_peek(url);
    else
        navigate(url, regular_tab);
}

void Browser::open_peek(std::string url) {
    close_peek();
    preview_ = Preview{std::move(url), model_.active_space(), model_.space().profile};
    previous_focus_ = gtk_window_get_focus(window_);
    if (previous_focus_)
        g_object_add_weak_pointer(G_OBJECT(previous_focus_), reinterpret_cast<gpointer*>(&previous_focus_));
    peek_ = box(GTK_ORIENTATION_VERTICAL);
    gtk_widget_add_css_class(peek_, "explorer-peek");
    gtk_widget_set_size_request(peek_, 320, 240);
    gtk_widget_set_halign(peek_, GTK_ALIGN_FILL);
    gtk_widget_set_valign(peek_, GTK_ALIGN_FILL);
    margins(peek_, 28);
    auto* toolbar = box(GTK_ORIENTATION_HORIZONTAL, 4);
    margins(toolbar, 8);
    auto trusted = origin(preview_->url);
    if (trusted.empty())
        trusted = "Local fixture";
    auto* address = heading(trusted.c_str());
    gtk_label_set_ellipsize(GTK_LABEL(address), PANGO_ELLIPSIZE_END);
    append(toolbar, address);
    append(toolbar, text_button("Open in Tab", [this] {
        auto preview = *preview_;
        close_peek();
        open_in_space(preview.space, preview.url);
    }));
    auto* close = button("window-close-symbolic", "Close Peek (Esc)", [this] { close_peek(); });
    append(toolbar, close);
    append(peek_, toolbar);
    append(peek_, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    append(peek_, page_widget(preview_->url, true));
    gtk_overlay_add_overlay(GTK_OVERLAY(viewport_), peek_);
    gtk_widget_grab_focus(close);
}

void Browser::close_peek() {
    if (peek_) {
        gtk_overlay_remove_overlay(GTK_OVERLAY(viewport_), peek_);
        peek_ = nullptr;
    }
    if (previous_focus_) {
        gtk_widget_grab_focus(previous_focus_);
        g_object_remove_weak_pointer(G_OBJECT(previous_focus_), reinterpret_cast<gpointer*>(&previous_focus_));
        previous_focus_ = nullptr;
    }
    preview_.reset();
}

void Browser::open_in_space(Id space, const std::string& url) {
    present();
    switch_space(space);
    navigate(url, true);
}

void Browser::open_external(const std::string& given_url) {
    auto url = web_url(given_url);
    if (url.empty())
        return;
    auto route = model_.routed_space(url);
    Id space_id = route.value_or(model_.route(url));
    if (!space_id)
        space_id = model_.new_space("Personal");
    auto profile = model_.data().spaces.at(space_id).profile;
    if (!model_.data().little_explore) {
        open_in_space(space_id, url);
        return;
    }
    attach_css(gdk_display_get_default());
    auto* little = GTK_WINDOW(adw_application_window_new(app_));
    gtk_window_set_title(little, "Little Explore");
    gtk_window_set_default_size(little, 680, 510);
    auto* layout = box(GTK_ORIENTATION_VERTICAL);
    auto* header = adw_header_bar_new();
    keep_close_button(header);
    auto* title = adw_window_title_new(origin(url).c_str(), model_.data().profiles.at(profile).name.c_str());
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), title);
    adw_header_bar_pack_start(ADW_HEADER_BAR(header), text_button("Open in Explorer", [=, this] {
        auto destination = space_id;
        if (!route || model_.data().spaces.at(destination).profile != profile) {
            auto found = last_space_by_profile_.find(profile);
            if (found != last_space_by_profile_.end() &&
                model_.data().spaces.at(found->second).profile == profile)
                destination = found->second;
        }
        if (model_.data().spaces.at(destination).profile != profile) {
            destination = model_.new_space(model_.data().profiles.at(profile).name, profile);
            persist();
        }
        open_in_space(destination, url);
        gtk_window_destroy(little);
    }));
    append(layout, header);
    append(layout, page_widget(url, true));
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(little), layout);
    gtk_window_present(little);
}

} // namespace explorer
