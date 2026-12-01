// SPDX-License-Identifier: GPL-3.0-or-later
// Fits the status text of the top row to its room, with no ImGui in it. The keyboard's name and the
// notes after it (app/status_parts.hpp) are whole parts: when the room is short the lowest-ranked
// note goes first, and so on in the fixed order `StatusRank` lists, so the row never shows a cut
// word or a fragment. When the song's title is the sole note left and does not fit one line, the
// caller may wrap it in the row's height, else drop it whole.
#pragma once

#include "status_parts.hpp"

#include <algorithm>
#include <cstdint>
#include <span>

namespace etude::app::ui {

struct StatusFitInput {
    float room = 0.0f;      // from the start of the text to what follows it (the bar, the gear)
    float label_w = 0.0f;   // the keyboard's name, whole; 0 for none
    float gap = 0.0f;       // between the name and the notes
    float group_gap = 0.0f; // between two notes of different groups
    float dot_gap = 0.0f;   // between two notes of one group: the dot and the spaces round it
    std::uint32_t skip = 0; // bit i: part i excluded (e.g. a title that cannot wrap cleanly)
    std::span<const StatusPart> parts;
    std::span<const float> part_w; // each part's own width, as many as `parts`
};

struct StatusFit {
    bool label = false;      // the keyboard's name shows whole on one line
    std::uint32_t shown = 0; // bit i: part i shows whole on one line
    int wrapped_title = -1;  // sole title part that did not fit one line (caller may wrap it)
    bool shows(int i) const { return (shown >> i & 1u) != 0; }
};

// The width of the parts in `mask` (bit i: part i) side by side, a gap between two.
inline float status_notes_width(const StatusFitInput& in, std::uint32_t mask) {
    float w = 0.0f;
    int prev = -1;
    for (int i = 0; i < static_cast<int>(in.parts.size()); ++i) {
        if ((mask >> i & 1u) == 0) {
            continue;
        }
        if (prev >= 0) {
            w += in.parts[static_cast<std::size_t>(i)].group ==
                         in.parts[static_cast<std::size_t>(prev)].group
                     ? in.dot_gap
                     : in.group_gap;
        }
        w += in.part_w[static_cast<std::size_t>(i)];
        prev = i;
    }
    return w;
}

// The mask of the first `count` parts, all of them.
inline constexpr std::uint32_t all_status_parts(std::size_t count) {
    return count >= 32 ? ~0u : (1u << count) - 1u;
}

inline StatusFit fit_status(const StatusFitInput& in) {
    StatusFit f;
    // When the keyboard's name fits on one line it leads the notes; otherwise only the name is
    // dropped here (the caller may wrap it first) and the notes still fit into the room.
    f.label = in.label_w > 0.0f && in.room >= in.label_w;

    const int n = std::min(static_cast<int>(in.parts.size()), kMaxStatusParts);
    std::uint32_t mask = all_status_parts(static_cast<std::size_t>(n)) & ~in.skip;
    const float lead = f.label ? in.label_w + in.gap : 0.0f;
    while (mask != 0) {
        if (lead + status_notes_width(in, mask) <= in.room) {
            break;
        }
        // The lowest-ranked part still shown goes (the later of two of one rank).
        int lowest = -1;
        for (int i = 0; i < n; ++i) {
            if ((mask >> i & 1u) != 0 &&
                (lowest < 0 || in.parts[static_cast<std::size_t>(i)].rank <=
                                   in.parts[static_cast<std::size_t>(lowest)].rank)) {
                lowest = i;
            }
        }
        const auto idx = static_cast<std::size_t>(lowest);
        if (in.parts[idx].rank == StatusRank::Title && mask == (1u << lowest)) {
            f.wrapped_title = lowest;
            mask = 0;
            break;
        }
        mask &= ~(1u << lowest);
    }
    f.shown = mask;
    return f;
}

} // namespace etude::app::ui
