// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/library.hpp"

#include "library_internal.hpp"

#include "etude/content_hash.hpp"
#include "etude/ear_training.hpp"
#include "etude/hand_split.hpp"
#include "etude/melody_shape.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <new>

namespace etude {

// ---- Keyboard fit

KeyboardFit fit_to_keyboard(int lowest, int highest, KeyRange range) {
    KeyboardFit out;
    if (lowest < 0 || highest < lowest) {
        return out;
    }
    // A shift s fits when lowest + s >= range.lowest and highest + s <= range.highest.
    int low = std::max(range.lowest - lowest, -kMaxTransposeSemitones);
    int high = std::min(range.highest - highest, kMaxTransposeSemitones);
    if (low > high) {
        out.fit = KeyFit::TooWide;
    } else if (low > 0) {
        out.fit = KeyFit::FitsWithShift;
        out.semitones = low;
    } else if (high < 0) {
        out.fit = KeyFit::FitsWithShift;
        out.semitones = high;
    }
    return out;
}

// ---- Entries

namespace {

SongEntry build_entry_titled(const Song& loaded, std::uint64_t hash, std::string title,
                             const SongDifficulty* rated = nullptr) {
    // Hand counts and difficulty are read after the hand split, so a song whose tracks have no
    // hand names does not show "0 left, 0 right". A song that is split already is read as it is.
    Song split;
    const bool needs_split = needs_hand_split(loaded);
    if (needs_split) {
        split = with_split_hands(loaded);
    }
    const Song& song = needs_split ? split : loaded;
    SongEntry e;
    e.hash = hash;
    e.title = std::move(title);
    e.title_key = fold_for_search(e.title);
    e.duration_s = song.duration_s;
    e.bar_count = static_cast<int>(song.measures.size());
    int lowest = 128;
    int highest = -1;
    for (const Note& n : song.notes) {
        if (n.drum || n.accompaniment) {
            continue;
        }
        ++e.note_count;
        (n.hand == Hand::Left    ? e.left_notes
         : n.hand == Hand::Right ? e.right_notes
                                 : e.unknown_notes) += 1;
        lowest = std::min<int>(lowest, n.pitch);
        highest = std::max<int>(highest, n.pitch);
    }
    if (highest >= 0) {
        e.lowest_pitch = lowest;
        e.highest_pitch = highest;
    }
    e.duet = is_duet(song);
    const MelodyShape shape = melody_shape(song);
    e.left_keys = shape.left.keys();
    e.right_keys = shape.right.keys();
    if (rated != nullptr) {
        e.half_stars = rated->half_stars;
    } else {
        e.half_stars = rate_song(song).half_stars;
    }
    e.difficulty = level_of_half_stars(e.half_stars);
    e.melody = melody_contour(song);
    return e;
}

SongEntry build_entry(const Song& loaded, std::span<const std::uint8_t> bytes,
                      std::string_view file_name, std::string_view sequence_name,
                      const SongDifficulty* rated) {
    return build_entry_titled(loaded, content_hash(bytes.data(), bytes.size()),
                              choose_title(file_name, sequence_name), rated);
}

} // namespace

SongEntry make_abc_entry(const Song& song, std::uint64_t hash, std::string_view tune_title,
                         std::string_view file_name, std::string_view tune_address,
                         bool in_collection, std::string_view composer,
                         const SongDifficulty* rated) {
    // The T: title names the tune; the file name stands in when there is none, with the tune's
    // address after it when the file holds several.
    std::string title = clean_text(utf8_from_midi_text(tune_title));
    if (!usable_title(title)) {
        title = title_from_file_name(file_name);
        if (!usable_title(title)) {
            title = "Untitled";
        }
        if (in_collection && !tune_address.empty()) {
            title += " " + std::string(tune_address);
        }
    }
    SongEntry e = build_entry_titled(song, hash, std::move(title), rated);
    e.composer = clean_text(utf8_from_midi_text(composer));
    return e;
}

SongEntry make_song_entry(const Song& song, std::span<const std::uint8_t> bytes,
                          std::string_view file_name, const SongDifficulty* rated) {
    return build_entry(song, bytes, file_name, midi_sequence_name(bytes), rated);
}

SongEntry make_song_entry(const Song& song, std::span<const std::uint8_t> bytes,
                          std::string_view file_name, std::string_view score_title,
                          std::string_view composer, const SongDifficulty* rated) {
    SongEntry e = build_entry(song, bytes, file_name, score_title, rated);
    e.composer = clean_text(utf8_from_midi_text(composer));
    return e;
}

namespace {

LibraryLoad load_entry(std::span<const std::uint8_t> bytes, std::string_view file_name,
                       const LibraryLoadOptions& options) {
    LibraryLoad out;
    out.format = sniff_song_format(bytes);
    if (out.format == SongFileFormat::Abc) {
        AbcOptions abc;
        abc.tune = options.tune;
        abc.chords_as_left_hand = options.abc_chords;
        std::vector<AbcTune> listed_here;
        if (options.abc_tunes == nullptr) {
            listed_here = list_abc_tunes(bytes);
        }
        const std::vector<AbcTune>& tunes =
            options.abc_tunes != nullptr ? *options.abc_tunes : listed_here;
        const AbcTune* found = nullptr;
        for (const AbcTune& t : tunes) {
            if (options.tune.empty() || t.address == options.tune) {
                found = &t;
                break;
            }
        }
        out.error = MidiFileError::NotMidi;
        if (found == nullptr) {
            out.score_error = ScoreFileError::NotScore;
            out.message = "the file has no tune " + options.tune;
            return out;
        }
        abc.listed = found;
        ScoreLoadResult r = load_abc(bytes, abc);
        out.message = r.message;
        out.score_error = r.error;
        if (!r.ok) {
            return out;
        }
        out.error = MidiFileError::None;
        out.ok = true;
        if (options.split_hands && needs_hand_split(r.song)) {
            options.split_hands(r.song, found->hash, options.abc_chords);
        }
        out.entry = make_abc_entry(r.song, found->hash, r.title, file_name, found->address,
                                   tunes.size() > 1, r.composer);
        return out;
    }
    if (out.format == SongFileFormat::Xml || out.format == SongFileFormat::Zip) {
        ScoreLoadResult r = load_score(bytes);
        out.error = MidiFileError::NotMidi;
        out.message = r.message;
        out.score_error = r.error;
        if (!r.ok) {
            return out;
        }
        out.error = MidiFileError::None;
        out.ok = true;
        if (options.split_hands && needs_hand_split(r.song)) {
            options.split_hands(r.song, content_hash(bytes.data(), bytes.size()), false);
        }
        out.entry = make_song_entry(r.song, bytes, file_name, r.title, r.composer);
        return out;
    }
    MidiLoadResult r = load_midi(bytes);
    out.error = r.error;
    out.message = r.message;
    if (!r.ok) {
        return out;
    }
    out.ok = true;
    if (options.split_hands && needs_hand_split(r.song)) {
        options.split_hands(r.song, content_hash(bytes.data(), bytes.size()), false);
    }
    out.entry = make_song_entry(r.song, bytes, file_name);
    return out;
}

} // namespace

LibraryLoad load_library_entry(std::span<const std::uint8_t> bytes, std::string_view file_name,
                               const LibraryLoadOptions& options) {
    MidiFileError error = MidiFileError::Corrupt;
    try {
        return load_entry(bytes, file_name, options);
    } catch (const std::bad_alloc&) {
        error = MidiFileError::TooLarge;
    } catch (...) {
    }
    LibraryLoad out;
    out.error = error;
    out.message = "the file could not be read";
    return out;
}

namespace {

// Takes runs[i], not a repeat of an earlier run, into its song's summary.
void count_run(std::unordered_map<std::uint64_t, SongPlays>& plays, std::span<const RunRecord> runs,
               std::size_t i) {
    const RunRecord& r = runs[i];
    if (r.song_hash == 0) {
        return;
    }
    SongPlays& p = plays[r.song_hash];
    ++p.runs;
    p.last_run_index = static_cast<int>(i);
    p.last_day = r.local_day;
    if (r.all.graded >= kMinGradedForBest) {
        const int permille = static_cast<int>(std::lround(r.all.accuracy().value_or(0.0) * 1000.0));
        p.best_permille = std::max(p.best_permille, permille);
    }
}

std::uint64_t hash_key_fields(std::int64_t start_utc_s, std::uint64_t song_hash,
                              std::int32_t speed_percent, std::int32_t transpose_semitones,
                              std::uint8_t mode, std::uint8_t hands) {
    const std::uint64_t packed =
        (static_cast<std::uint64_t>(static_cast<std::uint32_t>(speed_percent)) << 32) |
        (static_cast<std::uint64_t>(static_cast<std::uint16_t>(transpose_semitones)) << 16) |
        (static_cast<std::uint64_t>(mode) << 8) | static_cast<std::uint64_t>(hands);
    std::uint64_t h = EarRng{static_cast<std::uint64_t>(start_utc_s)}.next();
    h ^= EarRng{song_hash + 0x517cc1b727220a95ULL}.next();
    h ^= EarRng{packed}.next();
    return h;
}

std::uint64_t hash_run_key(const RunRecord& r) {
    return hash_key_fields(r.start_utc_s, r.song_hash, r.speed_percent, r.transpose_semitones,
                           static_cast<std::uint8_t>(r.mode), static_cast<std::uint8_t>(r.hands));
}

} // namespace

void PlaySummariser::KeySet::clear() {
    slots.clear();
    count = 0;
}

void PlaySummariser::KeySet::reserve(std::size_t expected) {
    std::size_t cap = 16;
    while (cap * 7 < expected * 10) {
        cap <<= 1;
    }
    if (cap <= slots.size()) {
        return;
    }
    std::vector<RunKey> next(cap);
    const std::size_t mask = cap - 1;
    for (const RunKey& k : slots) {
        if (!k.occupied) {
            continue;
        }
        std::size_t idx =
            static_cast<std::size_t>(hash_key_fields(k.start_utc_s, k.song_hash, k.speed_percent,
                                                     k.transpose_semitones, k.mode, k.hands)) &
            mask;
        while (next[idx].occupied) {
            idx = (idx + 1) & mask;
        }
        next[idx] = k;
    }
    slots = std::move(next);
}

bool PlaySummariser::KeySet::insert(const RunRecord& r) {
    if (slots.empty() || (count + 1) * 10 >= slots.size() * 7) {
        reserve(std::max<std::size_t>(count + 1, 16));
    }
    const std::uint8_t mode = static_cast<std::uint8_t>(r.mode);
    const std::uint8_t hands = static_cast<std::uint8_t>(r.hands);
    const std::size_t mask = slots.size() - 1;
    std::size_t idx = static_cast<std::size_t>(hash_run_key(r)) & mask;
    for (;;) {
        RunKey& slot = slots[idx];
        if (!slot.occupied) {
            slot = RunKey{r.start_utc_s, r.song_hash, r.speed_percent, r.transpose_semitones, mode,
                          hands,         true};
            ++count;
            return true;
        }
        if (slot.start_utc_s == r.start_utc_s && slot.song_hash == r.song_hash &&
            slot.mode == mode && slot.hands == hands && slot.speed_percent == r.speed_percent &&
            slot.transpose_semitones == r.transpose_semitones) {
            return false;
        }
        idx = (idx + 1) & mask;
    }
}

void PlaySummariser::reset() {
    rebuilding_ = true;
    cursor_ = 0;
    building_plays_.clear();
    building_seen_.clear();
}

PlaySummariser::StepResult PlaySummariser::step(std::span<const RunRecord> runs,
                                                std::size_t max_runs,
                                                std::vector<std::uint64_t>* touched) {
    if (!rebuilding_ && runs.size() < runs_summed_) {
        reset();
    } else if (rebuilding_ && runs.size() < cursor_) {
        reset();
    }
    if (rebuilding_) {
        if (cursor_ == 0 && !runs.empty()) {
            building_seen_.reserve(runs.size());
        }
        const std::size_t end =
            max_runs == 0 ? runs.size() : std::min<std::size_t>(runs.size(), cursor_ + max_runs);
        for (std::size_t i = cursor_; i < end; ++i) {
            if (runs[i].song_hash != 0 && building_seen_.insert(runs[i])) {
                count_run(building_plays_, runs, i);
            }
        }
        cursor_ = end;
        if (cursor_ >= runs.size()) {
            plays_ = std::move(building_plays_);
            seen_ = std::move(building_seen_);
            building_plays_.clear();
            building_seen_.clear();
            runs_summed_ = runs.size();
            cursor_ = 0;
            rebuilding_ = false;
            return StepResult::Rebuilt;
        }
        return StepResult::Working;
    }
    if (runs_summed_ >= runs.size()) {
        return StepResult::Idle;
    }
    const std::size_t end =
        max_runs == 0 ? runs.size() : std::min<std::size_t>(runs.size(), runs_summed_ + max_runs);
    bool changed = false;
    for (std::size_t i = runs_summed_; i < end; ++i) {
        if (runs[i].song_hash != 0 && seen_.insert(runs[i])) {
            count_run(plays_, runs, i);
            if (touched != nullptr) {
                touched->push_back(runs[i].song_hash);
            }
            changed = true;
        }
    }
    runs_summed_ = end;
    return changed ? StepResult::Updated : StepResult::Idle;
}

std::unordered_map<std::uint64_t, SongPlays> summarise_plays(std::span<const RunRecord> runs) {
    std::unordered_map<std::uint64_t, SongPlays> out;
    for (std::size_t i : unique_run_indices(runs)) {
        count_run(out, runs, i);
    }
    return out;
}

// ---- Browsing

} // namespace etude
