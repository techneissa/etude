// SPDX-License-Identifier: GPL-3.0-or-later
// The kept choices as plain types, apart from session_state.hpp: most code needs only these, and
// then a change to the stored settings does not recompile it.
#pragma once

#include <cstdint>

namespace etude {

// How the Learn scale card picks the key, and which hands its Play plays.
enum class LearnPicker : std::uint8_t { Ring, Keys };
enum class LearnHands : std::uint8_t { Both, Right, Left };
enum class LearnDirection : std::uint8_t { Up, Down, UpDown };
// What the Ear card asks (#374): one note to find, or an interval from a note shown: up, down, or
// the two notes together.
enum class LearnEarMode : std::uint8_t { Note, IntervalUp, IntervalDown, Chord };
// How the medal wall shows the achievements: a category at a time as large medals (Category), or
// every category in a row of its own on one screen (Rows).
enum class BadgeWallView : std::uint8_t { Category, Rows };

inline constexpr int kMaxCountInBars = 2;
inline constexpr int kDefaultCountInBars = 1;

// Index 0 is the default of every enum below.
enum class PracticeMode : std::uint8_t {
    FreePlay, // no grading: the song plays or waits for nothing
    Wait,     // the song stops at the hit line until the right notes are down
    Flow,     // the song keeps going and each note is graded
    Follow,   // as Flow, the tempo easing while the player is late (follow_tempo.hpp)
};

// What you hear of the song while you practise (Playback mutes the rest).
// Your own playing always sounds.
enum class PianoPlays : std::uint8_t {
    Nothing,   // Mute: you hear only what you play
    OtherHand, // the hand you are not practising; nothing when you practise both
    Left,
    Right,
    Both, // the whole song: watching it
};

// How the control bar looks when revealed: a full-width strip (the default), floating groups, or a
// centred dock. A UI preference, not part of the look: presets leave it alone.
enum class BarStyle : std::uint8_t {
    Strip,  // a full-width translucent strip
    Groups, // floating button groups with captions under the icons
    Dock,   // a centred floating dock
};

// What the note area shows while a song is open: the falling notes, the song as sheet music, or a
// strip of sheet music above the falling notes. The keyboard stays below in all three. Free play
// (no song) always shows the falling notes.
enum class ViewMode : std::uint8_t {
    Falling,
    Sheet,
    Both,
};

enum class KeyboardChoice : std::uint8_t {
    Auto,    // match the connected device by name (find_profile), else ask
    Profile, // the built-in profile called `keyboard_name`
    Manual,  // `keyboard_lowest` .. `keyboard_highest`
};

// Where the player's notes come from. Typing and the on-screen keys always play.
enum class InputMode : std::uint8_t {
    Midi,       // the MIDI keyboard only; the microphone is never opened
    Microphone, // what the microphone hears; MIDI keyboards are ignored
    Both,       // both at once; a note the microphone hears just after the keyboard sent it is
                // not played twice
};

} // namespace etude
