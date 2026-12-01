// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/medal_unlock.hpp"

#include "etude/leaderboard.hpp"
#include "etude/progress.hpp"

#include <algorithm>
#include <array>
#include <optional>

namespace etude {

std::vector<NewMedal> medals_earned_since(std::vector<RunRecord> runs,
                                          std::span<const EarAnswer> answers, MedalContext context,
                                          std::int64_t since_utc_ms) {
    std::optional<std::int32_t> last_played;
    const auto played = [&](std::int32_t day) {
        last_played = std::max(day, last_played.value_or(day));
    };

    context.ear = {};
    MedalContext before = context;
    const auto first_new =
        std::stable_partition(runs.begin(), runs.end(), [since_utc_ms](const RunRecord& run) {
            return run.end_utc_s * 1000 < since_utc_ms;
        });
    const std::span<const RunRecord> old(runs.data(),
                                         static_cast<std::size_t>(first_new - runs.begin()));
    for (const RunRecord& run : old) {
        played(run.local_day);
    }
    for (const EarAnswer& answer : answers) {
        context.ear.add(answer);
        if (answer.at_utc_ms < since_utc_ms) {
            before.ear.add(answer);
            played(local_day_from_utc(answer.at_utc_ms / 1000, context.utc_offset_s));
        }
    }
    if (!last_played && context.profile_created_utc_s > 0) {
        last_played = local_day_from_utc(context.profile_created_utc_s, context.utc_offset_s);
    }
    before.today = std::min(context.today, last_played.value_or(context.today));

    const MedalSet had = evaluate_medals(old, before);
    const MedalSet has = evaluate_medals(runs, context);
    std::vector<NewMedal> out;
    for (std::size_t i = 0; i < kAchievementCount; ++i) {
        if (has.tier[i] > had.tier[i]) {
            const NewMedal one{static_cast<Achievement>(i), has.tier[i]};
            merge_new_medals(out, {&one, 1});
        }
    }
    return out;
}

void merge_new_medals(std::vector<NewMedal>& waiting, std::span<const NewMedal> more) {
    for (const NewMedal& medal : more) {
        const auto same = std::find_if(waiting.begin(), waiting.end(), [&](const NewMedal& m) {
            return m.achievement == medal.achievement;
        });
        if (same == waiting.end()) {
            waiting.push_back(medal);
        } else {
            same->tier = std::max(same->tier, medal.tier);
        }
    }
    std::stable_sort(waiting.begin(), waiting.end(),
                     [](const NewMedal& a, const NewMedal& b) { return a.tier < b.tier; });
}

std::vector<RecentMedal> recent_medals(std::span<const RunRecord> runs,
                                       std::span<const EarAnswer> answers, MedalContext context) {
    const std::int32_t today = context.today;
    const auto held_at = [&](std::int32_t day) {
        context.today = day;
        context.ear = {};
        for (const EarAnswer& answer : answers) {
            if (local_day_from_utc(answer.at_utc_ms / 1000, context.utc_offset_s) <= day) {
                context.ear.add(answer);
            }
        }
        return evaluate_medals(runs, context);
    };
    std::array<RecentMedal, kAchievementCount> rose{};
    rose.fill({Achievement::Streak, 0, 0});
    MedalSet had = held_at(today - kRecentMedalDays);
    for (std::int32_t day = today - kRecentMedalDays + 1; day <= today; ++day) {
        const MedalSet has = held_at(day);
        for (std::size_t i = 0; i < kAchievementCount; ++i) {
            if (has.tier[i] > had.tier[i]) {
                rose[i] = {static_cast<Achievement>(i), has.tier[i], day};
            }
        }
        had = has;
    }
    std::vector<RecentMedal> out;
    for (const RecentMedal& medal : rose) {
        if (medal.tier > 0) {
            out.push_back(medal);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const RecentMedal& a, const RecentMedal& b) {
        return a.day != b.day ? a.day > b.day : a.tier > b.tier;
    });
    return out;
}

std::string medal_tiers_text(const MedalSet& set) {
    std::string out;
    for (const std::uint8_t tier : set.tier) {
        out += static_cast<char>('0' + tier);
    }
    return out;
}

bool medal_unseen(std::string_view seen, const RecentMedal& medal) {
    const auto at = static_cast<std::size_t>(medal.achievement);
    const int had = at < seen.size() ? seen[at] - '0' : 0;
    return medal.tier > had;
}

} // namespace etude
