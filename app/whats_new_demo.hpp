// SPDX-License-Identifier: GPL-3.0-or-later
// The "What's new" card for `--whats-new-demo` (headless shots and the icon audit): made-up release
// notes up to a made-up running version, read through the same rules as real ones. No network, no
// file.
#pragma once

#include "ui/whats_new_card.hpp"

#include "etude/update_feed.hpp"

#include <string>
#include <vector>

namespace etude::app {

inline constexpr const char* kWhatsNewDemoVersion = "0.1.4";

// `last_run`: the version the player is said to have run before ("0.1.3": one version's notes,
// "0.1.0": four), or "none" for the card with no notes to show. `current`: the one running.
inline std::vector<ui::VersionNotes>
whats_new_demo_notes(const std::string& last_run,
                     const std::string& current = kWhatsNewDemoVersion) {
    const auto release = [](const char* version, const char* notes) {
        LatestRelease r;
        r.version = version;
        r.notes = notes;
        return r;
    };
    const std::vector<LatestRelease> releases{
        release("0.1.1", "## Fixed\n- The section editor keeps its zoom\n- A song with a pickup "
                         "bar starts on time"),
        release("0.1.2", "## New\n- A card that says what changed after an update\n\n## Fixed\n- "
                         "Faster start on the Pi"),
        release(
            "0.1.3",
            "## Fixed\n- Wait Mode takes a chord played a little unevenly\n- The sheet music no "
            "longer jumps back at a repeat"),
        release(
            "0.1.4",
            "## New\n- Learn: the circle of fifths for every key, with the notes of each scale "
            "and the fingering for both hands\n- Medals show what you earned recently\n\n## "
            "Faster\n"
            "- The song library opens at once\n\n## Fixed\n- A keyboard plugged in during a song "
            "is picked up without a restart"),
    };
    std::vector<ui::VersionNotes> notes;
    for (const LatestRelease* r : releases_since(releases, last_run, current)) {
        notes.push_back({r->version, release_notes_blocks(r->notes)});
    }
    return notes;
}

} // namespace etude::app
