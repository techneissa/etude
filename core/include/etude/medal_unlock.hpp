// SPDX-License-Identifier: GPL-3.0-or-later
// A medal tier newly reached, which the app celebrates once playing has ended. Pure.
#pragma once

#include "etude/medal_eval.hpp"
#include "etude/medals.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace etude {

struct NewMedal {
    Achievement achievement = Achievement::Streak;
    int tier = 1; // 1 .. 8, the highest one just reached

    friend bool operator==(const NewMedal&, const NewMedal&) = default;
};

// What the play since `since_utc_ms` earned: the medals of every run and Ear answer, against those
// of the ones before that moment as they stood on the last day played then (so an anniversary
// passed since is new too). One entry an achievement that rose, at its highest tier, lowest tier
// first. Both are counted with the same goal and pieces, so a change of those alone earns nothing.
// `runs` and `answers` are one profile's, as the history keeps them (`runs` is taken, to be put in
// two parts); `context.ear` is not read.
std::vector<NewMedal> medals_earned_since(std::vector<RunRecord> runs,
                                          std::span<const EarAnswer> answers, MedalContext context,
                                          std::int64_t since_utc_ms);

// Adds `more` to medals still waiting to be shown: an achievement stands once, at its highest tier,
// and the list stays lowest tier first.
void merge_new_medals(std::vector<NewMedal>& waiting, std::span<const NewMedal> more);

// The days a medal stays in "Recently earned": today and the six before it.
inline constexpr int kRecentMedalDays = 7;

// A tier reached in the last kRecentMedalDays days, and the local day it was reached.
struct RecentMedal {
    Achievement achievement = Achievement::Streak;
    int tier = 1;
    std::int32_t day = 0;

    friend bool operator==(const RecentMedal&, const RecentMedal&) = default;
};

// One entry an achievement that rose in those days, at its highest tier and the day it got there:
// newest first, then the highest tier. The medals as they stood at the end of each day, counted
// with the same goal and pieces; `context.today` is the last day and `context.ear` is not read.
std::vector<RecentMedal> recent_medals(std::span<const RunRecord> runs,
                                       std::span<const EarAnswer> answers, MedalContext context);

// The tiers held, a digit an achievement: what the Medals page keeps of a visit.
std::string medal_tiers_text(const MedalSet& set);
// Whether `medal` was reached after the visit that kept `seen` (empty: no visit yet).
bool medal_unseen(std::string_view seen, const RecentMedal& medal);

} // namespace etude
