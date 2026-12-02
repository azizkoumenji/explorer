// SPDX-License-Identifier: GPL-3.0-or-later
#include "session.hpp"

#include <glib.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace explorer {
namespace {

std::string trim(std::string_view input) {
    auto first = input.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos)
        return {};
    return std::string(input.substr(first, input.find_last_not_of(" \t\r\n") - first + 1));
}

bool text_ok(std::string_view value, std::size_t maximum) {
    return value.size() <= maximum && value.find('\0') == std::string_view::npos &&
           g_utf8_validate(value.data(), value.size(), nullptr);
}

GUri* parse_web(std::string_view value) {
    if (value.empty() || !text_ok(value, 16384) ||
        value.find_first_of("\\ \r\n\t") != std::string_view::npos)
        return nullptr;
    auto* uri = g_uri_parse(std::string(value).c_str(), G_URI_FLAGS_ENCODED, nullptr);
    if (!uri)
        return nullptr;
    const char* parsed_scheme = g_uri_get_scheme(uri);
    std::string_view scheme = parsed_scheme ? parsed_scheme : "";
    const char* host = g_uri_get_host(uri);
    if ((scheme != "http" && scheme != "https") || !host || !*host ||
        g_uri_get_userinfo(uri)) {
        g_uri_unref(uri);
        return nullptr;
    }
    return uri;
}

bool allowed_url(std::string_view value) {
    return fixture_url(value) || !web_url(value).empty();
}

bool search_template_ok(std::string_view value) {
    auto slot = value.find("%s");
    if (slot == std::string_view::npos || value.find("%s", slot + 2) != std::string_view::npos)
        return false;
    auto test = std::string(value);
    test.replace(slot, 2, "explorer");
    auto url = web_url(test);
    return url.starts_with("https://") && slot >= origin(url).size();
}

bool older(const Item* left, const Item* right) {
    return std::pair(left->order, left->id) < std::pair(right->order, right->id);
}

const Item* find_item(const Session& data, Id id) {
    auto it = data.items.find(id);
    return it == data.items.end() ? nullptr : &it->second;
}

bool selectable(const Session& data, const Space& space, Id id) {
    const auto* item = find_item(data, id);
    if (!item || item->archived)
        return false;
    switch (item->kind) {
    case Kind::tab:
    case Kind::space_pin:
        return item->scope == space.id;
    case Kind::browser_pin:
        return item->scope == (data.shared_essentials ? 0 : space.profile);
    default:
        return false;
    }
}

} // namespace

std::string fold(std::string_view value) {
    if (value.empty())
        return {};
    auto* folded = g_utf8_casefold(value.data(), value.size());
    std::string result(folded);
    g_free(folded);
    return result;
}

std::string web_url(std::string_view input) {
    auto* uri = parse_web(input);
    if (!uri)
        return {};
    auto* text = g_uri_to_string(uri);
    std::string result(text);
    g_free(text);
    g_uri_unref(uri);
    return result;
}

std::string hostname(std::string_view url) {
    auto* uri = parse_web(url);
    if (!uri)
        return {};
    auto* ascii = g_hostname_to_ascii(g_uri_get_host(uri));
    auto host = ascii ? fold(ascii) : std::string{};
    g_free(ascii);
    g_uri_unref(uri);
    if (host.ends_with('.'))
        host.pop_back();
    return host;
}

std::string origin(std::string_view url) {
    auto* uri = parse_web(url);
    if (!uri)
        return {};
    auto host = hostname(url);
    if (host.find(':') != std::string::npos)
        host = "[" + host + "]";
    std::string result = std::string(g_uri_get_scheme(uri)) + "://" + host;
    if (g_uri_get_port(uri) >= 0)
        result += ":" + std::to_string(g_uri_get_port(uri));
    g_uri_unref(uri);
    return result;
}

bool fixture_url(std::string_view url) {
    constexpr std::string_view prefix = "explorer://fixture/";
    if (!url.starts_with(prefix))
        return false;
    auto fixture = url.substr(prefix.size());
    return !fixture.empty() && fixture.size() <= 80 &&
           fixture.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-") == std::string::npos;
}

std::string address_url(std::string_view input, std::string_view search_url) {
    auto value = trim(input);
    if (value.empty() || !text_ok(value, 8000))
        return {};
    if (fixture_url(value))
        return value;
    if (auto url = web_url(value); !url.empty())
        return url;
    if (value.find("://") != std::string::npos)
        return {};
    if (value.find_first_of(" \t\r\n") == std::string::npos) {
        auto host = value.substr(0, value.find_first_of("/?#:"));
        if (host.find('.') != std::string::npos || host == "localhost" || value.starts_with('['))
            return web_url("https://" + value);
        if (value.find(':') != std::string::npos)
            return {};
    }
    if (!search_template_ok(search_url))
        return {};
    auto* encoded = g_uri_escape_string(value.c_str(), nullptr, false);
    std::string url(search_url);
    url.replace(url.find("%s"), 2, encoded);
    g_free(encoded);
    return web_url(url);
}

void validate(const Session& data) {
    auto require = [](bool condition) {
        if (!condition)
            throw std::runtime_error("Explorer session contains an invalid record.");
    };
    require(data.profiles.contains(default_profile) && data.spaces.contains(data.active_space) &&
            data.next_id > 2 && data.next_id < std::numeric_limits<Id>::max() - 1000000 &&
            search_template_ok(data.search_url));
    std::set<Id> ids;
    auto check_id = [&](Id id, Id value) {
        require(id > 0 && id < data.next_id && id == value && ids.insert(id).second);
    };
    for (const auto& [id, profile] : data.profiles) {
        check_id(id, profile.id);
        require(!profile.name.empty() && text_ok(profile.name, 512));
    }
    for (const auto& [id, space] : data.spaces) {
        check_id(id, space.id);
        require(data.profiles.contains(space.profile) && !space.name.empty() &&
                text_ok(space.name, 512) && std::isfinite(space.scroll) && space.scroll >= 0 &&
                (space.selected == 0 || selectable(data, space, space.selected)));
    }
    for (const auto& [host, space] : data.routes) {
        auto authority = host.find(':') == std::string::npos ? host : "[" + host + "]";
        require(!host.empty() && hostname("https://" + authority) == host &&
                data.spaces.contains(space));
    }
    std::unordered_map<Id, bool> checked;
    checked.reserve(data.items.size());
    for (const auto& [id, item] : data.items) {
        check_id(id, item.id);
        require(item.order > 0 && item.order < data.next_id && text_ok(item.title, 2048));
        switch (item.kind) {
        case Kind::tab:
        case Kind::folder:
        case Kind::space_pin:
            require(data.spaces.contains(item.scope));
            break;
        case Kind::browser_pin:
            require(item.scope == 0 || data.profiles.contains(item.scope));
            break;
        case Kind::bookmark:
            require(data.profiles.contains(item.scope));
            break;
        default:
            require(false);
        }
        require(!item.archived || item.kind == Kind::tab);
        require(item.kind == Kind::folder ? item.url.empty() : allowed_url(item.url));
        if (!item.parent)
            continue;
        require(item.kind == Kind::tab || item.kind == Kind::folder);
        std::vector<Id> path;
        const Item* cursor = &item;
        while (cursor && cursor->parent) {
            if (auto it = checked.find(cursor->id); it != checked.end()) {
                require(it->second);
                break;
            }
            checked.emplace(cursor->id, false);
            path.push_back(cursor->id);
            const auto* parent = find_item(data, cursor->parent);
            require(parent && parent->kind == Kind::folder && parent->scope == cursor->scope);
            cursor = parent;
        }
        for (Id visited : path)
            checked.at(visited) = true;
    }
}

Model::Model(Session initial) : data_(std::move(initial)) {
    validate(data_);
}

const Item* Model::item(Id id) const {
    return find_item(data_, id);
}

bool Model::belongs(Id id, Id space_id) const {
    auto it = data_.spaces.find(space_id);
    return it != data_.spaces.end() && selectable(data_, it->second, id);
}

std::optional<Id> Model::routed_space(std::string_view url) const {
    auto host = hostname(url);
    while (!host.empty()) {
        if (auto match = data_.routes.find(host); match != data_.routes.end())
            return match->second;
        auto dot = host.find('.');
        if (dot == std::string::npos)
            break;
        host.erase(0, dot + 1);
    }
    return std::nullopt;
}

Id Model::route(std::string_view url) const {
    if (auto matched = routed_space(url))
        return *matched;
    for (const auto& [id, space] : data_.spaces)
        if (space.profile == default_profile)
            return id;
    return 0;
}

Id Model::new_profile(std::string name) {
    if (name.empty() || !text_ok(name, 512))
        return 0;
    Id id = data_.next_id++;
    data_.profiles.emplace(id, Profile{id, std::move(name)});
    return id;
}

Id Model::new_space(std::string name, Id profile) {
    if (name.empty() || !text_ok(name, 512) || !data_.profiles.contains(profile))
        return 0;
    Id id = data_.next_id++;
    data_.spaces.emplace(id, Space{id, profile, std::move(name)});
    return id;
}

bool Model::switch_space(Id id) {
    if (!data_.spaces.contains(id))
        return false;
    data_.active_space = id;
    return true;
}

bool Model::assign_profile(Id id, Id profile) {
    if (!data_.spaces.contains(id) || !data_.profiles.contains(profile))
        return false;
    data_.spaces.at(id).profile = profile;
    repair_selection();
    return true;
}

void Model::set_route(std::string host, Id space) {
    host = trim(host);
    if (host.find_first_of("/?#@") != std::string::npos)
        return;
    host = hostname("https://" + host);
    if (!host.empty() && data_.spaces.contains(space))
        data_.routes[host] = space;
}

void Model::set_scroll(double scroll) {
    if (std::isfinite(scroll) && scroll >= 0)
        data_.spaces.at(active_space()).scroll = scroll;
}

bool Model::set_search_url(std::string value) {
    if (!search_template_ok(value))
        return false;
    data_.search_url = std::move(value);
    return true;
}

void Model::set_shared_essentials(bool share) {
    if (share == data_.shared_essentials)
        return;
    if (share && !data_.shared_catalog_initialized) {
        std::vector<const Item*> source;
        for (const auto& [id, pin] : data_.items) {
            if (pin.kind == Kind::browser_pin && pin.scope == default_profile)
                source.push_back(&pin);
        }
        std::ranges::sort(source, older);
        for (const auto* pin : source)
            add(Kind::browser_pin, 0, 0, pin->url, pin->title);
        data_.shared_catalog_initialized = true;
    }
    data_.shared_essentials = share;
    repair_selection();
}

bool Model::valid_parent(Id parent_id, Id space_id) const {
    const auto* parent = item(parent_id);
    return data_.spaces.contains(space_id) &&
           (!parent_id || (parent && parent->kind == Kind::folder && parent->scope == space_id));
}

Id Model::add(Kind kind, Id scope, Id parent, std::string url, std::string title) {
    if (!text_ok(title, 2048) || (kind != Kind::folder && !allowed_url(url)))
        return 0;
    if (title.empty())
        title = kind == Kind::folder ? "New Folder" : hostname(url);
    if (title.empty())
        title = url;
    Id id = data_.next_id++;
    data_.items.emplace(id, Item{id, kind, scope, parent, id, std::move(title),
                                std::move(url), kind == Kind::folder});
    return id;
}

Id Model::add_tab(Id space_id, std::string url, std::string title, Id parent) {
    if (!valid_parent(parent, space_id))
        return 0;
    return add(Kind::tab, space_id, parent, std::move(url), std::move(title));
}

Id Model::add_folder(Id space_id, std::string title, Id parent) {
    if (!valid_parent(parent, space_id))
        return 0;
    return add(Kind::folder, space_id, parent, {}, std::move(title));
}

Id Model::add_pin(Id space_id, Kind kind, std::string url, std::string title) {
    auto it = data_.spaces.find(space_id);
    if (it == data_.spaces.end() || (kind != Kind::space_pin && kind != Kind::browser_pin))
        return 0;
    Id scope = space_id;
    if (kind == Kind::browser_pin)
        scope = data_.shared_essentials ? 0 : it->second.profile;
    return add(kind, scope, 0, std::move(url), std::move(title));
}

Id Model::pin_tab(Id id, Kind kind) {
    const auto* tab = item(id);
    if (!tab || tab->kind != Kind::tab || !belongs(id, active_space()))
        return 0;
    bool selected = space().selected == id;
    Id pinned = add_pin(active_space(), kind, tab->url, tab->title);
    if (!pinned)
        return 0;
    auto& pin = data_.items.at(pinned);
    pin.awake = tab->awake;
    Edit edit;
    remember(edit, id);
    edit.before.emplace(pinned, std::nullopt);
    data_.items.erase(id);
    finish(std::move(edit));
    if (selected)
        select(pinned);
    return pinned;
}

Id Model::add_bookmark(Id profile, std::string url, std::string title) {
    if (!data_.profiles.contains(profile))
        return 0;
    return add(Kind::bookmark, profile, 0, std::move(url), std::move(title));
}

bool Model::select(Id id) {
    if (id && !belongs(id, active_space()))
        return false;
    data_.spaces.at(active_space()).selected = id;
    return true;
}

void Model::reveal(Id id) {
    const auto* current = item(id);
    while (current && current->parent) {
        auto& parent = data_.items.at(current->parent);
        parent.expanded = true;
        current = &parent;
    }
}

void Model::toggle_folder(Id id) {
    auto it = data_.items.find(id);
    if (it != data_.items.end() && it->second.kind == Kind::folder)
        it->second.expanded = !it->second.expanded;
}

void Model::toggle_awake(Id id) {
    auto it = data_.items.find(id);
    if (it != data_.items.end() && belongs(id, active_space()))
        it->second.awake = !it->second.awake;
}

bool Model::rename(Id id, std::string name) {
    auto it = data_.items.find(id);
    if (it == data_.items.end() || name.empty() || !text_ok(name, 2048))
        return false;
    it->second.title = std::move(name);
    return true;
}

void Model::update_tab(Id id, std::string url, std::string title) {
    auto it = data_.items.find(id);
    if (it == data_.items.end() || it->second.kind != Kind::tab || !allowed_url(url))
        return;
    it->second.url = std::move(url);
    if (!title.empty() && text_ok(title, 2048))
        it->second.title = std::move(title);
}

Model::Children Model::children(Id space_id) const {
    Children children;
    for (const auto& [id, item] : data_.items)
        if (item.scope == space_id && (item.kind == Kind::tab || item.kind == Kind::folder) &&
            !item.archived)
            children[item.parent].push_back(&item);
    for (auto& [parent, siblings] : children)
        std::ranges::sort(siblings, older);
    return children;
}

void Model::remember(Edit& edit, Id id) const {
    if (const auto* current = item(id))
        edit.before.try_emplace(id, *current);
}

void Model::finish(Edit edit) {
    if (edit.before.empty())
        return;
    for (const auto& [id, space] : data_.spaces)
        edit.selection[id] = space.selected;
    repair_selection();
    undo_.push_back(std::move(edit));
    if (undo_.size() > 16)
        undo_.pop_front();
}

void Model::repair_selection() {
    for (auto& [id, space] : data_.spaces)
        if (space.selected && !belongs(space.selected, id))
            space.selected = 0;
}

void Model::remove(const std::vector<Id>& ids, bool branch) {
    Edit edit;
    std::set<Id> removed;
    for (Id id : ids)
        if (item(id))
            removed.insert(id);
    // Include archived children so that they retain a valid reopen location.
    std::unordered_multimap<Id, Id> children;
    for (const auto& [id, candidate] : data_.items)
        if (candidate.parent)
            children.emplace(candidate.parent, id);
    if (branch) {
        std::vector<Id> pending(removed.begin(), removed.end());
        while (!pending.empty()) {
            auto [first, last] = children.equal_range(pending.back());
            pending.pop_back();
            for (; first != last; ++first)
                if (!data_.items.at(first->second).archived && removed.insert(first->second).second)
                    pending.push_back(first->second);
        }
    }
    for (auto& [id, candidate] : data_.items) {
        if (removed.contains(id) || !removed.contains(candidate.parent))
            continue;
        remember(edit, id);
        do {
            candidate.parent = data_.items.at(candidate.parent).parent;
        } while (removed.contains(candidate.parent));
    }
    for (Id id : removed) {
        remember(edit, id);
        data_.items.erase(id);
    }
    finish(std::move(edit));
}

void Model::archive(const std::vector<Id>& ids) {
    Edit edit;
    for (Id id : ids) {
        auto it = data_.items.find(id);
        if (it != data_.items.end() && it->second.kind == Kind::tab) {
            remember(edit, id);
            it->second.archived = !it->second.archived;
        }
    }
    finish(std::move(edit));
}

bool Model::move(const std::vector<Id>& ids, Id destination, Id parent, bool copy) {
    if (!valid_parent(parent, destination))
        return false;
    std::set<Id> requested;
    for (Id id : ids) {
        const auto* entry = item(id);
        if (!entry || (entry->kind != Kind::folder && entry->kind != Kind::tab))
            return false;
        requested.insert(id);
    }
    for (const auto* cursor = item(parent); cursor; cursor = item(cursor->parent))
        if (requested.contains(cursor->id))
            return false;
    std::map<Id, std::vector<const Item*>> children;
    for (const auto& [id, entry] : data_.items)
        if (entry.parent)
            children[entry.parent].push_back(&entry);
    for (auto& [id, descendants] : children)
        std::ranges::sort(descendants, older);
    std::vector<const Item*> roots;
    for (Id id : requested) {
        auto* cursor = item(item(id)->parent);
        while (cursor && !requested.contains(cursor->id))
            cursor = item(cursor->parent);
        if (!cursor)
            roots.push_back(item(id));
    }
    std::ranges::sort(roots, older);
    std::vector<std::pair<Id, Id>> pending;
    for (auto it = roots.rbegin(); it != roots.rend(); ++it)
        pending.emplace_back((*it)->id, parent);
    Edit edit;
    while (!pending.empty()) {
        auto [id, target_parent] = pending.back();
        pending.pop_back();
        auto& original = data_.items.at(id);
        Id moved = id;
        if (copy) {
            auto duplicate = original;
            moved = data_.next_id++;
            duplicate.id = moved;
            duplicate.order = moved;
            duplicate.scope = destination;
            duplicate.parent = target_parent;
            data_.items.emplace(moved, std::move(duplicate));
            edit.before.emplace(moved, std::nullopt);
        } else {
            remember(edit, id);
            if (requested.contains(id))
                original.order = data_.next_id++;
            original.scope = destination;
            original.parent = target_parent;
        }
        if (auto found = children.find(id); found != children.end()) {
            const auto& descendants = found->second;
            for (auto it = descendants.rbegin(); it != descendants.rend(); ++it)
                pending.emplace_back((*it)->id, moved);
        }
    }
    finish(std::move(edit));
    return !requested.empty();
}

void Model::unpin(Id id) {
    const auto* pin = item(id);
    if (!pin || !belongs(id, active_space()) ||
        (pin->kind != Kind::space_pin && pin->kind != Kind::browser_pin))
        return;
    Edit edit;
    remember(edit, id);
    Id tab = add_tab(active_space(), pin->url, pin->title);
    edit.before.emplace(tab, std::nullopt);
    data_.items.erase(id);
    bool was_selected = space().selected == id;
    finish(std::move(edit));
    if (was_selected)
        select(tab);
}

bool Model::undo() {
    if (undo_.empty())
        return false;
    Edit edit = std::move(undo_.back());
    undo_.pop_back();
    for (auto& [id, value] : edit.before) {
        if (value)
            data_.items.insert_or_assign(id, std::move(*value));
        else
            data_.items.erase(id);
    }
    for (auto [id, selected] : edit.selection)
        if (data_.spaces.contains(id))
            data_.spaces.at(id).selected = selected;
    repair_selection();
    return true;
}

std::vector<Id> Model::pins(Kind kind) const {
    std::vector<const Item*> matches;
    auto scope = kind == Kind::browser_pin ? (data_.shared_essentials ? 0 : space().profile)
                                          : active_space();
    for (const auto& [id, item] : data_.items)
        if (item.kind == kind && item.scope == scope)
            matches.push_back(&item);
    std::ranges::sort(matches, older);
    std::vector<Id> ids;
    ids.reserve(matches.size());
    for (auto* item : matches)
        ids.push_back(item->id);
    return ids;
}

std::vector<TreeRow> Model::tree() const {
    auto grouped = children(active_space());
    struct Level {
        const std::vector<const Item*>* siblings;
        std::size_t next;
        std::uint16_t continuing;
    };
    std::set<Id> active_path;
    for (auto* ancestor = item(space().selected); ancestor && ancestor->parent;) {
        active_path.insert(ancestor->parent);
        ancestor = item(ancestor->parent);
    }
    std::vector<TreeRow> rows;
    if (!grouped.contains(0))
        return rows;
    rows.reserve(data_.items.size());
    std::vector<Level> stack{{&grouped.at(0), 0, 0}};
    while (!stack.empty()) {
        auto& level = stack.back();
        if (level.next == level.siblings->size()) {
            stack.pop_back();
            continue;
        }
        const auto* item = level.siblings->at(level.next++);
        bool last = level.next == level.siblings->size();
        auto depth = static_cast<unsigned>(stack.size() - 1);
        rows.push_back({item->id, depth, level.continuing, last, active_path.contains(item->id)});
        if (item->kind == Kind::folder && item->expanded && grouped.contains(item->id)) {
            std::uint16_t mask = level.continuing;
            if (depth < indent_columns && !last)
                mask |= 1u << depth;
            stack.push_back({&grouped.at(item->id), 0, mask});
        }
    }
    return rows;
}

std::vector<Id> Model::search(std::string_view query, std::size_t limit) const {
    auto term = fold(query);
    std::vector<Id> matches;
    for (const auto& [id, item] : data_.items) {
        if (matches.size() == limit)
            break;
        if (item.kind != Kind::tab && item.kind != Kind::folder)
            continue;
        if (item.archived)
            continue;
        if (term.empty() || fold(item.title).find(term) != std::string::npos ||
            fold(item.url).find(term) != std::string::npos)
            matches.push_back(id);
    }
    return matches;
}

void Model::import_session(const Session& imported) {
    validate(imported);
    Session result = data_;
    std::map<Id, Id> remapped{{0, 0}};
    auto remap = [&](Id id) {
        auto [it, inserted] = remapped.try_emplace(id, result.next_id);
        if (inserted)
            ++result.next_id;
        return it->second;
    };
    for (const auto& [id, profile] : imported.profiles) {
        auto new_id = remap(id);
        result.profiles.emplace(new_id, Profile{new_id, profile.name});
    }
    for (const auto& [id, space] : imported.spaces) {
        auto new_id = remap(id);
        result.spaces.emplace(new_id, Space{new_id, remapped.at(space.profile), space.name,
                                            remap(space.selected), space.scroll});
    }
    for (const auto& [domain, space] : imported.routes)
        result.routes.try_emplace(domain, remapped.at(space));
    std::vector<const Item*> ordered;
    ordered.reserve(imported.items.size());
    for (const auto& [id, item] : imported.items)
        ordered.push_back(&item);
    std::ranges::sort(ordered, older);
    for (const auto* item : ordered) {
        auto duplicate = *item;
        duplicate.id = remap(item->id);
        duplicate.order = result.next_id++;
        duplicate.parent = remap(item->parent);
        if (item->kind == Kind::browser_pin && item->scope == 0) {
            // Retain the imported catalog in the imported profiles.
            for (const auto& [profile_id, profile] : imported.profiles) {
                auto pin = duplicate;
                pin.id = profile_id == default_profile ? duplicate.id : result.next_id++;
                pin.scope = remapped.at(profile_id);
                result.items.emplace(pin.id, pin);
                for (const auto& [space_id, space] : imported.spaces) {
                    if (space.profile == profile_id && space.selected == item->id)
                        result.spaces.at(remapped.at(space_id)).selected = pin.id;
                }
            }
            continue;
        } else {
            duplicate.scope = remapped.at(item->scope);
        }
        result.items.emplace(duplicate.id, std::move(duplicate));
    }
    for (auto& [id, space] : result.spaces)
        if (!selectable(result, space, space.selected))
            space.selected = 0;
    validate(result);
    data_ = std::move(result);
}

Session make_fixture(std::size_t tabs) {
    Model model;
    Id research = model.new_space("Research");
    Id work = model.new_space("Work", model.new_profile("Work"));
    model.add_pin(2, Kind::browser_pin, "explorer://fixture/inbox", "Inbox");
    model.add_pin(2, Kind::browser_pin, "explorer://fixture/calendar", "Calendar");
    model.add_pin(2, Kind::space_pin, "explorer://fixture/reading", "Reading List");
    model.add_pin(work, Kind::browser_pin, "explorer://fixture/inbox", "Work Inbox");
    model.add_pin(research, Kind::space_pin, "explorer://fixture/notes", "Notes");
    model.select(model.add_tab(2, "explorer://fixture/start", "Welcome to Explorer"));
    auto reading = model.add_folder(2, "Reading");
    auto reference = model.add_folder(2, "References", reading);
    auto linux = model.add_folder(2, "Linux", reference);
    auto gn = model.add_folder(2, "Desktop", linux);
    for (std::size_t i = 0; i < tabs; ++i) {
        auto suffix = std::to_string(i + 1);
        Id destination = i % 10 == 1 ? work : i % 10 == 2 ? research : 2;
        Id parent = destination == 2 ? (i % 3 == 0 ? reading : gn) : 0;
        model.add_tab(destination, "explorer://fixture/tab-" + suffix, "Fixture tab " + suffix, parent);
    }
    return model.data();
}

} // namespace explorer
