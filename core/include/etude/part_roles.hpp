// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <vector>

#include "etude/hand.hpp"
#include "etude/song.hpp"

namespace etude {

// What each part of a song is, read before the staff rule (staff_plan.hpp): practised, or
// accompaniment that sounds and can be shown but is never a hand to press. The sheet and the
// falling notes both read it, so they never disagree. A singer beside a piano or other keyboard
// is never a hand to press. Where the file leaves a doubt, a part stays practised.

// Which player of a piano duet the app's user practises.
enum class DuetPart : std::uint8_t { Primo, Secondo };

struct PartRoles {
    std::vector<bool> accompaniment; // along Song::parts; a drum part is false
    // The hand a part's staff name gives ("upper", "pianoDown"), filled only for the piano of a
    // song that sets some part aside; Unknown everywhere else, so a solo piano piece keeps the
    // hands it had.
    std::vector<Hand> staff_hand;
    bool duet = false; // two players: `DuetPart` picks which one is practised
};

// - A keyboard part is one whose program or name says so (instrument.hpp), or one of two MIDI
//   tracks named as a piano's staves ("upper" and "lower", "pianoUp" and "pianoDown", "md" and
//   "mg"); such a name counts only on a track that says nothing else about itself, unless the
//   name itself says piano.
// - Another instrument is accompaniment beside a keyboard part known by its program or name.
// - A singer (is_surely_voice: marked as one beyond doubt) is accompaniment beside any keyboard
//   part, a pair of staff names included.
// - A duet is two keyboard players named as such: "primo" and "secondo" (also "PriUp",
//   "secDown"), or "Piano 1" and "Piano 2" with two staves or two tracks each. The player not
//   chosen is accompaniment.
// - With no keyboard part nothing is set aside.
// A part already flagged `Part::accompaniment` stays one.
PartRoles part_roles(const Song& song, DuetPart duet = DuetPart::Primo);

// True when the song has two players to choose between.
bool is_duet(const Song& song);

} // namespace etude
