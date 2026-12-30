// SPDX-License-Identifier: GPL-3.0-or-later
// The network folder on the Pi: Samba shares the Inbox as "etude" (deploy/pi/setup.sh and the
// root helper's `share` mode). Pure text and rules, with no file system or SDL:
//  - smb.conf parsing (share presence, included files, share user)
//  - handoff file names and formats in <prefix>/update/ (share-request, share-status,
//  share-password)
//  - private-LAN interface filtering and Samba share rendering
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace etude {

inline constexpr const char* kShareName = "etude";
inline constexpr const char* kShareHost = "etude.local";

// The files the app and the root helper exchange in <prefix>/update/ for the network folder.
inline constexpr std::string_view kShareRequestFile = "share-request";
inline constexpr std::string_view kShareStatusFile = "share-status";
inline constexpr std::string_view kSharePasswordFile = "share-password";

// What the app may ask the root helper to do for the network folder. Nothing else crosses the
// boundary: no path, user, interface or Samba option comes from the app.
enum class ShareAction : std::uint8_t {
    None,
    Setup,         // configure Samba for the home network, make a password if needed, start smbd
    ResetPassword, // the same, always making a new share password
};

// "action=setup\n" or "action=reset-password\n", or empty for None.
std::string format_share_request(ShareAction action);
// Only the exact strings format_share_request produces; false for any other text.
bool parse_share_request(std::string_view text, ShareAction& out);

enum class ShareHelperState : std::uint8_t {
    None,
    SettingUp,
    Ok,
    Failed,
};

struct ShareStatus {
    ShareHelperState state = ShareHelperState::None;
    std::string user;
    bool password_new = false;
    std::string reason; // one plain line, for the player
    std::int64_t time_s = 0;
};

// Reads and writes <prefix>/update/share-status (never holds the password).
ShareStatus parse_share_status(std::string_view text);
std::string format_share_status(const ShareStatus& status);

// Reads a one-time share password from share-password: 8 to 32 printable non-space ASCII bytes
// (trailing newline allowed), or empty.
std::string parse_share_password(std::string_view text);

// Whether a smb.conf's text defines the share `name`: a "[name]" section (any case) that is not
// switched off with "available = no".
bool smb_conf_has_share(std::string_view conf, std::string_view name);

// The first valid user of the "[name]" section ("valid users = ..."), or empty.
std::string smb_conf_share_user(std::string_view conf, std::string_view name);

// The files a smb.conf includes ("include = /etc/samba/x.conf"); lines with a % in them (per-user
// files) are left out.
std::vector<std::string> smb_conf_includes(std::string_view conf);

// Whether `smb_conf` already has an exact "include = <share_conf>" line.
bool smb_conf_has_include(std::string_view smb_conf, std::string_view share_conf);

// Returns `smb_conf` with any exact "include = <old_include>" line removed and
// "include = <new_include>" appended.
std::string smb_conf_with_include(std::string_view smb_conf, std::string_view old_include,
                                  std::string_view new_include);

struct NetworkInterface {
    std::string name;
    std::string ipv4; // dotted-quad IPv4 address
};

// True for loopback, VPNs, tunnels, containers and virtual interfaces (never shared on).
bool is_excluded_share_interface(std::string_view name);

// True for RFC 1918 private IPv4 addresses (10/8, 172.16/12, 192.168/16).
bool is_private_ipv4(std::string_view ipv4);

// Sorted, unique home-network interface names with safe characters only.
std::vector<std::string> select_share_interfaces(const std::vector<NetworkInterface>& all);

// Saved root-owned choices from setup.sh (/var/lib/etude-update/share.conf), read as plain data so
// setup reruns and the helper keep --no-share, --share-path and --share-interface.
struct SharePrefs {
    bool disabled = false;
    std::string created_password_user; // user whose Samba password Etude created, or empty
    std::string path;
    bool interfaces_set = false; // true when an interfaces= line was present (even if all excluded)
    std::vector<std::string> interfaces;
};
SharePrefs parse_share_prefs(std::string_view text);
std::string format_share_prefs(const SharePrefs& prefs);

// Renders /etc/samba/etude-share.conf: private-LAN only, one user, no guest, catia/fruit name
// mapping. Empty if `path`, `user` or `interfaces` is invalid.
std::string render_share_conf(std::string_view path, std::string_view user,
                              const std::vector<std::string>& interfaces);

// How a computer opens the share: "\\etude.local\etude" (Windows) and
// "smb://etude.local/etude" (Mac and Linux).
std::string share_windows_address();
std::string share_smb_address();

} // namespace etude
