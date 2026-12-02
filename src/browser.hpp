// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "session.hpp"
#include "store.hpp"

#include <adwaita.h>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace explorer {

struct RowView;

class Browser {
public:
    Browser(GtkApplication* application, const std::filesystem::path& state_file,
            Session session, bool benchmark, std::int64_t started);
    ~Browser();
    void present();
    void open_external(const std::string& url);

    const Model& model() const { return model_; }
    void bind_row(RowView& row, const TreeRow& data);
    void track_row(RowView& row);
    void forget_row(RowView& row);
    void item_menu(GtkWidget* anchor, Id id, double x = -1, double y = -1);
    void close_tab(Id id);

private:
    using Command = std::function<void()>;
    using PageKey = std::pair<Id, Id>;
    struct Page {
        std::vector<std::string> history;
        std::size_t position = 0;
        std::int64_t used = 0;
    };
    struct Preview {
        std::string url;
        Id space;
        Id profile;
    };

    void build_window();
    GtkWidget* build_sidebar();
    GtkWidget* build_viewport();
    void connect_actions();
    void action(const char* name, const char* accelerator, Command command);
    void toast(const std::string& text) const;
    void persist();
    void schedule_persist();
    void repaint(bool tree = true, bool grids = true);
    void refresh_rows();
    void refresh_pins();
    void update_row_status(RowView& row);
    void update_pin_status();
    void refresh_space_menu();
    void refresh_page();
    void dismiss_context();
    void show_tab(Id id);
    void switch_space(Id id);
    void adjacent_space(int direction);
    void toggle_sidebar();
    void apply_sidebar();
    void focus_address();
    void toggle_fullscreen();
    void new_tab();
    void navigate(const std::string& url, bool new_tab = false);
    void traverse(int direction);
    void link(const std::string& url, bool regular_tab, bool peek);
    void open_peek(std::string url);
    void close_peek();
    void open_in_space(Id space, const std::string& url);
    GtkWidget* page_widget(const std::string& url, bool preview);
    void trim_pages();
    void warm_essentials();
    PageKey page_key() const;
    std::string current_url() const;
    void select_regular(std::size_t index);
    void save_scroll();

    void command_palette();
    void settings();
    void prompt(const char* title, const char* placeholder, std::string value,
                std::function<void(std::string)> commit);
    void show_items(const char* title, Kind kind, bool archived);
    void show_essentials(Kind kind);
    void resources();
    void choose_destination(std::vector<Id> ids, bool copy);
    void set_bulk(bool enabled);
    std::vector<Id> selection() const;
    void pick_session_file(bool importing);
    void import_preview(const std::filesystem::path& file);
    void start_benchmark();

    GtkApplication* app_;
    Model model_;
    SessionWriter writer_;
    GtkWindow* window_ = nullptr;
    AdwToastOverlay* toasts_ = nullptr;
    AdwOverlaySplitView* split_ = nullptr;
    GtkWidget* sidebar_ = nullptr;
    GtkWidget* viewport_ = nullptr;
    GtkWidget* body_ = nullptr;
    GtkWidget* reveal_ = nullptr;
    GtkWidget* peek_ = nullptr;
    GtkWidget* previous_focus_ = nullptr;
    GtkWidget* address_ = nullptr;
    GtkWidget* back_ = nullptr;
    GtkWidget* forward_ = nullptr;
    GtkWidget* site_ = nullptr;
    GtkWidget* space_label_ = nullptr;
    GtkMenuButton* space_menu_ = nullptr;
    GtkMenuButton* main_menu_ = nullptr;
    GtkWidget* browser_pins_ = nullptr;
    GtkWidget* space_pins_ = nullptr;
    GtkWidget* bulk_bar_ = nullptr;
    GtkWidget* tree_stack_ = nullptr;
    GtkWidget* scroll_ = nullptr;
    GtkListView* list_ = nullptr;
    GListModel* rows_ = nullptr;
    GtkPopover* context_ = nullptr;
    std::vector<RowView*> realized_;
    std::vector<std::pair<Id, GtkWidget*>> pin_buttons_;
    std::map<PageKey, Page> pages_;
    std::map<Id, Id> last_space_by_profile_;
    std::optional<Preview> preview_;
    std::optional<double> restore_scroll_;
    guint scroll_write_ = 0;
    guint write_check_ = 0;
    int recent_input_ = 0;
    double swipe_x_ = 0;
    double swipe_y_ = 0;
    bool bulk_ = false;
    bool temporary_sidebar_ = false;
    bool fullscreen_ = false;
    bool setting_scroll_ = false;
    bool new_address_ = false;
    std::string error_;
    bool benchmark_;
    std::int64_t started_;
};

} // namespace explorer
