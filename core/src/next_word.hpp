// SPDX-License-Identifier: GPL-3.0-or-later
// Taking blank-separated words off a text. Internal to core.
#pragma once

#include <string_view>

namespace etude {

// The next blank-separated word; `rest` moves past it and the blanks after it.
inline std::string_view next_word(std::string_view& rest) {
    const std::size_t end = rest.find(' ');
    const std::string_view word = rest.substr(0, end);
    rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end);
    while (!rest.empty() && rest.front() == ' ') {
        rest.remove_prefix(1);
    }
    return word;
}

} // namespace etude
