// SPDX-License-Identifier: GPL-3.0-or-later
// A folder of this process's own in the system temporary folder, removed with the object.
#pragma once

#include "log_ring.hpp"

#include <cerrno>
#include <stdlib.h> // mkdtemp (Linux)
#include <unistd.h> // mkdtemp (macOS)

#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>

namespace etude::app {

class ScratchFolder {
  public:
    // Makes "<temporary folder>/<name>-XXXXXX", for this user only.
    explicit ScratchFolder(std::string_view name) {
        std::error_code ec;
        std::string made = (std::filesystem::temp_directory_path(ec) / name).string() + "-XXXXXX";
        if (!ec && ::mkdtemp(made.data()) != nullptr) {
            path_ = made;
            made_ = true;
            return;
        }
        if (!ec) {
            ec.assign(errno, std::generic_category());
        }
        log_printf("scratch: no temporary folder for %s: %s\n", std::string(name).c_str(),
                   ec.message().c_str());
    }
    ~ScratchFolder() {
        if (made_) {
            std::error_code ec;
            std::filesystem::remove_all(path_, ec);
        }
    }
    ScratchFolder(const ScratchFolder&) = delete;
    ScratchFolder& operator=(const ScratchFolder&) = delete;

    bool made() const { return made_; }
    // When no folder could be made: a path under which nothing can be written.
    const std::filesystem::path& path() const { return path_; }

  private:
    std::filesystem::path path_{"/dev/null/no-temporary-folder"};
    bool made_ = false;
};

} // namespace etude::app
