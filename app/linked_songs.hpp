// SPDX-License-Identifier: GPL-3.0-or-later
// Songs just downloaded from a pasted link, waiting for their address to be recorded: the upload
// server's request threads add one, the frame thread takes them once the library has read the file
// (its content hash is the song's identity). No SDL.
#pragma once

#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace etude::app {

struct LinkedSong {
    std::string saved_as; // its name in the Inbox
    std::string address;  // the link it came from
};

class LinkedSongs {
  public:
    void add(std::string saved_as, std::string address) {
        const std::lock_guard<std::mutex> lock(mutex_);
        songs_.push_back({std::move(saved_as), std::move(address)});
    }
    std::vector<LinkedSong> take() {
        const std::lock_guard<std::mutex> lock(mutex_);
        return std::exchange(songs_, {});
    }

  private:
    std::mutex mutex_;
    std::vector<LinkedSong> songs_;
};

} // namespace etude::app
