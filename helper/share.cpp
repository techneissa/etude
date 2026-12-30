// SPDX-License-Identifier: GPL-3.0-or-later
#include "share.hpp"

#include "handoff_files.hpp"
#include "interrupt.hpp"
#include "layout.hpp"
#include "process.hpp"
#include "safe_io.hpp"
#include "state_store.hpp"

#include "etude/data_folder.hpp"
#include "etude/network_share.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace etude::helper {

namespace {

constexpr std::uint64_t kMaxShareRequestBytes = 64;
constexpr std::uint64_t kMaxSharePrefsBytes = 4096;
constexpr std::uint64_t kMaxSmbConfBytes = 1 << 20;
constexpr const char* kSharePrefsFile = "share.conf";
constexpr const char* kRestartMarkerFile = "share-restart-needed";
constexpr const char* kPasswordAlphabet =
    "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnpqrstuvwxyz23456789";
constexpr std::size_t kPasswordLength = 12;

std::int64_t now_epoch_s() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

void wipe_secret(std::string& s) {
    volatile char* p = s.data();
    for (std::size_t i = 0; i < s.size(); ++i) {
        p[i] = '\0';
    }
    s.clear();
}

void remove_share_request(int update_fd) {
    const std::string name(kShareRequestFile);
    if (::unlinkat(update_fd, name.c_str(), 0) == 0 || errno == ENOENT) {
        return;
    }
    if (::unlinkat(update_fd, name.c_str(), AT_REMOVEDIR) == 0) {
        return;
    }
    for (int n = 0; n < 50; ++n) {
        const std::string aside =
            name + ".refused" + (n == 0 ? std::string() : "." + std::to_string(n));
        if (::renameat(update_fd, name.c_str(), update_fd, aside.c_str()) == 0) {
            return;
        }
    }
}

bool take_share_request(const Context& c, int update_fd, ShareAction& action, bool& missing,
                        std::string& error) {
    action = ShareAction::None;
    missing = false;
    error.clear();
    FileLimits limits;
    limits.max_bytes = kMaxShareRequestBytes;
    limits.check_owner = true;
    limits.owner = c.user.uid;
    PlainFile file = open_plain_file(update_fd, std::string(kShareRequestFile), limits);
    if (file.status == OpenStatus::Missing) {
        missing = true;
        return false;
    }
    std::string text;
    std::string why;
    const bool read = file.status == OpenStatus::Ok &&
                      read_all_text(file.fd.get(), kMaxShareRequestBytes, text, why);
    remove_share_request(update_fd); // gone whatever it said, so the path unit cannot loop
    if (file.status != OpenStatus::Ok) {
        error =
            std::string("the network folder request was refused: ") + open_status_text(file.status);
        return false;
    }
    if (!read) {
        error = "the network folder request could not be read: " + why;
        return false;
    }
    if (!parse_share_request(text, action)) {
        error = "the network folder request was not valid";
        return false;
    }
    return true;
}

void write_share_status(const Context& c, ShareHelperState state, bool password_new,
                        const std::string& reason) {
    std::string error;
    const Fd dir = open_update_dir(c, error);
    if (!dir.ok()) {
        note("no share status written: " + error);
        return;
    }
    ShareStatus status;
    status.state = state;
    status.user = c.user.name;
    status.password_new = password_new;
    status.reason = reason;
    status.time_s = now_epoch_s();
    const std::string text = format_share_status(status);
    if (!write_file_atomic(dir.get(), std::string(kShareStatusFile), text, 0644, error)) {
        note("no share status written: " + error);
    }
}

int fail_share(const Context& c, const std::string& reason) {
    const std::string said = was_interrupted() && reason.find("interrupted") == std::string::npos
                                 ? reason + " (the helper was told to stop)"
                                 : reason;
    note("share failed: " + said);
    write_share_status(c, ShareHelperState::Failed, false, said);
    return 1;
}

// True when a component of `path` is a symlink that root did not make.
bool has_foreign_link(const std::string& path) {
    for (std::size_t at = path.find('/', 1);; at = path.find('/', at + 1)) {
        const std::string part = at == std::string::npos ? path : path.substr(0, at);
        struct stat st{};
        if (::lstat(part.c_str(), &st) == 0 && S_ISLNK(st.st_mode) && st.st_uid != 0) {
            return true;
        }
        if (at == std::string::npos) {
            return false;
        }
    }
}

std::vector<NetworkInterface> read_host_interfaces() {
    std::vector<NetworkInterface> out;
    ifaddrs* list = nullptr;
    if (::getifaddrs(&list) != 0 || list == nullptr) {
        return out;
    }
    for (ifaddrs* it = list; it != nullptr; it = it->ifa_next) {
        if (it->ifa_name == nullptr || it->ifa_addr == nullptr ||
            it->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        const auto* addr = reinterpret_cast<const sockaddr_in*>(it->ifa_addr);
        char text[INET_ADDRSTRLEN]{};
        if (::inet_ntop(AF_INET, &addr->sin_addr, text, sizeof text) != nullptr) {
            out.push_back({it->ifa_name, text});
        }
    }
    ::freeifaddrs(list);
    return out;
}

// Creates `inbox` under `home` as the app user, checking each step is a real folder (no symlinks).
std::string ensure_inbox_as_user(const std::string& home, const std::string& inbox) {
    if (inbox.size() <= home.size() || inbox.compare(0, home.size(), home) != 0 ||
        inbox[home.size()] != '/') {
        return "the Songs folder is outside the user's home";
    }
    std::string cur = home;
    std::size_t at = home.size() + 1;
    while (at <= inbox.size()) {
        std::size_t slash = inbox.find('/', at);
        if (slash == std::string::npos) {
            slash = inbox.size();
        }
        cur += '/';
        cur.append(inbox, at, slash - at);
        struct stat st{};
        if (::lstat(cur.c_str(), &st) == 0) {
            if (!S_ISDIR(st.st_mode)) {
                return cur + " is not a folder";
            }
        } else if (errno == ENOENT) {
            if (::mkdir(cur.c_str(), 0755) != 0 && errno != EEXIST) {
                return "could not make " + cur + ": " + errno_text(errno);
            }
        } else {
            return cur + ": " + errno_text(errno);
        }
        at = slash + 1;
    }
    return {};
}

// Writes the one-time password file in `update_dir` as the app user (mode 0600, atomic rename,
// no symlinks followed).
std::string write_password_as_user(const std::string& update_dir, const std::string& password) {
    std::string error;
    const Fd dir = open_directory(update_dir, error);
    if (!dir.ok()) {
        return error;
    }
    const std::string body = password + "\n";
    if (!write_file_atomic(dir.get(), std::string(kSharePasswordFile), body, 0600, error)) {
        return error;
    }
    return {};
}

std::string generate_password(std::string& error) {
    const Fd urandom(::open("/dev/urandom", O_RDONLY | O_CLOEXEC));
    if (!urandom.ok()) {
        error = "could not open /dev/urandom";
        return {};
    }
    const std::size_t alpha_len = std::strlen(kPasswordAlphabet);
    const unsigned int limit = static_cast<unsigned int>(256 - (256 % alpha_len));
    std::string pw;
    pw.reserve(kPasswordLength);
    unsigned char buf[64]{};
    while (pw.size() < kPasswordLength) {
        const ssize_t n = ::read(urandom.get(), buf, sizeof buf);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            error = "could not read random bytes";
            wipe_secret(pw);
            return {};
        }
        for (ssize_t i = 0; i < n && pw.size() < kPasswordLength; ++i) {
            if (buf[i] < limit) {
                pw.push_back(kPasswordAlphabet[buf[i] % alpha_len]);
            }
        }
    }
    std::memset(buf, 0, sizeof buf);
    return pw;
}

bool validate_with_testparm(const ShareEnv& env, const std::string& smb_text,
                            const std::string& rendered, std::string& error) {
    if (env.testparm.empty() || ::access(env.testparm.c_str(), X_OK) != 0) {
        return true;
    }
    std::string tmpl = "/tmp/etude-share-XXXXXX";
    char* made = ::mkdtemp(tmpl.data());
    if (made == nullptr) {
        error = "could not make a temporary folder to check Samba settings";
        return false;
    }
    const std::string dir_path(made);
    const auto cleanup = [&] {
        std::string ignore;
        const Fd tmp = open_directory("/tmp", ignore);
        const std::size_t slash = dir_path.rfind('/');
        if (tmp.ok() && slash != std::string::npos) {
            remove_tree_at(tmp.get(), dir_path.substr(slash + 1), ignore);
        }
    };
    const Fd dir = open_directory(dir_path, error);
    if (!dir.ok()) {
        cleanup();
        return false;
    }
    const std::string tmp_share = dir_path + "/share.conf";
    const std::string tmp_smb = dir_path + "/smb.conf";
    const std::string candidate_smb =
        smb_conf_with_include(smb_text, env.share_conf_path(), tmp_share);
    if (!write_file_atomic(dir.get(), "share.conf", rendered, 0644, error) ||
        !write_file_atomic(dir.get(), "smb.conf", candidate_smb, 0644, error)) {
        cleanup();
        return false;
    }
    const ProgramResult check = run_program({env.testparm, "-s", tmp_smb}, env.tool_timeout_s);
    cleanup();
    if (!check.ran || check.timed_out || check.interrupted || check.exit_code != 0) {
        error = "Samba refused the share settings";
        return false;
    }
    return true;
}

bool write_all_fd(int fd, std::string_view data, std::string& error) {
    const char* p = data.data();
    std::size_t left = data.size();
    while (left > 0) {
        const ssize_t n = ::write(fd, p, left);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            error = errno_text(errno);
            return false;
        }
        p += n;
        left -= static_cast<std::size_t>(n);
    }
    return true;
}

// Writes `data` atomically into `dir_fd`/`name`, preserving `mode` and (when root) `uid`/`gid`.
bool write_file_atomic_owned(int dir_fd, const std::string& name, std::string_view data,
                             mode_t mode, uid_t uid, gid_t gid, std::string& error) {
    if (!plain_name(name)) {
        error = "not a plain file name";
        return false;
    }
    const std::string temp = "." + name + "." + std::to_string(::getpid()) + ".part";
    ::unlinkat(dir_fd, temp.c_str(), 0);
    const Fd fd(
        ::openat(dir_fd, temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (!fd.ok()) {
        error = name + ": " + errno_text(errno);
        return false;
    }
    const bool wrote = write_all_fd(fd.get(), data, error);
    const bool owned = wrote && (::geteuid() != 0 || ::fchown(fd.get(), uid, gid) == 0);
    const bool modded = owned && ::fchmod(fd.get(), mode & 0777) == 0;
    const bool synced = modded && ::fsync(fd.get()) == 0;
    if (!synced) {
        if (error.empty()) {
            error = name + ": " + errno_text(errno);
        }
        ::unlinkat(dir_fd, temp.c_str(), 0);
        return false;
    }
    if (::renameat(dir_fd, temp.c_str(), dir_fd, name.c_str()) != 0) {
        error = name + ": " + errno_text(errno);
        ::unlinkat(dir_fd, temp.c_str(), 0);
        return false;
    }
    sync_directory(dir_fd);
    return true;
}

bool ensure_backup_file(int samba_fd, const std::string& name, const std::string& content,
                        mode_t mode, uid_t uid, gid_t gid, std::string& error) {
    struct stat st{};
    if (::fstatat(samba_fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0) {
        return true; // keep the original pre-etude backup untouched
    }
    if (errno != ENOENT) {
        error = name + ": " + errno_text(errno);
        return false;
    }
    const Fd fd(::openat(samba_fd, name.c_str(),
                         O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (!fd.ok()) {
        error = name + ": " + errno_text(errno);
        return false;
    }
    if (!write_all_fd(fd.get(), content, error) ||
        (::geteuid() == 0 && ::fchown(fd.get(), uid, gid) != 0) ||
        ::fchmod(fd.get(), mode & 0777) != 0) {
        if (error.empty()) {
            error = name + ": " + errno_text(errno);
        }
        ::unlinkat(samba_fd, name.c_str(), 0);
        return false;
    }
    (void)::fsync(fd.get());
    sync_directory(samba_fd);
    return true;
}

// Saved setup.sh preferences in root's state folder (optional; missing means defaults).
SharePrefs load_share_prefs(int state_fd) {
    FileLimits limits;
    limits.max_bytes = kMaxSharePrefsBytes;
    limits.check_owner = true;
    limits.owner = ::geteuid();
    limits.allow_group_other_write = false;
    PlainFile file = open_plain_file(state_fd, kSharePrefsFile, limits);
    std::string text;
    std::string ignore;
    if (file.status != OpenStatus::Ok ||
        !read_all_text(file.fd.get(), kMaxSharePrefsBytes, text, ignore)) {
        return {};
    }
    return parse_share_prefs(text);
}

bool has_restart_marker(int state_fd) {
    struct stat st{};
    return ::fstatat(state_fd, kRestartMarkerFile, &st, AT_SYMLINK_NOFOLLOW) == 0 &&
           S_ISREG(st.st_mode);
}

void set_restart_marker(int state_fd) {
    std::string ignore;
    write_file_atomic(state_fd, kRestartMarkerFile, "1\n", 0600, ignore);
}

void clear_restart_marker(int state_fd) {
    ::unlinkat(state_fd, kRestartMarkerFile, 0);
    sync_directory(state_fd);
}

bool service_is_active(const Context& c, const std::string& unit) {
    const ProgramResult active =
        run_program({c.conf.systemctl, "is-active", "--quiet", unit}, c.query_timeout_s(), false);
    return active.ran && !active.timed_out && active.exit_code == 0;
}

bool ensure_service_running(const Context& c, const std::string& unit, bool restart_if_active) {
    if (service_is_active(c, unit)) {
        if (!restart_if_active) {
            return true;
        }
        const ProgramResult restarted =
            run_program({c.conf.systemctl, "restart", unit}, c.service_timeout_s, false);
        return restarted.ran && !restarted.timed_out && restarted.exit_code == 0;
    }
    // SYSTEMCTL_SKIP_SYSV=1 keeps Debian's systemd-sysv-install from trying to write /etc/rc*.d
    // inside the read-only /etc sandbox after `systemctl disable --now smbd`.
    const ProgramResult started = run_program(
        {"/usr/bin/env", "SYSTEMCTL_SKIP_SYSV=1", c.conf.systemctl, "enable", "--now", unit},
        c.service_timeout_s, false);
    return started.ran && !started.timed_out && started.exit_code == 0;
}

} // namespace

int apply_share(const Context& c, const ShareEnv& env) {
    std::string error;
    StateLock lock(c, "share.lock", true, error);
    if (!lock.held()) {
        note(error);
        return 1;
    }
    const Fd update = open_update_dir(c, error);
    if (!update.ok()) {
        note("no update folder: " + error);
        return 1;
    }
    // Take (and remove) the request first so the path unit never loops on a refused file.
    ShareAction action = ShareAction::None;
    bool missing = false;
    const bool ok_request = take_share_request(c, update.get(), action, missing, error);
    if (const std::string layout = check_layout(c); !layout.empty()) {
        note("refusing to work in " + c.conf.prefix + ": " + layout);
        return 1;
    }
    if (missing) {
        note("no share request");
        return 0;
    }
    if (!ok_request) {
        return fail_share(c, error);
    }
    note(std::string("share request: ") +
         (action == ShareAction::ResetPassword ? "reset-password" : "setup"));
    write_share_status(c, ShareHelperState::SettingUp, false, {});

    const Fd state_dir = open_state_dir(c, error);
    if (!state_dir.ok()) {
        return fail_share(c, "Could not open helper state folder");
    }
    const SharePrefs prefs = load_share_prefs(state_dir.get());
    bool need_restart = has_restart_marker(state_dir.get());

    // Check that Samba is installed before changing anything.
    FileLimits smb_limits;
    smb_limits.max_bytes = kMaxSmbConfBytes;
    PlainFile smb_file = open_plain_file(AT_FDCWD, env.smb_conf_path(), smb_limits);
    if (smb_file.status != OpenStatus::Ok || ::access(env.smbpasswd.c_str(), X_OK) != 0) {
        return fail_share(c, "Samba is not installed on this Pi");
    }
    struct stat smb_st{};
    if (::fstat(smb_file.fd.get(), &smb_st) != 0) {
        return fail_share(c, "Could not inspect Samba settings");
    }
    std::string smb_text;
    if (!read_all_text(smb_file.fd.get(), kMaxSmbConfBytes, smb_text, error)) {
        return fail_share(c, "Could not read Samba settings");
    }

    const Fd samba_dir = open_directory(env.samba_dir, error);
    if (!samba_dir.ok()) {
        return fail_share(c, "Could not open Samba settings folder");
    }
    std::string existing_share;
    bool has_existing_share = false;
    {
        PlainFile existing = open_plain_file(samba_dir.get(), env.share_conf_name, smb_limits);
        if (existing.status == OpenStatus::Ok &&
            read_all_text(existing.fd.get(), kMaxSmbConfBytes, existing_share, error)) {
            has_existing_share = true;
        }
    }

    // ResetPassword must not rewrite an already-valid share config (preserving custom setup
    // choices).
    const bool keep_existing_conf = action == ShareAction::ResetPassword && has_existing_share &&
                                    smb_conf_has_share(existing_share, kShareName) &&
                                    smb_conf_has_include(smb_text, env.share_conf_path());

    if (!keep_existing_conf) {
        // Home-network interfaces only: saved --share-interface list, else private-LAN IPv4 NICs.
        // If interfaces= was explicitly configured in share.conf and all entries were excluded,
        // fail closed instead of widening to every interface.
        if (prefs.interfaces_set && prefs.interfaces.empty()) {
            return fail_share(c, "The saved network interface is not allowed for sharing");
        }
        const std::vector<std::string> ifaces =
            prefs.interfaces_set ? prefs.interfaces
                                 : select_share_interfaces(env.interfaces ? *env.interfaces
                                                                          : read_host_interfaces());
        if (ifaces.empty()) {
            return fail_share(c, "Connect the Pi to your home network and try again");
        }

        // Shared folder: saved --share-path, else the app user's Inbox (never through a foreign
        // link).
        std::string share_path = prefs.path;
        if (share_path.empty()) {
            const std::string data_dir = app_data_folder(c.user.home, {});
            if (data_dir.empty()) {
                return fail_share(c, "Could not find the Songs folder");
            }
            share_path = data_dir + "/Songs/Inbox";
        }
        if (has_foreign_link(share_path)) {
            return fail_share(c, "The Songs folder path goes through a link and was refused");
        }
        const bool under_home = share_path.size() > c.user.home.size() &&
                                share_path.compare(0, c.user.home.size(), c.user.home) == 0 &&
                                share_path[c.user.home.size()] == '/';
        if (under_home) {
            if (!run_as_user(
                    c.user, env.tool_timeout_s,
                    [&] { return ensure_inbox_as_user(c.user.home, share_path); }, error)) {
                return fail_share(c, "Could not prepare the Songs folder: " + error);
            }
        } else {
            struct stat st{};
            if (::lstat(share_path.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
                return fail_share(c, "The configured Songs folder does not exist");
            }
        }
        if (has_foreign_link(share_path)) {
            return fail_share(c, "The Songs folder path goes through a link and was refused");
        }

        const std::string rendered = render_share_conf(share_path, c.user.name, ifaces);
        if (rendered.empty()) {
            return fail_share(c, "Could not build the network folder settings");
        }
        if (!validate_with_testparm(env, smb_text, rendered, error)) {
            return fail_share(c, error);
        }
        if (consume_interrupt()) {
            return fail_share(c, "Setting up the network folder was interrupted");
        }

        bool config_changed = false;
        if (!has_existing_share || existing_share != rendered) {
            if (!write_file_atomic(samba_dir.get(), env.share_conf_name, rendered, 0644, error)) {
                return fail_share(c, "Could not write network folder settings");
            }
            config_changed = true;
        }
        if (!smb_conf_has_include(smb_text, env.share_conf_path())) {
            if (!ensure_backup_file(samba_dir.get(), env.smb_conf_name + ".before-etude", smb_text,
                                    smb_st.st_mode, smb_st.st_uid, smb_st.st_gid, error)) {
                return fail_share(c, "Could not back up Samba settings");
            }
            const std::string updated =
                smb_conf_with_include(smb_text, env.share_conf_path(), env.share_conf_path());
            if (!write_file_atomic_owned(samba_dir.get(), env.smb_conf_name, updated,
                                         smb_st.st_mode, smb_st.st_uid, smb_st.st_gid, error)) {
                return fail_share(c, "Could not update Samba settings");
            }
            config_changed = true;
        }
        if (config_changed) {
            set_restart_marker(state_dir.get());
            need_restart = true;
            // Apply the tighter LAN-only Samba config right away if smbd is already running, so a
            // later failure (e.g. smbpasswd) never leaves smbd listening on its old 0.0.0.0 config.
            if (service_is_active(c, "smbd")) {
                const ProgramResult restarted =
                    run_program({c.conf.systemctl, "restart", "smbd"}, c.service_timeout_s, false);
                if (restarted.ran && !restarted.timed_out && restarted.exit_code == 0) {
                    clear_restart_marker(state_dir.get());
                    need_restart = false;
                }
            }
        }
    }

    bool has_password = false;
    if (!env.pdbedit.empty() && ::access(env.pdbedit.c_str(), X_OK) == 0) {
        const ProgramResult pdb =
            run_program({env.pdbedit, "-L", "-u", c.user.name}, env.tool_timeout_s);
        if (!pdb.ran || pdb.timed_out || pdb.interrupted || pdb.exit_code == 127) {
            return fail_share(c, "Could not check the network folder password");
        }
        has_password = pdb.exit_code == 0;
    }
    const bool need_password = !has_password || action == ShareAction::ResetPassword;
    bool password_new = false;
    if (need_password) {
        std::string pw = env.make_password ? env.make_password() : generate_password(error);
        if (pw.empty()) {
            return fail_share(c, "Could not make a network folder password");
        }
        std::string stdin_payload = pw + "\n" + pw + "\n";
        const ProgramResult set_pw = run_program({env.smbpasswd, "-a", "-s", c.user.name},
                                                 env.tool_timeout_s, true, stdin_payload);
        wipe_secret(stdin_payload);
        if (!set_pw.ran || set_pw.timed_out || set_pw.interrupted || set_pw.exit_code != 0) {
            wipe_secret(pw);
            return fail_share(c, "Could not set the network folder password");
        }
        if (!has_password) {
            // Record in root-owned share.conf that Etude created this user's Samba password,
            // preserving every other line so --no-share can clean it up without touching others.
            SharePrefs updated = prefs;
            updated.created_password_user = c.user.name;
            std::string ignore;
            write_file_atomic(state_dir.get(), kSharePrefsFile, format_share_prefs(updated), 0644,
                              ignore);
        }
        const bool wrote_pw = run_as_user(
            c.user, env.tool_timeout_s, [&] { return write_password_as_user(c.update_dir(), pw); },
            error);
        wipe_secret(pw);
        if (!wrote_pw) {
            return fail_share(c, "Could not hand back the new password");
        }
        password_new = true;
    }

    if (!ensure_service_running(c, "smbd", need_restart)) {
        return fail_share(c, "The file-sharing service could not start");
    }
    if (need_restart) {
        clear_restart_marker(state_dir.get());
    }
    if (!ensure_service_running(c, "avahi-daemon", false)) {
        note("avahi-daemon could not be started (the share still works by IP address)");
    }

    write_share_status(c, ShareHelperState::Ok, password_new, {});
    note("network folder ready");
    return 0;
}

} // namespace etude::helper
