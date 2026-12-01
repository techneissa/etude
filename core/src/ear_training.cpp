// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/ear_training.hpp"

#include "etude/chord_diagram.hpp"
#include "etude/chord_spelling.hpp"
#include "etude/key_signature.hpp"
#include "etude/look.hpp"
#include "etude/pitch.hpp"
#include "etude/song_builder.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace etude {
namespace {

constexpr int kMaxInterval = 36;

bool question_equal(const EarQuestion& a, const EarQuestion& b) {
    return a.first == b.first && a.second == b.second && a.chord == b.chord;
}

// The chords of the sets, each set's own after the ones before it.
constexpr std::array<ChordQuality, 7> kChords{ChordQuality::Major,      ChordQuality::Minor,
                                              ChordQuality::Diminished, ChordQuality::Augmented,
                                              ChordQuality::Dominant7,  ChordQuality::Major7,
                                              ChordQuality::Minor7};
constexpr std::array<std::size_t, kEarChordSets> kChordSetSizes{2, 4, 7};

} // namespace

std::uint64_t EarRng::next() {
    state_ += 0x9E3779B97F4A7C15ULL;
    std::uint64_t z = state_;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

std::uint64_t EarRng::below(std::uint64_t n) {
    if (n <= 1) {
        return 0;
    }
    // Reject the top sliver of the 64-bit range that would make the low values likelier.
    const std::uint64_t limit = UINT64_MAX - UINT64_MAX % n;
    std::uint64_t v = next();
    while (v >= limit) {
        v = next();
    }
    return v % n;
}

// A note question: a uniformly drawn note of the range, never the same twice in a row.
EarQuestionResult EarTrainer::next_note() {
    EarQuestionResult result;
    const KeyRange range = settings_.range;
    std::vector<int> notes;
    for (int n = range.lowest; n <= range.highest; ++n) {
        if (!(settings_.white_keys_only && is_black_key(n))) {
            notes.push_back(n);
        }
    }
    if (notes.empty()) {
        result.message = "no note of the range can be asked";
        return result;
    }
    EarQuestion q;
    q.kind = EarQuestionKind::Note;
    // Never the same note twice in a row, when there is another.
    for (int attempt = 0; attempt < 64; ++attempt) {
        q.first = q.second = notes[rng_.below(notes.size())];
        if (notes.size() == 1 || !have_previous_ || !question_equal(q, previous_)) {
            break;
        }
    }
    previous_ = q;
    have_previous_ = true;
    result.ok = true;
    result.question = q;
    return result;
}

std::span<const ChordQuality> ear_chord_qualities(int set) {
    const int at = std::clamp(set, 1, kEarChordSets) - 1;
    return std::span<const ChordQuality>(kChords).first(
        kChordSetSizes[static_cast<std::size_t>(at)]);
}

// A chord question: the quality drawn first (so each is as likely), then a root whose chord lies
// inside the range; never the same chord twice in a row, when there is another.
EarQuestionResult EarTrainer::next_chord() {
    EarQuestionResult result;
    const KeyRange range = settings_.range;
    std::vector<std::vector<EarQuestion>> choices; // by quality, its roots that fit
    for (const ChordQuality quality : ear_chord_qualities(settings_.chord_set)) {
        std::vector<EarQuestion> fits;
        for (int root = range.lowest; root <= range.highest; ++root) {
            EarQuestion q;
            q.kind = EarQuestionKind::Chord;
            q.first = root;
            q.chord = quality;
            const EarChordTones tones = ear_chord_tones(q);
            q.second = tones[tones.size() - 1];
            if (range.contains(q.second)) {
                fits.push_back(q);
            }
        }
        if (!fits.empty()) {
            choices.push_back(std::move(fits));
        }
    }
    if (choices.empty()) {
        result.message = "no chord fits on these keys";
        return result;
    }
    EarQuestion q;
    for (int attempt = 0; attempt < 64; ++attempt) {
        const std::vector<EarQuestion>& fits = choices[rng_.below(choices.size())];
        q = fits[rng_.below(fits.size())];
        if (!have_previous_ || !question_equal(q, previous_)) {
            break;
        }
    }
    previous_ = q;
    have_previous_ = true;
    result.ok = true;
    result.question = q;
    return result;
}

EarQuestionResult EarTrainer::next() {
    EarQuestionResult result;
    const KeyRange range = settings_.range;
    if (range.lowest > range.highest || range.lowest < kMidiNoteMin ||
        range.highest > kMidiNoteMax) {
        result.message = "the keyboard range is empty or outside MIDI";
        return result;
    }
    auto usable = [&](int note) {
        return range.contains(note) && !(settings_.white_keys_only && is_black_key(note));
    };

    if (settings_.kind == EarQuestionKind::Note) {
        return next_note();
    }
    if (settings_.kind == EarQuestionKind::Chord) {
        return next_chord();
    }

    if (settings_.min_interval < 1 || settings_.max_interval > kMaxInterval ||
        settings_.min_interval > settings_.max_interval) {
        result.message = "the interval sizes must be within 1.." + std::to_string(kMaxInterval) +
                         " semitones, smallest first";
        return result;
    }
    if (!settings_.allow_ascending && !settings_.allow_descending) {
        result.message = "the interval must be allowed to go up or down";
        return result;
    }
    // Every signed interval size that has at least one first note for which both notes fit.
    struct Choice {
        int semitones;
        std::vector<int> firsts;
    };
    std::vector<Choice> choices;
    for (int size = settings_.min_interval; size <= settings_.max_interval; ++size) {
        for (int sign : {1, -1}) {
            if ((sign < 0 && !settings_.allow_descending) ||
                (sign > 0 && !settings_.allow_ascending)) {
                continue;
            }
            Choice c{sign * size, {}};
            for (int first = range.lowest; first <= range.highest; ++first) {
                if (usable(first) && usable(first + c.semitones)) {
                    c.firsts.push_back(first);
                }
            }
            if (!c.firsts.empty()) {
                choices.push_back(std::move(c));
            }
        }
    }
    if (choices.empty()) {
        result.message = "no pair of notes of the range makes an interval of that size";
        return result;
    }
    // Draw the size first and then the direction, so small and large intervals are equally
    // likely: pick among the distinct sizes, then among the directions that exist for it.
    EarQuestion q;
    q.kind = EarQuestionKind::Interval;
    for (int attempt = 0; attempt < 64; ++attempt) {
        std::vector<int> sizes;
        for (const Choice& c : choices) {
            if (sizes.empty() || sizes.back() != std::abs(c.semitones)) {
                sizes.push_back(std::abs(c.semitones));
            }
        }
        const int size = sizes[rng_.below(sizes.size())];
        std::vector<const Choice*> directions;
        for (const Choice& c : choices) {
            if (std::abs(c.semitones) == size) {
                directions.push_back(&c);
            }
        }
        const Choice& pick = *directions[rng_.below(directions.size())];
        q.first = pick.firsts[rng_.below(pick.firsts.size())];
        q.second = q.first + pick.semitones;
        if (!have_previous_ || !question_equal(q, previous_)) {
            break;
        }
    }
    previous_ = q;
    have_previous_ = true;
    result.ok = true;
    result.question = q;
    return result;
}

EarChordTones ear_chord_tones(const EarQuestion& q) {
    EarChordTones tones;
    if (q.kind == EarQuestionKind::Chord) {
        const unsigned mask = chord_quality_mask(q.chord);
        for (int step = 0; step < 12 && tones.count < tones.note.size(); ++step) {
            if ((mask >> step & 1U) != 0) {
                tones.note[tones.count++] = q.first + step;
            }
        }
    }
    return tones;
}

int ear_chord_tone(const EarQuestion& q, int played_note, bool ignore_octave) {
    if (!is_valid_note(played_note)) {
        return -1;
    }
    const EarChordTones tones = ear_chord_tones(q);
    for (std::size_t i = 0; i < tones.size(); ++i) {
        if (ignore_octave ? pitch_class(played_note) == pitch_class(tones[i])
                          : played_note == tones[i]) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

EarChordPress EarChordAnswer::press(const EarQuestion& q, int played_note, bool ignore_octave) {
    const int tone = ear_chord_tone(q, played_note, ignore_octave);
    if (tone < 0) {
        return EarChordPress::Wrong;
    }
    int& key = keys[static_cast<std::size_t>(tone)];
    if (key >= 0) {
        return EarChordPress::Repeat;
    }
    key = played_note;
    const auto in = static_cast<std::size_t>(
        std::count_if(keys.begin(), keys.end(), [](int k) { return k >= 0; }));
    return in == ear_chord_tones(q).size() ? EarChordPress::Complete : EarChordPress::Found;
}

bool EarChordAnswer::holds(int note) const {
    return note >= 0 && std::find(keys.begin(), keys.end(), note) != keys.end();
}

const char* ear_chord_words(ChordQuality quality) {
    switch (quality) {
    case ChordQuality::Major:
        return "major";
    case ChordQuality::Minor:
        return "minor";
    case ChordQuality::Diminished:
        return "diminished";
    case ChordQuality::Augmented:
        return "augmented";
    case ChordQuality::Dominant7:
        return "7th";
    case ChordQuality::Major7:
        return "major 7th";
    case ChordQuality::Minor7:
        return "minor 7th";
    default:
        return "";
    }
}

std::string ear_note_spelling(const EarQuestion& q, int note, NameSpelling spelling) {
    if (!is_valid_note(note)) {
        return {};
    }
    bool flats = false;
    if (spelling == NameSpelling::ByKey && q.kind == EarQuestionKind::Chord &&
        q.chord != ChordQuality::None) {
        const int root = pitch_class(q.first);
        const Chord chord{true, root, q.chord, root};
        const KeyChange key = key_from_pitch_class(
            0, root, chord_is_minor_like(q.chord) ? KeyMode::Minor : KeyMode::Major);
        const ChordSpelling cs = spell_chord(chord, &key);
        if (is_black_key(note)) {
            const std::string tone = chord_tone_name(chord, cs, pitch_class(note - q.first));
            if (!tone.empty()) {
                return tone;
            }
        }
        flats = key_spells_flats(&key);
    }
    LookSettings look;
    look.name_mode = NameMode::Letters;
    look.names_spelling = spelling;
    return note_short_label(note, with_spelling_for_key(look, flats));
}

bool check_pitch_answer(const EarQuestion& q, int played_note, bool ignore_octave) {
    if (q.kind == EarQuestionKind::Chord) {
        return ear_chord_tone(q, played_note, ignore_octave) >= 0;
    }
    if (!is_valid_note(played_note)) {
        return false;
    }
    const int want = expected_pitch(q);
    return ignore_octave ? pitch_class(played_note) == pitch_class(want) : played_note == want;
}

std::string interval_name(int semitones) {
    static constexpr std::array<const char*, 13> kNames = {
        "unison",      "minor 2nd", "major 2nd", "minor 3rd", "major 3rd", "perfect 4th", "tritone",
        "perfect 5th", "minor 6th", "major 6th", "minor 7th", "major 7th", "octave"};
    const int size = std::abs(semitones);
    if (size < static_cast<int>(kNames.size())) {
        return kNames[static_cast<std::size_t>(size)];
    }
    return std::to_string(size) + " semitones";
}

Song ear_question_song(const EarQuestion& q, const ExerciseSettings& play) {
    Song song;
    const int ppq = std::clamp(play.ticks_per_quarter, 1, 32767);
    song.tempo = make_tempo_map(ppq, play.bpm);
    song.time_signatures = {TimeSignature{0, 4, 4}};
    const auto beat = std::max<std::int64_t>(1, std::llround(std::max(play.note_beats, 0.0) * ppq));
    auto add = [&](std::int64_t start, std::int64_t length, int pitch) {
        Note n;
        n.start_tick = start;
        n.end_tick = start + length;
        n.pitch = static_cast<std::uint8_t>(std::clamp(pitch, 0, 127));
        n.velocity = static_cast<std::uint8_t>(std::clamp(play.velocity, 1, 127));
        n.track = 1;
        song.notes.push_back(n);
    };
    if (q.kind == EarQuestionKind::Note) {
        add(0, beat, q.first);
    } else if (q.kind == EarQuestionKind::Chord) {
        for (const int tone : ear_chord_tones(q)) {
            add(0, 2 * beat, tone);
        }
    } else {
        add(0, beat, q.first);
        add(beat, beat, q.second);
    }
    finish_song(song);
    return song;
}

} // namespace etude
