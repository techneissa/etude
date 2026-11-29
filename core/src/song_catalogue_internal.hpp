// SPDX-License-Identifier: GPL-3.0-or-later
// Internal to the catalogue readers: text helpers they share.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace etude::catalogue_detail {

inline std::vector<std::string_view> split(std::string_view line, char sep) {
    std::vector<std::string_view> out;
    std::size_t at = 0;
    while (true) {
        const std::size_t next = line.find(sep, at);
        out.push_back(line.substr(at, next == std::string_view::npos ? next : next - at));
        if (next == std::string_view::npos) {
            break;
        }
        at = next + 1;
    }
    return out;
}

// `s` without the spaces, tabs and carriage returns at its ends.
inline std::string_view trimmed(std::string_view s) {
    constexpr std::string_view kBlank = " \t\r";
    const std::size_t from = s.find_first_not_of(kBlank);
    return from == std::string_view::npos ? std::string_view()
                                          : s.substr(from, s.find_last_not_of(kBlank) - from + 1);
}

// A path's bytes for a URL: letters, digits and "-._~/," as they are, the rest %XX.
inline std::string url_path(std::string_view path) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    for (const char c : path) {
        const auto u = static_cast<unsigned char>(c);
        if ((u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') ||
            c == '-' || c == '.' || c == '_' || c == '~' || c == '/' || c == ',') {
            out += c;
        } else {
            out += '%';
            out += kHex[u >> 4];
            out += kHex[u & 15];
        }
    }
    return out;
}

} // namespace etude::catalogue_detail
