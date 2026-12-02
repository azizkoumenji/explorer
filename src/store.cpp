// SPDX-License-Identifier: GPL-3.0-or-later
#include "store.hpp"

#include <sqlite3.h>

#include <cerrno>
#include <fcntl.h>
#include <stdexcept>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace explorer {
namespace {

class Database {
public:
    Database(const std::filesystem::path& file, int flags) {
        if (sqlite3_open_v2(file.c_str(), &db_, flags | SQLITE_OPEN_NOFOLLOW, nullptr) != SQLITE_OK) {
            std::string error = sqlite3_errmsg(db_);
            sqlite3_close(db_);
            throw std::runtime_error(error);
        }
        sqlite3_busy_timeout(db_, 2000);
        sqlite3_limit(db_, SQLITE_LIMIT_LENGTH, 1 << 20);
        if (sqlite3_db_config(db_, SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, nullptr) != SQLITE_OK) {
            sqlite3_close(db_);
            throw std::runtime_error("Cannot disable trusted schemas.");
        }
    }

    ~Database() { sqlite3_close(db_); }
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    sqlite3* get() const { return db_; }

    void exec(const char* sql) {
        if (sqlite3_exec(db_, sql, nullptr, nullptr, nullptr) != SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(db_));
    }

private:
    sqlite3* db_ = nullptr;
};

class Statement {
public:
    Statement(const Database& db, const char* sql) : db_(db.get()) {
        if (sqlite3_prepare_v2(db_, sql, -1, &statement_, nullptr) != SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(db_));
    }

    ~Statement() { sqlite3_finalize(statement_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void bind(int index, Id value) { check(sqlite3_bind_int64(statement_, index, value)); }
    void bind(int index, bool value) { check(sqlite3_bind_int(statement_, index, value)); }
    void bind(int index, double value) { check(sqlite3_bind_double(statement_, index, value)); }
    void bind(int index, const std::string& value) {
        check(sqlite3_bind_text(statement_, index, value.data(), value.size(), SQLITE_TRANSIENT));
    }

    bool next() {
        int result = sqlite3_step(statement_);
        if (result == SQLITE_ROW)
            return true;
        if (result != SQLITE_DONE)
            throw std::runtime_error(sqlite3_errmsg(db_));
        return false;
    }

    void insert() {
        if (next())
            throw std::runtime_error("Unexpected session query output.");
        check(sqlite3_reset(statement_));
        check(sqlite3_clear_bindings(statement_));
    }

    Id id(int column) const { return sqlite3_column_int64(statement_, column); }
    double real(int column) const { return sqlite3_column_double(statement_, column); }
    bool flag(int column) const { return id(column) != 0; }
    std::string string(int column) const {
        const auto* value = sqlite3_column_text(statement_, column);
        if (!value)
            throw std::runtime_error("Missing text in Explorer session.");
        return {reinterpret_cast<const char*>(value),
                static_cast<std::size_t>(sqlite3_column_bytes(statement_, column))};
    }

private:
    void check(int result) {
        if (result != SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(db_));
    }

    sqlite3* db_;
    sqlite3_stmt* statement_ = nullptr;
};

constexpr Id application_id = 0x4558504c; // EXPL
constexpr Id schema_version = 2;
constexpr std::size_t max_records = 500000;

Id pragma(const Database& db, const char* query) {
    Statement result(db, query);
    if (!result.next())
        throw std::runtime_error("Cannot read session format.");
    return result.id(0);
}

Id check_schema(const Database& db) {
    auto version = pragma(db, "PRAGMA user_version");
    if (pragma(db, "PRAGMA application_id") != application_id ||
        version < 1 || version > schema_version)
        throw std::runtime_error("Unsupported Explorer session format.");
    return version;
}

void create_schema(Database& db) {
    db.exec(R"SQL(
        PRAGMA application_id = 1163415628;
        PRAGMA user_version = 2;
        CREATE TABLE meta(
            next_id INTEGER NOT NULL, active_space INTEGER NOT NULL, shared INTEGER NOT NULL,
            keep INTEGER NOT NULL, sidebar INTEGER NOT NULL, little INTEGER NOT NULL,
            search_url TEXT NOT NULL, shared_initialized INTEGER NOT NULL
        ) STRICT;
        CREATE TABLE profiles(id INTEGER PRIMARY KEY, name TEXT NOT NULL) STRICT;
        CREATE TABLE spaces(
            id INTEGER PRIMARY KEY, profile INTEGER NOT NULL, name TEXT NOT NULL,
            selected INTEGER NOT NULL, scroll REAL NOT NULL
        ) STRICT;
        CREATE TABLE items(
            id INTEGER PRIMARY KEY, kind INTEGER NOT NULL, scope INTEGER NOT NULL,
            parent INTEGER NOT NULL, position INTEGER NOT NULL, title TEXT NOT NULL,
            url TEXT NOT NULL, expanded INTEGER NOT NULL, awake INTEGER NOT NULL,
            archived INTEGER NOT NULL
        ) STRICT;
        CREATE TABLE routes(host TEXT PRIMARY KEY, space INTEGER NOT NULL) STRICT;
    )SQL");
}

} // namespace

Session load_session(const std::filesystem::path& file) {
    Database db(file, SQLITE_OPEN_READONLY);
    auto version = check_schema(db);
    db.exec("BEGIN");
    Session result;
    Statement meta(db, version == 1 ? R"SQL(
        SELECT next_id, active_space, shared, keep, sidebar, little, search_url,
            shared OR EXISTS(SELECT 1 FROM items WHERE kind = 3 AND scope = 0) FROM meta
    )SQL" : R"SQL(
        SELECT next_id, active_space, shared, keep, sidebar, little, search_url, shared_initialized FROM meta
    )SQL");
    if (!meta.next())
        throw std::runtime_error("Missing Explorer session settings.");
    result.next_id = meta.id(0);
    result.active_space = meta.id(1);
    result.shared_essentials = meta.flag(2);
    result.keep_essentials = meta.flag(3);
    result.sidebar_visible = meta.flag(4);
    result.little_explore = meta.flag(5);
    result.search_url = meta.string(6);
    result.shared_catalog_initialized = meta.flag(7);
    if (meta.next())
        throw std::runtime_error("Duplicate Explorer session settings.");

    result.profiles.clear();
    Statement profiles(db, "SELECT id, name FROM profiles ORDER BY id");
    while (profiles.next()) {
        Id id = profiles.id(0);
        result.profiles.emplace(id, Profile{id, profiles.string(1)});
        if (result.profiles.size() > max_records)
            throw std::runtime_error("Too many profiles in the session.");
    }
    result.spaces.clear();
    Statement spaces(db, "SELECT id, profile, name, selected, scroll FROM spaces ORDER BY id");
    while (spaces.next()) {
        Id id = spaces.id(0);
        result.spaces.emplace(id, Space{id, spaces.id(1), spaces.string(2), spaces.id(3), spaces.real(4)});
        if (result.spaces.size() > max_records)
            throw std::runtime_error("Too many spaces in the session.");
    }
    Statement items(db, R"SQL(
        SELECT id, kind, scope, parent, position, title, url, expanded, awake, archived
        FROM items ORDER BY id
    )SQL");
    while (items.next()) {
        Id id = items.id(0);
        Id kind = items.id(1);
        if (kind < 0 || kind > static_cast<Id>(Kind::bookmark))
            throw std::runtime_error("Unsupported Explorer record type.");
        result.items.emplace(id, Item{id, static_cast<Kind>(kind), items.id(2), items.id(3), items.id(4),
                                      items.string(5), items.string(6), items.flag(7), items.flag(8),
                                      items.flag(9)});
        if (result.items.size() > max_records)
            throw std::runtime_error("Too many tabs and folders in the session.");
    }
    Statement routes(db, "SELECT host, space FROM routes ORDER BY host");
    while (routes.next()) {
        result.routes.emplace(routes.string(0), routes.id(1));
        if (result.routes.size() > max_records)
            throw std::runtime_error("Too many routes in the session.");
    }
    db.exec("COMMIT");
    validate(result);
    return result;
}

void save_session(const std::filesystem::path& file, const Session& session) {
    validate(session);
    Database db(file, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
    db.exec("BEGIN IMMEDIATE");
    if (pragma(db, "PRAGMA application_id") == 0 && pragma(db, "PRAGMA user_version") == 0)
        create_schema(db);
    else if (check_schema(db) == 1)
        db.exec("ALTER TABLE meta ADD COLUMN shared_initialized INTEGER NOT NULL DEFAULT 0; "
                "PRAGMA user_version = 2");
    db.exec("DELETE FROM routes; DELETE FROM items; DELETE FROM spaces; DELETE FROM profiles; DELETE FROM meta;");

    Statement meta(db, "INSERT INTO meta VALUES (?, ?, ?, ?, ?, ?, ?, ?)");
    meta.bind(1, session.next_id);
    meta.bind(2, session.active_space);
    meta.bind(3, session.shared_essentials);
    meta.bind(4, session.keep_essentials);
    meta.bind(5, session.sidebar_visible);
    meta.bind(6, session.little_explore);
    meta.bind(7, session.search_url);
    meta.bind(8, session.shared_catalog_initialized);
    meta.insert();
    Statement profiles(db, "INSERT INTO profiles VALUES (?, ?)");
    for (const auto& [id, profile] : session.profiles) {
        profiles.bind(1, id);
        profiles.bind(2, profile.name);
        profiles.insert();
    }
    Statement spaces(db, "INSERT INTO spaces VALUES (?, ?, ?, ?, ?)");
    for (const auto& [id, space] : session.spaces) {
        spaces.bind(1, id);
        spaces.bind(2, space.profile);
        spaces.bind(3, space.name);
        spaces.bind(4, space.selected);
        spaces.bind(5, space.scroll);
        spaces.insert();
    }
    Statement items(db, "INSERT INTO items VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    for (const auto& [id, item] : session.items) {
        items.bind(1, id);
        items.bind(2, static_cast<Id>(item.kind));
        items.bind(3, item.scope);
        items.bind(4, item.parent);
        items.bind(5, item.order);
        items.bind(6, item.title);
        items.bind(7, item.url);
        items.bind(8, item.expanded);
        items.bind(9, item.awake);
        items.bind(10, item.archived);
        items.insert();
    }
    Statement routes(db, "INSERT INTO routes VALUES (?, ?)");
    for (const auto& [host, space] : session.routes) {
        routes.bind(1, host);
        routes.bind(2, space);
        routes.insert();
    }
    db.exec("COMMIT");
}

void export_session(const std::filesystem::path& file, const Session& session) {
    int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0)
        throw std::system_error(errno, std::generic_category(), "Create Explorer backup");
    close(fd);
    try {
        save_session(file, session);
    } catch (...) {
        std::filesystem::remove(file);
        throw;
    }
}

SessionWriter::SessionWriter(std::filesystem::path file)
    : file_(std::move(file)), thread_([this] { run(); }) {}

SessionWriter::~SessionWriter() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
    }
    changed_.notify_all();
    thread_.join();
}

void SessionWriter::queue(const Session& session) {
    {
        std::lock_guard lock(mutex_);
        pending_ = session;
    }
    changed_.notify_one();
}

std::string SessionWriter::error() const {
    std::lock_guard lock(mutex_);
    return error_;
}

void SessionWriter::flush() {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return !writing_ && !pending_; });
}

void SessionWriter::run() {
    std::unique_lock lock(mutex_);
    while (true) {
        changed_.wait(lock, [this] { return pending_ || stopping_; });
        if (!pending_)
            return;
        auto snapshot = std::move(*pending_);
        pending_.reset();
        writing_ = true;
        lock.unlock();
        std::string error;
        try {
            save_session(file_, snapshot);
        } catch (const std::exception& failure) {
            error = failure.what();
        }
        lock.lock();
        writing_ = false;
        error_ = std::move(error);
        changed_.notify_all();
    }
}

} // namespace explorer
