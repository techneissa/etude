// SPDX-License-Identifier: GPL-3.0-or-later
// A medal tier newly reached, which the app celebrates once playing has ended. Pure.
#pragma once

#include "etude/medal_eval.hpp"
#include "etude/medals.hpp"

#include <cstdint>
#include <span>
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

} // namespace etude
