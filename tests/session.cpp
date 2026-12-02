// SPDX-License-Identifier: GPL-3.0-or-later
#include "session.hpp"
#include "store.hpp"

#include <glib.h>

#include <algorithm>
#include <filesystem>
#include <stdexcept>

using namespace explorer;

static void tree_and_undo() {
    Model model;
    auto root = model.add_folder(2, "Research");
    auto sub = model.add_folder(2, "Articles", root);
    auto first = model.add_tab(2, "https://example.org/", "Source A", sub);
    auto second = model.add_tab(2, "https://example.org/", "Source B", sub);
    g_assert_true(first != second);
    g_assert_true(model.select(first));
    auto rows = model.tree();
    g_assert_cmpuint(rows.size(), ==, 4);
    g_assert_cmpuint(rows[2].depth, ==, 2);
    g_assert_true(rows[0].contains_active);
    model.toggle_folder(root);
    g_assert_cmpuint(model.tree().size(), ==, 1);
    g_assert_true(model.tree().front().contains_active);
    model.reveal(second);
    model.remove({sub});
    g_assert_cmpint(model.item(first)->parent, ==, root);
    g_assert_true(model.undo());
    g_assert_cmpint(model.item(first)->parent, ==, sub);
    model.remove({root}, true);
    g_assert_null(model.item(first));
    g_assert_true(model.undo());
    g_assert_cmpint(model.space().selected, ==, first);
    model.archive({second});
    g_assert_cmpuint(model.tree().size(), ==, 3);
    model.remove({root}, true);
    g_assert_nonnull(model.item(second));
    g_assert_cmpint(model.item(second)->parent, ==, 0);
    g_assert_true(model.undo());
    model.archive({second});
    g_assert_cmpint(model.item(second)->parent, ==, sub);
    validate(model.data());
}

static void profiles_and_pins() {
    Model model;
    auto work_profile = model.new_profile("Work");
    auto work = model.new_space("Work", work_profile);
    auto personal_pin = model.add_pin(2, Kind::browser_pin, "https://example.org/", "Personal mail");
    auto work_pin = model.add_pin(work, Kind::browser_pin, "https://example.org/", "Work mail");
    model.switch_space(work);
    g_assert_true(model.pins(Kind::browser_pin) == std::vector<Id>{work_pin});
    g_assert_false(model.belongs(personal_pin, work));
    model.set_shared_essentials(true);
    auto shared = model.pins(Kind::browser_pin);
    g_assert_cmpuint(shared.size(), ==, 1);
    g_assert_true(model.belongs(shared.front(), work));
    g_assert_true(model.belongs(shared.front(), 2));
    model.remove({shared.front()});
    model.set_shared_essentials(false);
    g_assert_true(model.pins(Kind::browser_pin) == std::vector<Id>{work_pin});
    model.switch_space(2);
    g_assert_true(model.pins(Kind::browser_pin) == std::vector<Id>{personal_pin});
    model.set_shared_essentials(true);
    g_assert_true(model.pins(Kind::browser_pin).empty());
    model.set_shared_essentials(false);
    g_assert_false(model.data().keep_essentials);
    model.set_route("Example.Org", work);
    g_assert_cmpint(model.route("https://project.example.org/"), ==, work);
    g_assert_true(model.routed_space("https://project.example.org/") == work);
    g_assert_cmpint(model.route("https://evil-example.org/"), ==, 2);
    model.set_route("[::1]", work);
    g_assert_true(model.routed_space("http://[::1]:8000/") == work);
    g_assert_false(model.move({personal_pin}, work, 0, false));
    auto folder = model.add_folder(2, "Folder");
    auto child = model.add_folder(2, "Child", folder);
    auto tab = model.add_tab(2, "https://example.org/", {}, child);
    g_assert_false(model.move({folder}, 2, child, false));
    g_assert_true(model.move({folder, tab}, work, 0, true));
    g_assert_true(model.belongs(tab, 2));
    g_assert_true(model.undo());
    g_assert_true(model.move({folder}, work, 0, false));
    g_assert_true(model.belongs(tab, work));
    g_assert_true(model.undo());
    g_assert_true(model.belongs(tab, 2));
    model.select(tab);
    auto pin = model.pin_tab(tab, Kind::space_pin);
    g_assert_cmpint(model.space().selected, ==, pin);
    g_assert_true(model.undo());
    g_assert_cmpint(model.space().selected, ==, tab);
    g_assert_null(model.item(pin));
    validate(model.data());
}

static void deep_tree() {
    Model model;
    Id parent = 0;
    Id root = 0;
    for (unsigned i = 0; i < 1500; ++i) {
        parent = model.add_folder(2, "Nested folder", parent);
        if (i == 0)
            root = parent;
    }
    auto tab = model.add_tab(2, "https://example.org/", {}, parent);
    model.select(tab);
    g_assert_cmpuint(model.tree().back().depth, ==, 1500);
    validate(model.data());
    auto cyclic = model.data();
    cyclic.items.at(root).parent = parent;
    bool rejected = false;
    try {
        validate(cyclic);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    g_assert_true(rejected);
}

static void storage() {
    GError* error = nullptr;
    auto* directory = g_dir_make_tmp("explorer-session-XXXXXX", &error);
    g_assert_no_error(error);
    auto path = std::filesystem::path(directory);
    g_free(directory);
    auto file = path / "session.sqlite3";
    auto backup = path / "backup.explorer";
    auto fixture = make_fixture(10000);
    {
        SessionWriter writer(file);
        writer.queue(fixture);
        fixture.keep_essentials = true;
        writer.queue(fixture);
        writer.flush();
        g_assert_true(writer.error().empty());
    }
    auto restored = load_session(file);
    g_assert_true(restored.keep_essentials);
    g_assert_cmpuint(restored.items.size(), ==, fixture.items.size());
    g_assert_true(restored.items.contains(restored.spaces.at(2).selected));
    export_session(backup, restored);
    bool refused = false;
    try {
        export_session(backup, restored);
    } catch (const std::system_error&) {
        refused = true;
    }
    g_assert_true(refused);
    Model model(std::move(restored));
    model.import_session(load_session(backup));
    g_assert_cmpuint(model.data().items.size(), ==, fixture.items.size() * 2);
    g_assert_cmpuint(model.search("Fixture tab 10000", 20).size(), ==, 2);
    std::filesystem::remove_all(path);
}

static void url_validation() {
    g_assert_true(web_url("https://example.org:8443/path").starts_with("https://"));
    g_assert_true(web_url("https://trusted.org@evil.org").empty());
    g_assert_true(web_url("file:///etc/passwd").empty());
    g_assert_true(web_url("javascript:alert(1)").empty());
    g_assert_true(web_url("https://example.org\\@evil.org").empty());
    g_assert_true(origin("https://EXAMPLE.org:8443/path") == "https://example.org:8443");
    g_assert_true(address_url("example.org", "https://search.example/?q=%s") == "https://example.org");
    g_assert_true(address_url("read news", "https://search.example/?q=%s") ==
                  "https://search.example/?q=read%20news");
    g_assert_true(address_url("read news", "https://%s.example/").empty());
    g_assert_true(address_url("file:///tmp/test", "https://search.example/?q=%s").empty());
}

int main(int argc, char** argv) {
    g_test_init(&argc, &argv, nullptr);
    g_test_add_func("/explorer/tree-and-undo", tree_and_undo);
    g_test_add_func("/explorer/profiles-and-pins", profiles_and_pins);
    g_test_add_func("/explorer/deep-tree", deep_tree);
    g_test_add_func("/explorer/storage", storage);
    g_test_add_func("/explorer/url-validation", url_validation);
    return g_test_run();
}
