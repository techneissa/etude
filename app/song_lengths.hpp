// SPDX-License-Identifier: GPL-3.0-or-later
// How long each song plays, for the phone page's list ("Inbox · 2 KB · 3:12"). The library already
// reads every song once on its worker thread (and again only when the file's size or time changes),
// so the library's own background threads keep the book up to date as songs are parsed and listed,
// and the upload server's request threads only look in it. No file is opened for a length, on a
// request thread or the frame thread, and a PDF or photo (never parsed) has none. No SDL.
#pragma once

#include <filesystem>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace etude::app {

class SongLibrary;

// Path (as the library lists it, '/' separated, normalised) to seconds.
using SongLengths = std::unordered_map<std::string, double>;

// The length of every song the library has parsed and that is the only song of its file: a file of
// several ABC tunes is left out (no one length is its).
SongLengths song_lengths_of(const SongLibrary& library);

// The book the library's background threads fill and the request threads read.
class SongLengthBook {
  public:
    void set(SongLengths lengths) {
        const std::lock_guard<std::mutex> lock(mutex_);
        lengths_ = std::move(lengths);
    }
    void put(const std::filesystem::path& path, double duration_s) {
        const std::string key = path.lexically_normal().generic_string();
        const std::lock_guard<std::mutex> lock(mutex_);
        lengths_[key] = duration_s;
    }
    void erase(const std::filesystem::path& path) {
        const std::string key = path.lexically_normal().generic_string();
        const std::lock_guard<std::mutex> lock(mutex_);
        lengths_.erase(key);
    }
    // Drops every entry whose normalised path is not in `keep`.
    void prune(const std::unordered_set<std::string>& keep) {
        const std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = lengths_.begin(); it != lengths_.end();) {
            if (!keep.contains(it->first)) {
                it = lengths_.erase(it);
            } else {
                ++it;
            }
        }
    }
    bool empty() const {
        const std::lock_guard<std::mutex> lock(mutex_);
        return lengths_.empty();
    }
    // Seconds, or a negative number when the song is not in the book.
    double get(const std::filesystem::path& path) const {
        const std::string key = path.lexically_normal().generic_string();
        const std::lock_guard<std::mutex> lock(mutex_);
        const auto it = lengths_.find(key);
        return it == lengths_.end() ? -1.0 : it->second;
    }

  private:
    mutable std::mutex mutex_;
    SongLengths lengths_;
};

} // namespace etude::app
