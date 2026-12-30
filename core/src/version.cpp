// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/version.hpp"

#ifndef ETUDE_VERSION_STRING
#error "the build must define ETUDE_VERSION_STRING (core/CMakeLists.txt does)"
#endif
#ifndef ETUDE_DEV_BUILD
#error "the build must define ETUDE_DEV_BUILD (core/CMakeLists.txt does)"
#endif

namespace etude {

std::string_view app_version() {
    return ETUDE_VERSION_STRING;
}

bool app_is_dev_build() { return ETUDE_DEV_BUILD != 0; }

std::string app_version_label() {
    std::string label(app_version());
    if (app_is_dev_build()) {
        label += " (dev)";
    }
    return label;
}

std::string version_line() { return "etude " + app_version_label(); }

} // namespace etude
