// SPDX-License-Identifier: GPL-3.0-or-later
#include "share_probe.hpp"
#include "crash_thread.hpp"
#include "update_files.hpp"

#include "etude/network_share.hpp"

#include <unistd.h>

#include <chrono>
#include <fstream>
#include <iterator>
#include <string>

namespace etude::app {

namespace fs = std::filesystem;

namespace {

constexpr std::size_t kMaxConfBytes = 1 << 20; // a smb.conf is a few KB
constexpr std::size_t kMaxSmallBytes = 4096;

std::string read_text(const fs::path& path, std::size_t max_bytes = kMaxConfBytes) {
    std::ifstream in(path, std::ios::binary);
    std::string text;
    if (in) {
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (text.size() > max_bytes) {
        text.resize(max_bytes);
    }
    return text;
}

// Whether the pid file names a process that is there.
bool smbd_running(const ShareProbeOptions& options) {
    const std::string text = read_text(options.pid_file, 64);
    long pid = 0;
    try {
        pid = std::stol(text);
    } catch (const std::exception&) {
        return false;
    }
    std::error_code ec;
    return pid > 0 && fs::exists(options.proc / std::to_string(pid), ec);
}

bool views_equal(const ui::NetworkView& a, const ui::NetworkView& b) {
    return a.state == b.state && a.user == b.user && a.password == b.password &&
           a.reason == b.reason && a.can_setup == b.can_setup;
}

std::string take_one_time_password(const fs::path& update_dir) {
    if (update_dir.empty()) {
        return {};
    }
    const fs::path pw_path = update_dir / std::string(kSharePasswordFile);
    std::error_code ec;
    if (!fs::is_regular_file(pw_path, ec)) {
        return {};
    }
    const std::string raw = read_text(pw_path, 128);
    fs::remove(pw_path, ec);
    return parse_share_password(raw);
}

} // namespace

ui::NetworkView read_share_view(const ShareProbeOptions& options, bool consume_password) {
    if (options.forced) {
        return *options.forced;
    }
    ui::NetworkView view;
    std::error_code ec;
    const bool update_writable =
        !options.update_dir.empty() && ::access(options.update_dir.c_str(), W_OK) == 0;
    const bool unit_installed = !options.share_unit.empty() && fs::exists(options.share_unit, ec);
    view.can_setup = update_writable && unit_installed;

    std::string conf = read_text(options.conf);
    // One level of includes: the Pi's setup keeps the share in a file of its own.
    for (const std::string& file : smb_conf_includes(conf)) {
        conf += "\n" + read_text(file);
    }
    const bool shared = smb_conf_has_share(conf, kShareName) && smbd_running(options);
    std::string user = smb_conf_share_user(conf, kShareName);

    ShareStatus status;
    if (!options.update_dir.empty()) {
        const fs::path status_path = options.update_dir / std::string(kShareStatusFile);
        if (fs::is_regular_file(status_path, ec)) {
            status = parse_share_status(read_text(status_path, kMaxSmallBytes));
        }
    }
    if (user.empty() && !status.user.empty()) {
        user = status.user;
    }
    view.user = user.empty() ? std::string(kShareName) : std::move(user);

    if (consume_password && update_writable) {
        view.password = take_one_time_password(options.update_dir);
    }

    // Ignore a leftover state=setting-up (e.g. after a power cut) so the real Samba state or a
    // retry button always shows; handle_request() publishes SettingUp while a request is active.
    if (shared) {
        view.state = ui::ShareState::Shared;
    } else if (status.state == ShareHelperState::Failed) {
        view.state = ui::ShareState::Failed;
        view.reason = status.reason.empty() ? "Could not set up the network folder" : status.reason;
    } else if (view.can_setup) {
        view.state = ui::ShareState::NotSetUp;
    } else if (update_writable) {
        view.state = ui::ShareState::Unavailable;
        view.reason = "Run Pi setup with --share to enable";
    } else {
        view.state = ui::ShareState::Unavailable;
        view.reason = "Only on a Raspberry Pi";
    }
    return view;
}

ShareProbe::ShareProbe(ShareProbeOptions options) : options_(std::move(options)) {
    if (options_.forced) {
        view_ = *options_.forced;
    }
}

ShareProbe::~ShareProbe() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

bool ShareProbe::sync_view(ui::NetworkView& out, std::uint64_t& shown_version) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (shown_version == version_) {
        return false;
    }
    out = view_;
    shown_version = version_;
    return true;
}

void ShareProbe::recheck() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        wanted_ = true;
        if (!worker_.joinable()) {
            worker_ = spawn_thread([this] { run(); });
        }
    }
    cv_.notify_all();
}

void ShareProbe::request(ShareAction action) {
    if (action == ShareAction::None) {
        return;
    }
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        pending_action_ = action;
        if (!worker_.joinable()) {
            worker_ = spawn_thread([this] { run(); });
        }
    }
    cv_.notify_all();
}

void ShareProbe::clear_password() {
    bool changed = false;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (!session_password_.empty() || !view_.password.empty()) {
            session_password_.clear();
            view_.password.clear();
            ++version_;
            changed = true;
        }
    }
    if (changed && options_.on_change) {
        options_.on_change();
    }
}

void ShareProbe::publish(ui::NetworkView next) {
    bool changed = false;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (!views_equal(view_, next)) {
            view_ = std::move(next);
            ++version_;
            changed = true;
        }
    }
    if (changed && options_.on_change) {
        options_.on_change();
    }
}

void ShareProbe::handle_request(ShareAction action) {
    if (options_.forced) {
        publish(*options_.forced);
        return;
    }
    std::error_code ec;
    const bool update_writable =
        !options_.update_dir.empty() && ::access(options_.update_dir.c_str(), W_OK) == 0;
    const bool unit_installed = !options_.share_unit.empty() && fs::exists(options_.share_unit, ec);
    if (!update_writable || !unit_installed) {
        ui::NetworkView v;
        v.state = ui::ShareState::Unavailable;
        v.reason =
            update_writable ? "Run Pi setup with --share to enable" : "Only on a Raspberry Pi";
        publish(std::move(v));
        return;
    }

    const fs::path req_path = options_.update_dir / std::string(kShareRequestFile);
    const fs::path status_path = options_.update_dir / std::string(kShareStatusFile);
    const fs::path pw_path = options_.update_dir / std::string(kSharePasswordFile);
    // Keep any unread one-time password across a Setup retry (e.g. smbpasswd succeeded earlier and
    // smbd failed to start); ResetPassword replaces it.
    std::string preserved_password;
    if (action == ShareAction::Setup) {
        preserved_password = take_one_time_password(options_.update_dir);
    } else {
        fs::remove(pw_path, ec);
    }
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (preserved_password.empty() && action == ShareAction::Setup) {
            preserved_password = session_password_;
        }
        session_password_.clear();
    }
    fs::remove(status_path, ec);

    const std::string payload = format_share_request(action);
    int err = 0;
    if (!write_file_atomic(req_path, payload, &err)) {
        ui::NetworkView v;
        v.state = ui::ShareState::Failed;
        v.reason = "Could not ask the Pi to set up the network folder";
        v.can_setup = true;
        publish(std::move(v));
        return;
    }

    ui::NetworkView busy;
    busy.state = ui::ShareState::SettingUp;
    busy.can_setup = true;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        busy.user = view_.user;
    }
    publish(std::move(busy));

    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::milliseconds(options_.request_timeout_ms);
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (cv_.wait_for(lock, std::chrono::milliseconds(options_.poll_ms),
                             [this] { return quit_; })) {
                return;
            }
        }
        const bool req_exists = fs::exists(req_path, ec);
        ShareStatus status;
        if (fs::is_regular_file(status_path, ec)) {
            status = parse_share_status(read_text(status_path, kMaxSmallBytes));
        }
        if (!req_exists && status.state == ShareHelperState::Ok) {
            std::string pw = take_one_time_password(options_.update_dir);
            if (pw.empty() && !status.password_new) {
                pw = preserved_password;
            }
            if (!pw.empty()) {
                const std::lock_guard<std::mutex> lock(mutex_);
                session_password_ = pw;
            }
            ui::NetworkView done = read_share_view(options_, false);
            if (!pw.empty()) {
                done.password = pw;
            }
            // If smbd is still writing its pid file right after helper exit, keep polling briefly.
            if (done.state == ui::ShareState::Shared || Clock::now() >= deadline) {
                if (done.state != ui::ShareState::Shared) {
                    done.state = ui::ShareState::Failed;
                    done.reason = "The file-sharing service is not running";
                }
                publish(std::move(done));
                return;
            }
            continue;
        }
        if (!req_exists && status.state == ShareHelperState::Failed) {
            ui::NetworkView failed;
            failed.state = ui::ShareState::Failed;
            failed.user = status.user.empty() ? std::string(kShareName) : status.user;
            failed.reason =
                status.reason.empty() ? "Could not set up the network folder" : status.reason;
            failed.can_setup = true;
            publish(std::move(failed));
            return;
        }
        if (Clock::now() >= deadline) {
            ui::NetworkView failed;
            failed.state = ui::ShareState::Failed;
            failed.can_setup = true;
            if (req_exists) {
                fs::remove(req_path, ec);
                failed.reason = "The Pi did not answer. Run Pi setup once and try again.";
            } else {
                failed.reason = "Setting up the network folder took too long. Try again.";
            }
            publish(std::move(failed));
            return;
        }
    }
}

void ShareProbe::run() {
    std::unique_lock<std::mutex> lock(mutex_);
    while (!quit_) {
        cv_.wait(lock, [this] { return quit_ || wanted_ || pending_action_ != ShareAction::None; });
        if (quit_) {
            break;
        }
        if (pending_action_ != ShareAction::None) {
            const ShareAction action = pending_action_;
            pending_action_ = ShareAction::None;
            wanted_ = false;
            lock.unlock();
            handle_request(action);
            lock.lock();
            continue;
        }
        wanted_ = false;
        lock.unlock();
        ui::NetworkView now = read_share_view(options_, true);
        {
            const std::lock_guard<std::mutex> guard(mutex_);
            if (!now.password.empty()) {
                session_password_ = now.password;
            } else if (now.state == ui::ShareState::Shared && !session_password_.empty()) {
                now.password = session_password_;
            }
        }
        publish(std::move(now));
        lock.lock();
    }
}

} // namespace etude::app
