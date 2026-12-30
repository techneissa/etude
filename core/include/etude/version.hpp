// SPDX-License-Identifier: GPL-3.0-or-later
// The version of this build. It comes from the project version in CMakeLists.txt, so a release tag
// `v1.2.3` and the number the app shows are the same one.
#pragma once

#include <string>
#include <string_view>

namespace etude {

// "1.2.3", or "1.2.3-beta.1" for a beta (parse_release_version reads it).
std::string_view app_version();

// True for builds made between releases (ETUDE_RELEASE_BUILD is OFF); false for a tagged release.
bool app_is_dev_build();

// What About and crash reports show: "1.2.3" (or "1.2.3-beta.1") for a release, with " (dev)"
// appended for a build between releases.
std::string app_version_label();

// What `etude --version` prints: "etude 1.2.3", or "etude 1.2.3 (dev)" between releases.
std::string version_line();

} // namespace etude
