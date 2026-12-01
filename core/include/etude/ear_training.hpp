// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "etude/chord.hpp"
#include "etude/exercises.hpp"
#include "etude/keyboard.hpp"
#include "etude/song.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace etude {

enum class NameSpelling : std::uint8_t;

// SplitMix64. Own generator, not <random>, so a seed gives the same questions on every platform
// and standard library (and on the iPad).
class EarRng {
  public:
    explicit EarRng(std::uint64_t seed) : state_(seed) {}
    std::uint64_t next();
    // Uniform in 0..n-1 with no modulo bias; 0 when n is 0 or 1.
    std::uint64_t below(std::uint64_t n);

  private:
    std::uint64_t state_;
};

enum class EarQuestionKind : std::uint8_t {
    Note,     // the piano plays one note; find it
    Interval, // the piano plays a note and a second one; name the interval or find the second note
    Chord,    // the piano plays a chord's notes at once; find every one
};

// The chord sets a Chord question is drawn from: 1 major and minor triads, 2 diminished and
// augmented too, 3 sevenths too (dominant, major and minor). Each holds the ones before it.
inline constexpr int kEarChordSets = 3;
// The qualities of set `set` (clamped to 1..kEarChordSets).
std::span<const ChordQuality> ear_chord_qualities(int set);

struct EarSettings {
    KeyRange range = kRange61; // every note asked lies inside it
    EarQuestionKind kind = EarQuestionKind::Note;
    int min_interval = 1; // semitones, for Interval; 1..36
    int max_interval = 12;
    bool allow_ascending = true;  // Interval: the second note may be higher
    bool allow_descending = true; // or lower (both off is an error; ascending off asks downward only)
    int chord_set = 1;            // Chord: 1..kEarChordSets
    bool white_keys_only = false; // every note asked is a white key (not for Chord)
};

struct EarQuestion {
    EarQuestionKind kind = EarQuestionKind::Note;
    int first = 60;  // the note played first; for Note, the note to find; for Chord, the root
    int second = 60; // Interval: the note that makes the interval; for Chord, the top note
    ChordQuality chord = ChordQuality::None; // Chord: the chord on `first`, in root position

    // Signed size: positive when the second note is higher.
    int semitones() const { return second - first; }
};

struct EarQuestionResult {
    bool ok = false;
    std::string message; // why no question could be made
    EarQuestion question;
};

// Draws ear-training questions from a seeded generator: the same seed and settings always give the
// same questions, in order. A single-note question is a uniformly drawn note of the range; an
// interval question draws the interval size uniformly first (so a small interval is as likely as a
// large one), then its direction, then a first note for which both notes fit. The same question
// is never asked twice in a row when the settings allow another.
//
// Errors, not questions: a range that is empty or outside MIDI, an interval range outside 1..36 or
// reversed, no pair of notes that fits (a range narrower than the smallest interval), and white
// keys only on a range with none.
class EarTrainer {
  public:
    EarTrainer(std::uint64_t seed, const EarSettings& settings) : rng_(seed), settings_(settings) {}

    EarQuestionResult next();

  private:
    EarQuestionResult next_note();
    EarQuestionResult next_chord();

    EarRng rng_;
    EarSettings settings_;
    bool have_previous_ = false;
    EarQuestion previous_;
};

// A chord's notes, the root first and ascending. A fixed array: the card asks for them while it
// draws every key, and that allocates nothing.
struct EarChordTones {
    std::array<int, 4> note{};
    std::size_t count = 0;

    std::size_t size() const { return count; }
    int operator[](std::size_t i) const { return note[i]; }
    const int* begin() const { return note.data(); }
    const int* end() const { return note.data() + count; }
};

// A Chord question's notes; none for the other kinds.
EarChordTones ear_chord_tones(const EarQuestion& q);

// Which of those notes `played_note` is (0 the root), with `ignore_octave` any note of its pitch
// class; -1 when it is none of them.
int ear_chord_tone(const EarQuestion& q, int played_note, bool ignore_octave = false);

// What a key pressed does to a chord's answer.
enum class EarChordPress : std::uint8_t {
    Wrong,    // not one of the chord's notes: the answer is wrong
    Repeat,   // a note already in (in this octave, or with any octave another): nothing changes
    Found,    // a note of the chord, with others still to find
    Complete, // the last of them: the answer is right
};

// A chord's answer, built note by note, in any order.
struct EarChordAnswer {
    std::array<int, 4> keys{-1, -1, -1, -1}; // by tone, the key pressed (-1: not yet)

    EarChordPress press(const EarQuestion& q, int played_note, bool ignore_octave);
    // Whether `note` is one of the keys pressed.
    bool holds(int note) const;
};

// "major", "minor", "diminished", "augmented", "7th", "major 7th" or "minor 7th": a chord's name
// after its root. Empty for a quality no set holds.
const char* ear_chord_words(ChordQuality quality);

// How `note` is spelled on the Ear card ("C", "F#", "Eb"): Sharps always uses sharps, Flats always
// uses flats, and ByKey spells a Chord question's black-key tones from its own key (`spell_chord`,
// `chord_tone_name`) and other black keys by that key's signature (Note and Interval questions have
// no key and use sharps). White keys are always natural letters. Empty for notes outside 0..127.
std::string ear_note_spelling(const EarQuestion& q, int note, NameSpelling spelling);

// The pitch the player is asked to find: `first` for a note question, `second` for an interval. A
// chord asks for each of `ear_chord_tones`.
inline int expected_pitch(const EarQuestion& q) {
    return q.kind == EarQuestionKind::Interval ? q.second : q.first;
}

// True when `played_note` is that pitch (for a chord, one of its notes), or with `ignore_octave`
// any note of its pitch class. Notes outside 0..127 are never right.
bool check_pitch_answer(const EarQuestion& q, int played_note, bool ignore_octave = false);

// "unison", "minor 2nd", ..., "tritone", ..., "octave" for 0..12 (the sign is ignored); anything
// larger is "N semitones".
std::string interval_name(int semitones);

// The question as a Song to play: one note, two notes one after the other (`note_beats` each), or
// a chord's notes together for `2 * note_beats`. Uses the tempo, tick rate, note length and
// velocity of `play`; its keyboard range is not used.
Song ear_question_song(const EarQuestion& q, const ExerciseSettings& play = {});

} // namespace etude
