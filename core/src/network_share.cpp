// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/network_share.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>

namespace etude {

namespace {

constexpr std::size_t kMaxReasonBytes = 300;

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

// The "key = value" of a line (key in lower case), or false for a comment, a section or a blank.
bool key_value(std::string_view line, std::string& key, std::string& value) {
    line = trimmed(line);
    if (line.empty() || line.front() == '#' || line.front() == ';' || line.front() == '[') {
        return false;
    }
    const std::size_t eq = line.find('=');
    if (eq == std::string_view::npos) {
        return false;
    }
    key = lower(trimmed(line.substr(0, eq)));
    value = std::string(trimmed(line.substr(eq + 1)));
    return true;
}

template <typename Fn> void each_line(std::string_view text, Fn&& fn) {
    std::size_t at = 0;
    while (at <= text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        fn(text.substr(at, end - at));
        at = end + 1;
    }
}

bool valid_user_name(std::string_view name) {
    if (name.empty() || name.size() > 32 || name == "root") {
        return false;
    }
    const unsigned char first = static_cast<unsigned char>(name.front());
    if (!(first == '_' || (first >= 'a' && first <= 'z'))) {
        return false;
    }
    for (const char ch : name) {
        const bool ok =
            (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool valid_interface_name(std::string_view name) {
    if (name.empty() || name.size() > 32) {
        return false;
    }
    for (const char ch : name) {
        const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                        (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-' ||
                        ch == ':';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool valid_share_path(std::string_view path) {
    if (path.size() < 2 || path.front() != '/' || path.back() == '/') {
        return false;
    }
    for (const char ch : path) {
        if (static_cast<unsigned char>(ch) < 0x20 || ch == 0x7f) {
            return false;
        }
    }
    std::size_t at = 1;
    while (at <= path.size()) {
        std::size_t slash = path.find('/', at);
        if (slash == std::string_view::npos) {
            slash = path.size();
        }
        const std::string_view part = path.substr(at, slash - at);
        if (part.empty() || part == "." || part == "..") {
            return false;
        }
        at = slash + 1;
    }
    return true;
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

std::string one_line(std::string_view text) {
    std::string out;
    const std::size_t limit = std::min(text.size(), kMaxReasonBytes);
    out.reserve(limit);
    for (std::size_t i = 0; i < limit; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        out.push_back(c < 0x20 || c == 0x7f ? ' ' : static_cast<char>(c));
    }
    return out;
}

} // namespace

std::string format_share_request(ShareAction action) {
    switch (action) {
    case ShareAction::Setup:
        return "action=setup\n";
    case ShareAction::ResetPassword:
        return "action=reset-password\n";
    case ShareAction::None:
        return {};
    }
    return {};
}

bool parse_share_request(std::string_view text, ShareAction& out) {
    if (text == "action=setup\n") {
        out = ShareAction::Setup;
        return true;
    }
    if (text == "action=reset-password\n") {
        out = ShareAction::ResetPassword;
        return true;
    }
    out = ShareAction::None;
    return false;
}

ShareStatus parse_share_status(std::string_view text) {
    ShareStatus status;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) {
            line.remove_suffix(1);
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            continue;
        }
        const std::string_view key = line.substr(0, eq);
        const std::string_view value = line.substr(eq + 1);
        if (key == "state") {
            status.state = value == "setting-up" ? ShareHelperState::SettingUp
                           : value == "ok"       ? ShareHelperState::Ok
                           : value == "failed"   ? ShareHelperState::Failed
                                                 : ShareHelperState::None;
        } else if (key == "user") {
            status.user = valid_user_name(value) ? std::string(value) : std::string();
        } else if (key == "password") {
            status.password_new = value == "new";
        } else if (key == "reason") {
            status.reason = one_line(value);
        } else if (key == "time") {
            std::from_chars(value.data(), value.data() + value.size(), status.time_s);
        }
    }
    return status;
}

std::string format_share_status(const ShareStatus& status) {
    const char* state = status.state == ShareHelperState::SettingUp ? "setting-up"
                        : status.state == ShareHelperState::Ok      ? "ok"
                        : status.state == ShareHelperState::Failed  ? "failed"
                                                                    : "";
    if (*state == '\0') {
        return {};
    }
    std::string out = std::string("state=") + state + "\n";
    if (valid_user_name(status.user)) {
        out += "user=" + status.user + "\n";
    }
    if (status.state == ShareHelperState::Ok) {
        out += std::string("password=") + (status.password_new ? "new" : "kept") + "\n";
    }
    if (!status.reason.empty()) {
        out += "reason=" + one_line(status.reason) + "\n";
    }
    if (status.time_s > 0) {
        out += "time=" + std::to_string(status.time_s) + "\n";
    }
    return out;
}

std::string parse_share_password(std::string_view text) {
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
        text.remove_suffix(1);
    }
    if (text.size() < 8 || text.size() > 32) {
        return {};
    }
    for (const char ch : text) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c < 0x21 || c > 0x7e) {
            return {};
        }
    }
    return std::string(text);
}

bool smb_conf_has_share(std::string_view conf, std::string_view name) {
    const std::string wanted = lower(name);
    bool inside = false;
    bool found = false;
    bool off = false;
    each_line(conf, [&](std::string_view raw) {
        const std::string_view line = trimmed(raw);
        if (!line.empty() && line.front() == '[') {
            const std::size_t close = line.find(']');
            inside = close != std::string_view::npos &&
                     lower(trimmed(line.substr(1, close - 1))) == wanted;
            found = found || inside;
            return;
        }
        std::string key;
        std::string value;
        if (inside && key_value(line, key, value) && key == "available") {
            const std::string v = lower(value);
            off = v == "no" || v == "false" || v == "0";
        }
    });
    return found && !off;
}

std::string smb_conf_share_user(std::string_view conf, std::string_view name) {
    const std::string wanted = lower(name);
    bool inside = false;
    std::string found;
    each_line(conf, [&](std::string_view raw) {
        const std::string_view line = trimmed(raw);
        if (!line.empty() && line.front() == '[') {
            const std::size_t close = line.find(']');
            inside = close != std::string_view::npos &&
                     lower(trimmed(line.substr(1, close - 1))) == wanted;
            return;
        }
        std::string key;
        std::string value;
        if (inside && key_value(line, key, value) && key == "valid users") {
            std::size_t end = 0;
            while (end < value.size() &&
                   std::isspace(static_cast<unsigned char>(value[end])) == 0 && value[end] != ',') {
                ++end;
            }
            const std::string_view first = std::string_view(value).substr(0, end);
            if (valid_user_name(first)) {
                found = std::string(first);
            }
        }
    });
    return found;
}

std::vector<std::string> smb_conf_includes(std::string_view conf) {
    std::vector<std::string> files;
    each_line(conf, [&](std::string_view line) {
        std::string key;
        std::string value;
        if (key_value(line, key, value) && key == "include" && !value.empty() &&
            value.find('%') == std::string::npos) {
            files.push_back(value);
        }
    });
    return files;
}

bool smb_conf_has_include(std::string_view smb_conf, std::string_view share_conf) {
    const std::string wanted = "include = " + std::string(share_conf);
    bool found = false;
    each_line(smb_conf, [&](std::string_view raw) {
        if (!raw.empty() && raw.back() == '\r') {
            raw.remove_suffix(1);
        }
        if (raw == wanted) {
            found = true;
        }
    });
    return found;
}

std::string smb_conf_with_include(std::string_view smb_conf, std::string_view old_include,
                                  std::string_view new_include) {
    const std::string drop = "include = " + std::string(old_include);
    std::string out;
    out.reserve(smb_conf.size() + new_include.size() + 48);
    std::size_t at = 0;
    while (at < smb_conf.size()) {
        std::size_t end = smb_conf.find('\n', at);
        const bool had_nl = end != std::string_view::npos;
        if (!had_nl) {
            end = smb_conf.size();
        }
        std::string_view line = smb_conf.substr(at, end - at);
        at = had_nl ? end + 1 : end;
        std::string_view bare = line;
        if (!bare.empty() && bare.back() == '\r') {
            bare.remove_suffix(1);
        }
        if (bare == drop) {
            continue;
        }
        out.append(line.data(), line.size());
        if (had_nl) {
            out.push_back('\n');
        }
    }
    if (!out.empty() && out.back() != '\n') {
        out.push_back('\n');
    }
    out += "\n# etude: the network folder\ninclude = " + std::string(new_include) + "\n";
    return out;
}

bool is_excluded_share_interface(std::string_view name) {
    if (name.empty() || name == "lo") {
        return true;
    }
    static constexpr std::array<std::string_view, 13> kExcluded = {
        "tun",   "tap", "wg",     "tailscale", "utun", "ppp",   "zt",
        "ipsec", "vpn", "docker", "br-",       "veth", "virbr",
    };
    for (const std::string_view prefix : kExcluded) {
        if (starts_with(name, prefix)) {
            return true;
        }
    }
    return false;
}

bool is_private_ipv4(std::string_view ipv4) {
    std::array<int, 4> octets{};
    std::size_t at = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        const std::size_t dot = i < 3 ? ipv4.find('.', at) : ipv4.size();
        if (dot == std::string_view::npos || dot == at) {
            return false;
        }
        const std::string_view part = ipv4.substr(at, dot - at);
        if (part.size() > 3) {
            return false;
        }
        int val = 0;
        for (const char ch : part) {
            if (ch < '0' || ch > '9') {
                return false;
            }
            val = val * 10 + (ch - '0');
        }
        if (val > 255) {
            return false;
        }
        octets[i] = val;
        at = dot + 1;
    }
    if (at != ipv4.size() + 1) {
        return false;
    }
    if (octets[0] == 10) {
        return true;
    }
    if (octets[0] == 172 && octets[1] >= 16 && octets[1] <= 31) {
        return true;
    }
    return octets[0] == 192 && octets[1] == 168;
}

std::vector<std::string> select_share_interfaces(const std::vector<NetworkInterface>& all) {
    std::vector<std::string> chosen;
    for (const NetworkInterface& item : all) {
        std::string_view name = item.name;
        const std::size_t at = name.find('@');
        if (at != std::string_view::npos) {
            name = name.substr(0, at);
        }
        if (!valid_interface_name(name) || is_excluded_share_interface(name)) {
            continue;
        }
        if (is_private_ipv4(item.ipv4)) {
            chosen.emplace_back(name);
        }
    }
    std::sort(chosen.begin(), chosen.end());
    chosen.erase(std::unique(chosen.begin(), chosen.end()), chosen.end());
    return chosen;
}

SharePrefs parse_share_prefs(std::string_view text) {
    SharePrefs prefs;
    each_line(text, [&](std::string_view raw) {
        const std::string_view line = trimmed(raw);
        if (line.empty() || line.front() == '#') {
            return;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            return;
        }
        const std::string_view key = trimmed(line.substr(0, eq));
        const std::string_view value = trimmed(line.substr(eq + 1));
        if (key == "disabled") {
            prefs.disabled = value == "yes" || value == "1" || value == "true";
        } else if (key == "created_password" && valid_user_name(value)) {
            prefs.created_password_user = std::string(value);
        } else if (key == "path" && valid_share_path(value)) {
            prefs.path = std::string(value);
        } else if (key == "interfaces") {
            prefs.interfaces_set = true;
            prefs.interfaces.clear();
            std::size_t at = 0;
            while (at < value.size()) {
                while (at < value.size() && value[at] == ' ') {
                    ++at;
                }
                std::size_t end = at;
                while (end < value.size() && value[end] != ' ') {
                    ++end;
                }
                const std::string_view iface = value.substr(at, end - at);
                if (valid_interface_name(iface) && !is_excluded_share_interface(iface)) {
                    prefs.interfaces.emplace_back(iface);
                }
                at = end;
            }
            std::sort(prefs.interfaces.begin(), prefs.interfaces.end());
            prefs.interfaces.erase(std::unique(prefs.interfaces.begin(), prefs.interfaces.end()),
                                   prefs.interfaces.end());
        }
    });
    return prefs;
}

std::string format_share_prefs(const SharePrefs& prefs) {
    std::string out = std::string("disabled=") + (prefs.disabled ? "yes\n" : "no\n");
    if (valid_user_name(prefs.created_password_user)) {
        out += "created_password=" + prefs.created_password_user + "\n";
    }
    if (valid_share_path(prefs.path)) {
        out += "path=" + prefs.path + "\n";
    }
    if (prefs.interfaces_set) {
        out += "interfaces=";
        for (std::size_t i = 0; i < prefs.interfaces.size(); ++i) {
            if (i > 0) {
                out += ' ';
            }
            out += prefs.interfaces[i];
        }
        out += '\n';
    }
    return out;
}

std::string render_share_conf(std::string_view path, std::string_view user,
                              const std::vector<std::string>& interfaces) {
    if (!valid_share_path(path) || !valid_user_name(user) || interfaces.empty()) {
        return {};
    }
    std::string iflist = "lo";
    for (const std::string& name : interfaces) {
        if (!valid_interface_name(name) || is_excluded_share_interface(name)) {
            return {};
        }
        iflist += ' ';
        iflist += name;
    }
    std::string out;
    out.reserve(1024);
    out +=
        "# Written by etude (the network folder). Change it in setup.sh or the helper, not here.\n";
    out += "[global]\n";
    out += "   interfaces = " + iflist + "\n";
    out += "   bind interfaces only = yes\n";
    out += "   hosts allow = 127.0.0.1 10.0.0.0/8 172.16.0.0/12 192.168.0.0/16 169.254.0.0/16 "
           "fe80::/10\n";
    out += "   hosts deny = ALL\n";
    out += "   map to guest = Never\n";
    out += "   restrict anonymous = 2\n";
    out += "   server min protocol = SMB2_10\n";
    out += "   disable netbios = yes\n";
    out += "   smb ports = 445\n";
    out += "   load printers = no\n";
    out += "\n";
    out += "[" + std::string(kShareName) + "]\n";
    out += "   comment = etude songs\n";
    out += "   path = " + std::string(path) + "\n";
    out += "   browseable = yes\n";
    out += "   read only = no\n";
    out += "   guest ok = no\n";
    out += "   valid users = " + std::string(user) + "\n";
    out += "   create mask = 0644\n";
    out += "   directory mask = 0755\n";
    out += "   hide dot files = yes\n";
    out += "   follow symlinks = no\n";
    out += "   wide links = no\n";
    out += "   vfs objects = catia fruit streams_xattr\n";
    out += "   fruit:encoding = native\n";
    out += "   catia:mappings = "
           "0x22:0xf020,0x2a:0xf021,0x3a:0xf022,0x3c:0xf023,0x3e:0xf024,0x3f:0xf025,0x7c:0xf027\n";
    return out;
}

std::string share_windows_address() { return std::string("\\\\") + kShareHost + "\\" + kShareName; }

std::string share_smb_address() { return std::string("smb://") + kShareHost + "/" + kShareName; }

} // namespace etude
