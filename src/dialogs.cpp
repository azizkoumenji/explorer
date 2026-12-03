// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
#include "widgets.hpp"

#include <algorithm>
#include <memory>
#include <utility>

namespace explorer {
namespace {

GtkWidget* column(int spacing = 3) {
    return gtk_box_new(GTK_ORIENTATION_VERTICAL, spacing);
}

void append(GtkWidget* container, GtkWidget* child) {
    gtk_box_append(GTK_BOX(container), child);
}

void clear(GtkWidget* box) {
    while (auto* child = gtk_widget_get_first_child(box))
        gtk_box_remove(GTK_BOX(box), child);
}

AdwDialog* dialog(const char* title, int width, int height, GtkWidget* content) {
    auto* result = ADW_DIALOG(adw_dialog_new());
    adw_dialog_set_title(result, title);
    adw_dialog_set_content_width(result, width);
    adw_dialog_set_content_height(result, height);
    auto* view = ADW_TOOLBAR_VIEW(adw_toolbar_view_new());
    auto* header = adw_header_bar_new();
    keep_close_button(header);
    adw_toolbar_view_add_top_bar(view, header);
    adw_toolbar_view_set_content(view, content);
    adw_dialog_set_child(result, GTK_WIDGET(view));
    return result;
}

GtkWidget* search_entry(const char* placeholder) {
    auto* entry = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(entry), placeholder);
    gtk_search_entry_set_search_delay(GTK_SEARCH_ENTRY(entry), 0);
    return entry;
}

void changed(GtkWidget* widget, const char* signal, std::function<void()> callback) {
    using Handler = std::function<void()>;
    g_signal_connect_data(widget, signal, reinterpret_cast<GCallback>(+[](GtkWidget*, gpointer data) {
        auto invoke = *static_cast<Handler*>(data);
        invoke();
    }), new Handler(std::move(callback)),
    +[](gpointer data, GClosure*) { delete static_cast<Handler*>(data); }, G_CONNECT_DEFAULT);
}

} // namespace

void Browser::prompt(const char* title, const char* placeholder, std::string initial,
                     std::function<void(std::string)> commit) {
    auto* alert = ADW_ALERT_DIALOG(adw_alert_dialog_new(title, nullptr));
    auto* entry = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entry), placeholder);
    gtk_editable_set_text(GTK_EDITABLE(entry), initial.c_str());
    gtk_accessible_update_property(GTK_ACCESSIBLE(entry), GTK_ACCESSIBLE_PROPERTY_LABEL, placeholder, -1);
    adw_alert_dialog_set_extra_child(alert, entry);
    adw_alert_dialog_add_response(alert, "cancel", "Cancel");
    adw_alert_dialog_add_response(alert, "save", "Save");
    adw_alert_dialog_set_response_appearance(alert, "save", ADW_RESPONSE_SUGGESTED);
    adw_alert_dialog_set_default_response(alert, "save");
    adw_alert_dialog_set_close_response(alert, "cancel");
    gtk_entry_set_activates_default(GTK_ENTRY(entry), true);
    using Submit = std::pair<GtkWidget*, std::function<void(std::string)>>;
    auto* submit = new Submit(entry, std::move(commit));
    g_signal_connect_data(alert, "response::save", reinterpret_cast<GCallback>(+[](AdwAlertDialog*,
                                                                                  const char*, gpointer data) {
        auto [entry, commit] = *static_cast<Submit*>(data);
        auto value = std::string(gtk_editable_get_text(GTK_EDITABLE(entry)));
        if (!value.empty())
            commit(std::move(value));
    }), submit, +[](gpointer data, GClosure*) { delete static_cast<Submit*>(data); }, G_CONNECT_DEFAULT);
    adw_dialog_present(ADW_DIALOG(alert), GTK_WIDGET(window_));
    gtk_widget_grab_focus(entry);
    gtk_editable_select_region(GTK_EDITABLE(entry), 0, -1);
}

void Browser::settings() {
    auto* page = ADW_PREFERENCES_PAGE(adw_preferences_page_new());
    auto* behavior = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(behavior, "Tabs and Links");
    auto add_switch = [behavior](const char* title, const char* subtitle, bool on,
                                 std::function<void(bool)> update) {
        auto* row = ADW_SWITCH_ROW(adw_switch_row_new());
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle);
        adw_switch_row_set_active(row, on);
        using Handler = std::function<void(bool)>;
        g_signal_connect_data(row, "notify::active", reinterpret_cast<GCallback>(+[](AdwSwitchRow* row,
                                                                                    GParamSpec*, gpointer data) {
            (*static_cast<Handler*>(data))(adw_switch_row_get_active(row));
        }), new Handler(std::move(update)), +[](gpointer data, GClosure*) {
            delete static_cast<Handler*>(data);
        }, G_CONNECT_DEFAULT);
        adw_preferences_group_add(behavior, GTK_WIDGET(row));
    };
    add_switch("Keep Essentials Loaded", "Load Browser and Space Essentials at startup and keep them awake.",
               model_.data().keep_essentials, [this](bool enabled) {
        model_.set_keep_essentials(enabled);
        warm_essentials();
        refresh_page();
        persist();
    });
    add_switch("Use the Same Browser Essentials in Every Profile",
               "Share the pin list across profiles. Each profile uses its own page state.",
               model_.data().shared_essentials, [this](bool enabled) {
        model_.set_shared_essentials(enabled);
        warm_essentials();
        repaint();
        persist();
    });
    add_switch("Open External Links in Little Explore",
               "Show links from other apps in a compact window.",
               model_.data().little_explore, [this](bool enabled) {
        model_.set_little_explore(enabled);
        persist();
    });
    auto* search = ADW_ENTRY_ROW(adw_entry_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(search), "Search URL");
    gtk_editable_set_text(GTK_EDITABLE(search), model_.data().search_url.c_str());
    adw_entry_row_set_show_apply_button(search, true);
    g_signal_connect(search, "apply", reinterpret_cast<GCallback>(+[](AdwEntryRow* row, gpointer data) {
        auto& self = *static_cast<Browser*>(data);
        if (!self.model_.set_search_url(gtk_editable_get_text(GTK_EDITABLE(row)))) {
            self.toast("Enter an HTTPS search URL containing %s for the search terms.");
            gtk_editable_set_text(GTK_EDITABLE(row), self.model_.data().search_url.c_str());
            return;
        }
        self.persist();
    }), this);
    adw_preferences_group_add(behavior, GTK_WIDGET(search));
    adw_preferences_page_add(page, behavior);

    auto* space = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    auto title = model_.space().name + " Space";
    adw_preferences_group_set_title(space, title.c_str());
    auto* profiles = ADW_COMBO_ROW(adw_combo_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(profiles), "Profile");
    auto* names = gtk_string_list_new(nullptr);
    using ProfileSelection = std::tuple<Browser*, Id, std::vector<Id>>;
    auto* choice = new ProfileSelection(this, model_.active_space(), std::vector<Id>{});
    guint selected = 0;
    for (const auto& [id, profile] : model_.data().profiles) {
        if (id == model_.space().profile)
            selected = std::get<2>(*choice).size();
        gtk_string_list_append(names, profile.name.c_str());
        std::get<2>(*choice).push_back(id);
    }
    adw_combo_row_set_model(profiles, G_LIST_MODEL(names));
    g_object_unref(names);
    adw_combo_row_set_selected(profiles, selected);
    g_signal_connect_data(profiles, "notify::selected", reinterpret_cast<GCallback>(+[](AdwComboRow* row,
                                                                                       GParamSpec*, gpointer data) {
        auto& [self, space, ids] = *static_cast<ProfileSelection*>(data);
        auto index = adw_combo_row_get_selected(row);
        if (index >= ids.size())
            return;
        self->model_.assign_profile(space, ids[index]);
        self->warm_essentials();
        self->last_space_by_profile_[ids[index]] = space;
        self->repaint();
        self->persist();
    }), choice, +[](gpointer data, GClosure*) { delete static_cast<ProfileSelection*>(data); },
    G_CONNECT_DEFAULT);
    adw_preferences_group_add(space, GTK_WIDGET(profiles));
    auto* route = ADW_ENTRY_ROW(adw_entry_row_new());
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(route), "Route a Domain to This Space");
    adw_entry_row_set_show_apply_button(route, true);
    g_signal_connect(route, "apply", reinterpret_cast<GCallback>(+[](AdwEntryRow* row, gpointer data) {
        auto& self = *static_cast<Browser*>(data);
        auto input = std::string(gtk_editable_get_text(GTK_EDITABLE(row)));
        if (hostname("https://" + input).empty() || input.find_first_of("/?#") != std::string::npos) {
            self.toast("Enter a domain such as example.org.");
            return;
        }
        self.model_.set_route(input, self.model_.active_space());
        self.persist();
        self.toast("External links to " + input + " will open in " + self.model_.space().name + ".");
        gtk_editable_set_text(GTK_EDITABLE(row), "");
    }), this);
    adw_preferences_group_add(space, GTK_WIDGET(route));
    adw_preferences_page_add(page, space);

    auto* surface = dialog("Settings", 510, 530, GTK_WIDGET(page));
    auto* new_profile = text_button("Create Profile", [this, surface] {
        adw_dialog_close(surface);
        prompt("New Profile", "Profile name", {}, [this](std::string name) {
            if (auto id = model_.new_profile(std::move(name))) {
                model_.assign_profile(model_.active_space(), id);
                last_space_by_profile_[id] = model_.active_space();
                repaint();
                persist();
                settings();
            }
        });
    });
    adw_preferences_group_set_header_suffix(space, new_profile);
    adw_dialog_present(surface, GTK_WIDGET(window_));
}

void Browser::dismiss_context() {
    if (!context_)
        return;
    auto* current = std::exchange(context_, nullptr);
    gtk_widget_unparent(GTK_WIDGET(current));
}

void Browser::item_menu(GtkWidget* anchor, Id id, double x, double y) {
    const auto* item = model_.item(id);
    if (!item)
        return;
    dismiss_context();
    auto* commands = column();
    auto add = [&](const char* text, Command click) {
        append(commands, menu_row(text, "", [this, click = std::move(click)] {
            dismiss_context();
            click();
        }));
    };
    add("Rename", [this, id] {
        prompt("Rename", "Name", model_.item(id)->title, [this, id](std::string title) {
            if (model_.rename(id, std::move(title))) {
                repaint();
                persist();
            }
        });
    });
    if (item->kind == Kind::folder) {
        add("New Subfolder", [this, id] {
            prompt("New Subfolder", "Folder name", {}, [this, id](std::string title) {
                auto child = model_.add_folder(model_.active_space(), std::move(title), id);
                model_.reveal(child);
                repaint();
                persist();
            });
        });
        add("New Tab in Folder", [this, id] {
            prompt("New Tab in Folder", "Address or search", {}, [this, id](std::string input) {
                auto url = address_url(input, model_.data().search_url);
                if (url.empty()) {
                    toast("Enter an HTTP or HTTPS address or a search term.");
                    return;
                }
                auto tab = model_.add_tab(model_.active_space(), url, {}, id);
                model_.reveal(tab);
                model_.select(tab);
                repaint();
                persist();
            });
        });
        add("Remove Folder and Keep Tabs", [this, id] {
            model_.remove({id});
            repaint();
            persist();
        });
        add("Close Folder and Contents", [this, id] {
            model_.remove({id}, true);
            repaint();
            persist();
        });
    } else {
        add(item->awake ? "Allow Tab to Sleep" : "Keep This Tab Awake", [this, id] {
            model_.toggle_awake(id);
            persist();
        });
        add("Bookmark", [this, id] {
            auto* item = model_.item(id);
            if (item && model_.add_bookmark(model_.space().profile, item->url, item->title)) {
                toast("Bookmark added");
                persist();
            }
        });
        if (item->kind == Kind::tab) {
            for (auto kind : {Kind::browser_pin, Kind::space_pin}) {
                add(kind == Kind::browser_pin ? "Pin to Browser Essentials" : "Pin to Space Essentials",
                    [this, id, kind] {
                    auto pin = model_.pin_tab(id, kind);
                    if (!pin)
                        return;
                    auto state = pages_.extract({model_.space().profile, id});
                    if (state) {
                        state.key().second = pin;
                        pages_.insert(std::move(state));
                    }
                    model_.select(pin);
                    repaint();
                    persist();
                });
            }
            add("Archive Tab", [this, id] {
                model_.archive({id});
                repaint();
                persist();
            });
            add("Close Tab", [this, id] { close_tab(id); });
        } else {
            add("Unpin", [this, id] { model_.unpin(id); repaint(); persist(); });
        }
    }
    if (item->kind == Kind::tab || item->kind == Kind::folder) {
        add("Move to…", [this, id] { choose_destination({id}, false); });
        add("Copy to…", [this, id] { choose_destination({id}, true); });
    }
    context_ = GTK_POPOVER(popover(commands));
    gtk_widget_set_parent(GTK_WIDGET(context_), anchor);
    if (x >= 0 && y >= 0) {
        GdkRectangle point{static_cast<int>(x), static_cast<int>(y), 1, 1};
        gtk_popover_set_pointing_to(context_, &point);
    }
    g_signal_connect(context_, "closed", reinterpret_cast<GCallback>(+[](GtkPopover* popover,
                                                                        gpointer data) {
        auto& self = *static_cast<Browser*>(data);
        if (self.context_ == popover)
            self.dismiss_context();
    }), this);
    gtk_popover_popup(context_);
}

void Browser::set_bulk(bool enabled) {
    bulk_ = enabled;
    gtk_widget_set_visible(bulk_bar_, enabled);
    gtk_list_view_set_single_click_activate(list_, !enabled);
    GtkSelectionModel* selection = enabled
        ? GTK_SELECTION_MODEL(gtk_multi_selection_new(G_LIST_MODEL(g_object_ref(rows_))))
        : GTK_SELECTION_MODEL(gtk_no_selection_new(G_LIST_MODEL(g_object_ref(rows_))));
    gtk_list_view_set_model(list_, selection);
    g_object_unref(selection);
}

std::vector<Id> Browser::selection() const {
    std::vector<Id> result;
    auto* bits = gtk_selection_model_get_selection(gtk_list_view_get_model(list_));
    GtkBitsetIter iterator;
    guint position = 0;
    if (gtk_bitset_iter_init_first(&iterator, bits, &position)) {
        do {
            if (position < contents(rows_).size())
                result.push_back(contents(rows_)[position].id);
        } while (gtk_bitset_iter_next(&iterator, &position));
    }
    gtk_bitset_unref(bits);
    return result;
}

void Browser::choose_destination(std::vector<Id> ids, bool copy) {
    if (ids.empty()) {
        toast("Select tabs or folders first.");
        return;
    }
    auto* panel = column(8);
    margins(panel, 12);
    auto* entry = search_entry("Search spaces and folders");
    append(panel, entry);
    auto* results = column();
    auto* scroll = scroll_box(results);
    gtk_widget_set_vexpand(scroll, true);
    append(panel, scroll);
    auto* destination = dialog(copy ? "Copy to…" : "Move to…", 420, 450, panel);
    auto render = [this, ids = std::move(ids), copy, destination, entry, results] {
        clear(results);
        auto term = fold(gtk_editable_get_text(GTK_EDITABLE(entry)));
        auto choice = [this, ids, copy, destination](Id space, Id parent) {
            if (!model_.move(ids, space, parent, copy)) {
                toast("Choose a destination outside the selected folders.");
                return;
            }
            adw_dialog_close(destination);
            repaint();
            persist();
        };
        for (const auto& [id, space] : model_.data().spaces) {
            const auto& profile = model_.data().profiles.at(space.profile).name;
            if (term.empty() || fold(space.name).find(term) != std::string::npos)
                append(results, menu_row(space.name, profile, [choice, id] { choice(id, 0); }));
        }
        unsigned added = 0;
        for (const auto& [id, item] : model_.data().items) {
            if (item.kind != Kind::folder || (!term.empty() && fold(item.title).find(term) == std::string::npos))
                continue;
            auto scope = item.scope;
            append(results, menu_row(item.title, model_.data().spaces.at(scope).name,
                                     [choice, id, scope] { choice(scope, id); }));
            if (++added == 100)
                break;
        }
    };
    changed(entry, "search-changed", render);
    render();
    adw_dialog_present(destination, GTK_WIDGET(window_));
    gtk_widget_grab_focus(entry);
}

void Browser::command_palette() {
    auto* panel = column(8);
    margins(panel, 12);
    auto* entry = search_entry("Search tabs, addresses, spaces and commands");
    append(panel, entry);
    auto* results = column();
    auto* scroll = scroll_box(results);
    gtk_widget_set_vexpand(scroll, true);
    append(panel, scroll);
    auto* palette = dialog("Search Explorer", 530, 500, panel);
    auto select = [this, palette](Id id) {
        const auto* item = model_.item(id);
        if (!item)
            return;
        auto space = item->scope;
        adw_dialog_close(palette);
        switch_space(space);
        model_.reveal(id);
        refresh_rows();
        if (item->kind == Kind::tab)
            show_tab(id);
        auto position = std::ranges::find(contents(rows_), id, &TreeRow::id);
        if (position != contents(rows_).end())
            gtk_list_view_scroll_to(list_, std::distance(contents(rows_).begin(), position),
                                    GTK_LIST_SCROLL_FOCUS, nullptr);
        persist();
    };
    auto render = [this, palette, results, entry, select] {
        clear(results);
        auto query = std::string(gtk_editable_get_text(GTK_EDITABLE(entry)));
        auto term = fold(query);
        auto add_command = [&](const char* title, const char* subtitle, Command command) {
            if (term.empty() || fold(title).find(term) != std::string::npos) {
                append(results, menu_row(title, subtitle, [palette, command = std::move(command)] {
                    adw_dialog_close(palette);
                    command();
                }));
            }
        };
        for (auto id : model_.search(query, 50)) {
            const auto& item = *model_.item(id);
            auto details = model_.data().spaces.at(item.scope).name;
            if (item.kind == Kind::folder)
                details += " · Folder";
            else
                details += " · " + (fixture_url(item.url) ? item.url.substr(19) : item.url);
            append(results, menu_row(item.title, details, [select, id] { select(id); }));
        }
        for (const auto& [id, space] : model_.data().spaces)
            add_command(("Switch to " + space.name).c_str(), "Space", [this, id] { switch_space(id); });
        add_command("New Tab", "Ctrl+T", [this] { new_tab(); });
        add_command("Toggle Sidebar", "F9", [this] { toggle_sidebar(); });
        add_command("Open Settings", "Ctrl+,", [this] { settings(); });
        add_command("Open Archive", "", [this] { show_items("Archive", Kind::tab, true); });
        add_command("Export Session", "", [this] { pick_session_file(false); });
        if (!gtk_widget_get_first_child(results))
            append(results, label("No matching tabs or commands", "dim-label"));
    };
    changed(entry, "search-changed", render);
    changed(entry, "activate", [results] {
        auto* first = gtk_widget_get_first_child(results);
        if (GTK_IS_BUTTON(first))
            g_signal_emit_by_name(first, "clicked");
    });
    render();
    adw_dialog_present(palette, GTK_WIDGET(window_));
    gtk_widget_grab_focus(entry);
}

void Browser::show_items(const char* title, Kind kind, bool archived) {
    auto* panel = column(8);
    margins(panel, 12);
    auto* entry = search_entry("Search by title or address");
    append(panel, entry);
    auto* results = column();
    auto* scroll = scroll_box(results);
    gtk_widget_set_vexpand(scroll, true);
    append(panel, scroll);
    auto* surface = dialog(title, 450, 450, panel);
    auto render = [this, entry, results, surface, kind, archived] {
        clear(results);
        auto term = fold(gtk_editable_get_text(GTK_EDITABLE(entry)));
        unsigned count = 0;
        for (const auto& [id, item] : model_.data().items) {
            if (item.kind != kind || item.archived != archived)
                continue;
            if (kind == Kind::bookmark && item.scope != model_.space().profile)
                continue;
            if (!term.empty() && fold(item.title).find(term) == std::string::npos &&
                fold(item.url).find(term) == std::string::npos)
                continue;
            append(results, menu_row(item.title, item.url, [this, surface, id, archived] {
                const auto& choice = *model_.item(id);
                auto url = choice.url;
                auto space = archived ? choice.scope : model_.active_space();
                adw_dialog_close(surface);
                if (archived) {
                    model_.archive({id});
                    switch_space(space);
                    model_.reveal(id);
                    model_.select(id);
                    repaint();
                    persist();
                } else {
                    open_in_space(space, url);
                }
            }));
            if (++count == 100)
                break;
        }
        if (!count)
            append(results, label("No matching items", "dim-label"));
    };
    changed(entry, "search-changed", render);
    render();
    adw_dialog_present(surface, GTK_WIDGET(window_));
    gtk_widget_grab_focus(entry);
}

void Browser::show_essentials(Kind kind) {
    auto* panel = column(8);
    margins(panel, 12);
    auto* entry = search_entry("Search Essentials");
    append(panel, entry);
    auto* results = column();
    auto* scroll = scroll_box(results);
    gtk_widget_set_vexpand(scroll, true);
    append(panel, scroll);
    auto* surface = dialog(kind == Kind::browser_pin ? "Browser Essentials" : "Space Essentials",
                           420, 420, panel);
    auto render = [this, kind, entry, results, surface] {
        clear(results);
        auto term = fold(gtk_editable_get_text(GTK_EDITABLE(entry)));
        unsigned shown = 0;
        for (Id id : model_.pins(kind)) {
            auto* item = model_.item(id);
            if (!term.empty() && fold(item->title).find(term) == std::string::npos &&
                fold(item->url).find(term) == std::string::npos)
                continue;
            if (shown == 100) {
                append(results, label("Search for more Essentials", "dim-label"));
                break;
            }
            append(results, menu_row(item->title, item->url, [this, surface, id] {
                adw_dialog_close(surface);
                show_tab(id);
            }));
            ++shown;
        }
        if (!shown)
            append(results, label("No matching Essentials", "dim-label"));
    };
    changed(entry, "search-changed", render);
    render();
    adw_dialog_present(surface, GTK_WIDGET(window_));
    gtk_widget_grab_focus(entry);
}

void Browser::resources() {
    auto* rows = column(10);
    margins(rows, 12);
    auto pending = std::ranges::count_if(model_.data().items, [](const auto& record) {
        const auto& item = record.second;
        return (item.kind == Kind::tab || item.kind == Kind::space_pin ||
                item.kind == Kind::browser_pin) && !item.archived;
    });
    auto counted = std::to_string(pending) + " tab records";
    auto resident = std::to_string(pages_.size()) + " page states in memory";
    append(rows, label(counted.c_str()));
    append(rows, label(resident.c_str(), "heading"));
    for (const auto& [key, page] : pages_) {
        auto* tab = model_.item(key.second);
        if (!tab)
            continue;
        auto essential = tab->kind == Kind::space_pin || tab->kind == Kind::browser_pin;
        std::string row = tab->title + " · " + model_.data().profiles.at(key.first).name;
        if (key == page_key())
            row += " · Active";
        if (tab->awake || (essential && model_.data().keep_essentials))
            row += " · Kept Awake";
        auto* text = label(row.c_str());
        gtk_label_set_ellipsize(GTK_LABEL(text), PANGO_ELLIPSIZE_END);
        append(rows, text);
    }
    auto* surface = dialog("Tab Resources", 470, 440, scroll_box(rows));
    adw_dialog_present(surface, GTK_WIDGET(window_));
}

void Browser::pick_session_file(bool importing) {
    auto* dialog = gtk_file_dialog_new();
    gtk_file_dialog_set_title(dialog, importing ? "Import Explorer Session" : "Export Explorer Session");
    gtk_file_dialog_set_initial_name(dialog, "session.explorer");
    using Picker = std::pair<Browser*, bool>;
    auto* picker = new Picker(this, importing);
    auto callback = +[](GObject* source, GAsyncResult* result, gpointer data) {
        auto handle = std::unique_ptr<Picker>(static_cast<Picker*>(data));
        auto [self, importing] = *handle;
        GError* error = nullptr;
        auto* dialog = GTK_FILE_DIALOG(source);
        auto* file = importing ? gtk_file_dialog_open_finish(dialog, result, &error)
                              : gtk_file_dialog_save_finish(dialog, result, &error);
        if (file) {
            auto* path = g_file_get_path(file);
            if (!path) {
                self->toast("Choose a local file.");
            } else if (importing) {
                self->import_preview(path);
            } else {
                try {
                    export_session(path, self->model_.data());
                    self->toast("Session exported.");
                } catch (const std::exception& failure) {
                    self->toast(failure.what());
                }
            }
            g_free(path);
            g_object_unref(file);
        }
        g_clear_error(&error);
        g_application_release(G_APPLICATION(self->app_));
    };
    g_application_hold(G_APPLICATION(app_));
    if (importing)
        gtk_file_dialog_open(dialog, window_, nullptr, callback, picker);
    else
        gtk_file_dialog_save(dialog, window_, nullptr, callback, picker);
    g_object_unref(dialog);
}

void Browser::import_preview(const std::filesystem::path& file) {
    if (!window_)
        return;
    try {
        using Import = std::pair<Browser*, Session>;
        auto* contents = new Import(this, load_session(file));
        const auto& session = contents->second;
        auto description = std::to_string(session.spaces.size()) + " spaces, " +
                           std::to_string(session.profiles.size()) + " profiles and " +
                           std::to_string(session.items.size()) + " tab, folder and bookmark records";
        auto* alert = ADW_ALERT_DIALOG(adw_alert_dialog_new("Import Session?", description.c_str()));
        adw_alert_dialog_add_response(alert, "cancel", "Cancel");
        adw_alert_dialog_add_response(alert, "import", "Import");
        adw_alert_dialog_set_close_response(alert, "cancel");
        adw_alert_dialog_set_response_appearance(alert, "import", ADW_RESPONSE_SUGGESTED);
        g_signal_connect_data(alert, "response::import", reinterpret_cast<GCallback>(+[](AdwAlertDialog*,
                                                                                        const char*, gpointer data) {
            auto& [self, session] = *static_cast<Import*>(data);
            try {
                self->model_.import_session(session);
                self->repaint();
                self->persist();
                self->toast("Session imported.");
            } catch (const std::exception& failure) {
                self->toast(failure.what());
            }
        }), contents, +[](gpointer data, GClosure*) { delete static_cast<Import*>(data); },
        G_CONNECT_DEFAULT);
        adw_dialog_present(ADW_DIALOG(alert), GTK_WIDGET(window_));
    } catch (const std::exception& failure) {
        toast(failure.what());
    }
}

} // namespace explorer
