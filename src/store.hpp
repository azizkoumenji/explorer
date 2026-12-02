// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "session.hpp"

#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <thread>

namespace explorer {

Session load_session(const std::filesystem::path& file);
void save_session(const std::filesystem::path& file, const Session& session);
void export_session(const std::filesystem::path& file, const Session& session);

class SessionWriter {
public:
    explicit SessionWriter(std::filesystem::path file);
    ~SessionWriter();
    SessionWriter(const SessionWriter&) = delete;
    SessionWriter& operator=(const SessionWriter&) = delete;

    void queue(const Session& session);
    std::string error() const;
    void flush();

private:
    void run();

    std::filesystem::path file_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::optional<Session> pending_;
    std::string error_;
    bool writing_ = false;
    bool stopping_ = false;
    std::thread thread_;
};

} // namespace explorer
