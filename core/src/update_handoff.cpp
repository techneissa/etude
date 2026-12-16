// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/update_handoff.hpp"

#include "etude/semver.hpp"

#include <charconv>
#include <cstddef>
#include <utility>

namespace etude {

namespace {

constexpr std::size_t kMaxValue = 300;

std::string_view trimmed(std::string_view s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) {
        s.remove_suffix(1);
    }
    return s;
}

} // namespace

std::string format_update_request(const UpdateRequest& request) {
    if (!parse_release_version(request.version) || (request.restore && !request.older)) {
        return {};
    }
    return "version=" + request.version + "\n" + (request.older ? "older=yes\n" : "") +
           (request.restore ? "data=restore\n" : "");
}

std::string format_update_request(std::string_view version) {
    return format_update_request(UpdateRequest{std::string(version), false, false});
}

bool parse_update_request(std::string_view text, UpdateRequest& out) {
    constexpr std::string_view kVersion = "version=";
    if (text.substr(0, kVersion.size()) != kVersion) {
        return false;
    }
    const std::size_t end = text.find('\n');
    if (end == std::string_view::npos) {
        return false;
    }
    UpdateRequest read;
    read.version = std::string(text.substr(kVersion.size(), end - kVersion.size()));
    read.older = text.substr(end + 1).substr(0, 10) == "older=yes\n";
    const std::size_t after = end + 1 + (read.older ? 10 : 0);
    read.restore = text.substr(after) == "data=restore\n";
    const std::string again = format_update_request(read);
    if (again.empty() || again != text) {
        return false;
    }
    out = std::move(read);
    return true;
}

RequestOrder request_order(std::string_view running, std::string_view version, bool older) {
    switch (compare_versions(version, running)) {
    case VersionOrder::Newer:
        return RequestOrder::Newer;
    case VersionOrder::Older:
        return older ? RequestOrder::OlderConfirmed : RequestOrder::OlderNotConfirmed;
    default:
        return RequestOrder::Same;
    }
}

OlderData older_data_plan(std::uint32_t installed_format, std::uint32_t target_format,
                          bool backup_ready) {
    if (installed_format != 0 && target_format >= installed_format) {
        return OlderData::Keep;
    }
    return backup_ready ? OlderData::Restore : OlderData::NoBackup;
}

std::string format_update_ready(std::string_view version) { return format_update_request(version); }

UpdateStatus parse_update_status(std::string_view text) {
    UpdateStatus status;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        const std::string_view line = trimmed(text.substr(at, end - at));
        at = end + 1;
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) {
            continue;
        }
        const std::string_view key = line.substr(0, eq);
        std::string_view value = line.substr(eq + 1);
        if (value.size() > kMaxValue) {
            value = value.substr(0, kMaxValue);
        }
        if (key == "state") {
            status.state = value == "applying"      ? UpdateState::Applying
                           : value == "ok"          ? UpdateState::Ok
                           : value == "rolled-back" ? UpdateState::RolledBack
                           : value == "failed"      ? UpdateState::Failed
                                                    : UpdateState::None;
        } else if (key == "version") {
            status.version = parse_release_version(value) ? std::string(value) : std::string();
        } else if (key == "from") {
            status.from = parse_release_version(value) ? std::string(value) : std::string();
        } else if (key == "reason") {
            status.reason.clear();
            for (const char c : value) {
                status.reason.push_back(static_cast<unsigned char>(c) < 0x20 ? ' ' : c);
            }
        } else if (key == "data") {
            status.data.clear();
            for (const char c : value) {
                status.data.push_back(static_cast<unsigned char>(c) < 0x20 ? ' ' : c);
            }
        } else if (key == "time") {
            std::from_chars(value.data(), value.data() + value.size(), status.time_s);
        }
    }
    return status;
}

} // namespace etude
