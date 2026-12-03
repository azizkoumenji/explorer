// SPDX-License-Identifier: GPL-3.0-or-later
#include "browser.hpp"
#include "widgets.hpp"

#include <charconv>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

struct Application {
    std::filesystem::path state;
    std::unique_ptr<explorer::Browser> browser;
    std::int64_t started;
    bool benchmark = false;
    bool failed = false;
    int lock = -1;

    ~Application() {
        browser.reset();
        if (lock >= 0)
            close(lock);
    }

    explorer::Browser& get(GtkApplication* app) {
        if (!browser) {
            std::filesystem::create_directories(state);
            lock = open((state / "session.lock").c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
            if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) < 0)
                throw std::runtime_error("Explorer could not lock its session directory.");
            auto file = state / "session.sqlite3";
            auto present = std::filesystem::exists(file);
            if (benchmark && !present)
                throw std::runtime_error("Create an isolated fixture with --seed-fixture before benchmarking.");
            auto session = present ? explorer::load_session(file) : explorer::Session{};
            browser = std::make_unique<explorer::Browser>(app, file, std::move(session), benchmark, started);
        }
        return *browser;
    }
};

std::size_t count(std::string_view value) {
    std::size_t result = 0;
    auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || result > 100000)
        throw std::runtime_error("The fixture count must be between 0 and 100000.");
    return result;
}

} // namespace

int main(int argc, char* argv[]) {
    umask(0077);
    Application state;
    state.started = g_get_monotonic_time();
    state.state = std::filesystem::path(g_get_user_state_dir()) / "explorer";
    bool isolated = false;
    std::vector<char*> arguments{argv[0]};
    try {
        if (argc > 1 && std::string_view(argv[1]) == "--seed-fixture") {
            if (argc != 4)
                throw std::runtime_error("Usage: explorer --seed-fixture TAB_COUNT STATE_DIRECTORY");
            std::filesystem::path directory(argv[3]);
            std::filesystem::create_directories(directory);
            auto session = explorer::make_fixture(count(argv[2]));
            explorer::export_session(directory / "session.sqlite3", session);
            return 0;
        }
        for (int i = 1; i < argc; ++i) {
            std::string_view option(argv[i]);
            constexpr std::string_view path = "--state-dir=";
            if (option.starts_with(path)) {
                if (option.size() == path.size())
                    throw std::runtime_error("--state-dir requires a directory.");
                state.state = std::filesystem::absolute(option.substr(path.size()));
                isolated = true;
            } else if (option == "--benchmark") {
                state.benchmark = true;
            } else {
                arguments.push_back(argv[i]);
            }
        }
        if (state.benchmark && !isolated)
            throw std::runtime_error("--benchmark requires an isolated --state-dir.");
    } catch (const std::exception& error) {
        g_printerr("Explorer: %s\n", error.what());
        return 2;
    }
    arguments.push_back(nullptr);
    auto flags = static_cast<GApplicationFlags>(G_APPLICATION_HANDLES_OPEN |
                                                (isolated ? G_APPLICATION_NON_UNIQUE : 0));
    auto* app = GTK_APPLICATION(adw_application_new("io.github.azizkoumenji.Explorer", flags));
    g_signal_connect(app, "startup", reinterpret_cast<GCallback>(+[](GtkApplication* app, gpointer) {
        explorer::follow_system_appearance(app);
    }), nullptr);
    g_signal_connect(app, "activate", reinterpret_cast<GCallback>(+[](GtkApplication* app, gpointer data) {
        auto& state = *static_cast<Application*>(data);
        try {
            state.get(app).present();
        } catch (const std::exception& error) {
            state.failed = true;
            g_printerr("Explorer: %s\n", error.what());
            g_application_quit(G_APPLICATION(app));
        }
    }), &state);
    g_signal_connect(app, "open", reinterpret_cast<GCallback>(+[](GtkApplication* app, GFile** files,
                                                                  int length, const char*, gpointer data) {
        auto& state = *static_cast<Application*>(data);
        try {
            for (int i = 0; i < length; ++i) {
                auto uri = std::unique_ptr<char, decltype(&g_free)>(g_file_get_uri(files[i]), g_free);
                if (uri)
                    state.get(app).open_external(uri.get());
            }
        } catch (const std::exception& error) {
            state.failed = true;
            g_printerr("Explorer: %s\n", error.what());
            g_application_quit(G_APPLICATION(app));
        }
    }), &state);
    auto result = g_application_run(G_APPLICATION(app), arguments.size() - 1, arguments.data());
    state.browser.reset();
    g_object_unref(app);
    return state.failed ? 1 : result;
}
