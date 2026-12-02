// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace explorer {

using Id = std::int64_t;
inline constexpr Id default_profile = 1;

enum class Kind { tab, folder, space_pin, browser_pin, bookmark };

struct Profile {
    Id id;
    std::string name;
};

struct Space {
    Id id;
    Id profile;
    std::string name;
    Id selected = 0;
    double scroll = 0;
};

struct Item {
    Id id;
    Kind kind;
    Id scope;
    Id parent;
    Id order;
    std::string title;
    std::string url;
    bool expanded = false;
    bool awake = false;
    bool archived = false;
};

struct Session {
    Id next_id = 3;
    Id active_space = 2;
    bool shared_essentials = false;
    bool shared_catalog_initialized = false;
    bool keep_essentials = false;
    bool sidebar_visible = true;
    bool little_explore = true;
    std::string search_url = "https://duckduckgo.com/?q=%s";
    std::map<Id, Profile> profiles{{default_profile, {default_profile, "Default"}}};
    std::map<Id, Space> spaces{{2, {2, default_profile, "Personal"}}};
    std::map<Id, Item> items;
    std::map<std::string, Id> routes;
};

struct TreeRow {
    Id id;
    unsigned depth;
    std::uint16_t continuing;
    bool last;
    bool contains_active;
};

inline constexpr unsigned indent_columns = 12;

std::string web_url(std::string_view input);
std::string hostname(std::string_view url);
std::string origin(std::string_view url);
std::string address_url(std::string_view input, std::string_view search_url);
std::string fold(std::string_view value);
bool fixture_url(std::string_view value);

// Throws if a stored session cannot be loaded without losing or misrouting records.
void validate(const Session& data);
Session make_fixture(std::size_t tabs);

class Model {
public:
    explicit Model(Session initial = {});

    const Session& data() const { return data_; }
    Id active_space() const { return data_.active_space; }
    const Space& space() const { return data_.spaces.at(active_space()); }
    const Item* item(Id id) const;
    bool belongs(Id id, Id space_id) const;
    std::optional<Id> routed_space(std::string_view url) const;
    Id route(std::string_view url) const;

    Id new_profile(std::string name);
    Id new_space(std::string name, Id profile = default_profile);
    bool switch_space(Id id);
    bool assign_profile(Id space, Id profile);
    void set_route(std::string host, Id space);
    void set_scroll(double scroll);
    void set_sidebar_visible(bool visible) { data_.sidebar_visible = visible; }
    void set_little_explore(bool enabled) { data_.little_explore = enabled; }
    bool set_search_url(std::string value);
    void set_keep_essentials(bool keep) { data_.keep_essentials = keep; }
    void set_shared_essentials(bool share);

    Id add_tab(Id space, std::string url, std::string title = {}, Id parent = 0);
    Id add_folder(Id space, std::string title, Id parent = 0);
    Id add_pin(Id space, Kind kind, std::string url, std::string title = {});
    Id pin_tab(Id id, Kind kind);
    Id add_bookmark(Id profile, std::string url, std::string title = {});
    bool select(Id id);
    void reveal(Id id);
    void toggle_folder(Id id);
    void toggle_awake(Id id);
    bool rename(Id id, std::string name);
    void update_tab(Id id, std::string url, std::string title);
    void remove(const std::vector<Id>& ids, bool branch = false);
    void archive(const std::vector<Id>& ids);
    bool move(const std::vector<Id>& ids, Id space, Id parent, bool copy);
    void unpin(Id id);
    bool undo();

    std::vector<Id> pins(Kind kind) const;
    std::vector<TreeRow> tree() const;
    std::vector<Id> search(std::string_view query, std::size_t limit) const;
    void import_session(const Session& imported);

private:
    struct Edit {
        std::map<Id, std::optional<Item>> before;
        std::map<Id, Id> selection;
    };

    using Children = std::map<Id, std::vector<const Item*>>;
    Children children(Id space) const;
    void remember(Edit& edit, Id id) const;
    void finish(Edit edit);
    void repair_selection();
    bool valid_parent(Id parent, Id space) const;
    Id add(Kind kind, Id scope, Id parent, std::string url, std::string title);

    Session data_;
    std::deque<Edit> undo_;
};

} // namespace explorer
