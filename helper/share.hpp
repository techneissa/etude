// SPDX-License-Identifier: GPL-3.0-or-later
// The root side of setting up the Pi's network folder (Samba): triggered by etude-share.path when
// the app drops <prefix>/update/share-request (`action=setup` or `action=reset-password`). No path,
// user, interface or Samba option comes from the app: everything is computed by the helper from
// /etc/etude-update.conf, root-owned /var/lib/etude-update/share.conf, passwd, the machine's own
// private-LAN interfaces and /etc/samba/smb.conf. A newly made password is written once to
// <prefix>/update/share-password (mode 0600, owned by the app user) and never logged. Part of
// etude-update-helper (helper/main.cpp).
#pragma once

#include "context.hpp"

#include "etude/network_share.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace etude::helper {

// Paths and hooks overridable by unit tests; defaults are the real Pi locations.
struct ShareEnv {
    std::string samba_dir = "/etc/samba";
    std::string smb_conf_name = "smb.conf";
    std::string share_conf_name = "etude-share.conf";
    std::string testparm = "/usr/bin/testparm";
    std::string pdbedit = "/usr/bin/pdbedit";
    std::string smbpasswd = "/usr/bin/smbpasswd";
    // Timeout for Samba tools (testparm, pdbedit, smbpasswd); tests may shorten it.
    double tool_timeout_s = 30.0;
    // When set, used instead of getifaddrs().
    std::optional<std::vector<NetworkInterface>> interfaces;
    // When set, used instead of /dev/urandom to generate a new share password.
    std::function<std::string()> make_password;

    std::string smb_conf_path() const { return samba_dir + "/" + smb_conf_name; }
    std::string share_conf_path() const { return samba_dir + "/" + share_conf_name; }
};

// Handles one share request from <prefix>/update/share-request. 0 on success (or no request), 1 on
// failure (with <prefix>/update/share-status updated whenever the prefix itself is trusted).
int apply_share(const Context& c, const ShareEnv& env = {});

} // namespace etude::helper
