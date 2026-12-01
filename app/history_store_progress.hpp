// SPDX-License-Identifier: GPL-3.0-or-later
// What the history store takes and gives for the Progress page (core progress_view.hpp).
#pragma once

#include "etude/medal_eval.hpp"
#include "etude/medal_unlock.hpp"
#include "etude/progress_view.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace etude::app {

struct ProgressRequest {
    std::int64_t profile_id = 0; // whose page; 0 is the active profile when the request is made
    std::int32_t today = 0;      // the local day key the page is for
    int goal_minutes = 0;        // that profile's daily goal as it is now (0: none)
    // What the medals need of each profile, taken from the frame's profiles when the request is
    // made (the history thread has the runs, not the settings): when it was made, and the daily
    // goal its saved settings hold. That text is written on leaving a profile, so for `profile_id`
    // itself `goal_minutes` above is the one that counts.
    struct Person {
        std::int64_t id = 0;
        std::int64_t created_utc_s = 0;
        int goal_minutes = 0;
    };
    std::vector<Person> people{};
    // Seconds east of UTC here (Anniversary counts local days), and which songs are versions of one piece
    // (the library's grouping, by content hash): both from the frame thread, like `people`.
    std::int32_t utc_offset_s = 0;
    std::shared_ptr<const PieceMap> pieces{};
    // The Medals tab asks: also work out the view's recent medals.
    bool recent = false;
    // Not 0: instead of the page's numbers, answer take_new_medals() with the medals that
    // `profile_id` earned by what it played since this moment (UTC milliseconds).
    std::int64_t new_since_ms = 0;
};

struct NewMedalsAnswer {
    std::int64_t profile_id = 0;
    std::vector<NewMedal> medals;
};

struct ProgressAnswer {
    std::uint64_t serial = 0;
    // Built on the history thread from every profile's runs in the database. Null only when the
    // store closed or the database was unusable before it could answer.
    std::shared_ptr<const ProgressView> view;
};

} // namespace etude::app
