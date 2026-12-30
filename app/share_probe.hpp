// SPDX-License-Identifier: GPL-3.0-or-later
// Whether the Pi shares its Inbox on the home network (Samba, set up by deploy/pi/setup.sh or by
// the root helper on request). One worker thread does all file reads and writes:
//  - reads smb.conf (and its includes) for a "[etude]" share, its valid user and smbd's pid file;
//  - checks whether <prefix>/update is writable and etude-share.path is installed;
//  - writes <prefix>/update/share-request when the player taps Turn on / Try again / New password,
//    polls <prefix>/update/share-status until the helper finishes, and reads (then removes) any
//    one-time <prefix>/update/share-password into memory without logging it.
// The frame thread only reads the finished NetworkView and never touches a file. No SDL.
#pragma once

#include "ui/sources_port.hpp"

#include "etude/network_share.hpp"

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace etude::app {

struct ShareProbeOptions {
    std::filesystem::path conf = "/etc/samba/smb.conf";
    std::filesystem::path pid_file = "/run/samba/smbd.pid";
    std::filesystem::path proc = "/proc";
    // <prefix>/update on an installed Pi; empty on macOS or a developer run.
    std::filesystem::path update_dir;
    // The systemd path unit that wakes the root helper for share-request.
    std::filesystem::path share_unit = "/etc/systemd/system/etude-share.path";
    // How long a share request waits for the helper before timing out (tests shorten both).
    int request_timeout_ms = 60'000;
    int poll_ms = 250;
    // A developer flag (--fake-share): this view, whatever the files say.
    std::optional<ui::NetworkView> forced;
    std::function<void()> on_change; // the view changed (wakes the frame loop)
};

// The view the files give now. When `consume_password` is true, any one-time share-password file is
// read and removed from disk.
ui::NetworkView read_share_view(const ShareProbeOptions& options, bool consume_password = false);

class ShareProbe {
  public:
    explicit ShareProbe(ShareProbeOptions options);
    ~ShareProbe();
    ShareProbe(const ShareProbe&) = delete;
    ShareProbe& operator=(const ShareProbe&) = delete;

    // Copies the latest view when it changed since `shown_version`. Never waits on I/O.
    bool sync_view(ui::NetworkView& out, std::uint64_t& shown_version) const;
    // Reads the files again, on the worker; the first call starts it.
    void recheck();
    // Drops a share-request for the Pi's root helper and polls until it settles.
    void request(ShareAction action);
    // Clears any one-time password held in memory.
    void clear_password();

  private:
    void run();
    void handle_request(ShareAction action);
    void publish(ui::NetworkView next);

    ShareProbeOptions options_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    ui::NetworkView view_;
    std::uint64_t version_ = 1;
    std::string session_password_;
    bool wanted_ = false;
    ShareAction pending_action_ = ShareAction::None;
    bool quit_ = false;
    std::thread worker_;
};

} // namespace etude::app
