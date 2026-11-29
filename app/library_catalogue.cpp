// SPDX-License-Identifier: GPL-3.0-or-later
#include "library_catalogue.hpp"

#include <algorithm>
#include <chrono>
#include <numeric>
#include <tuple>
#include <utility>

namespace etude::app {

namespace {

std::int64_t clock_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

constexpr std::size_t kNearMatches = 6;
constexpr std::size_t kQueryReserve = 128;

constexpr std::string_view kLevelLabels[] = {"Not read yet",
                                             "Level 1 \xC2\xB7 Easy",
                                             "Level 2 \xC2\xB7 Simple",
                                             "Level 3 \xC2\xB7 Medium",
                                             "Level 4 \xC2\xB7 Hard",
                                             "Level 5 \xC2\xB7 Expert"};

} // namespace

std::optional<std::size_t> LibraryCatalogue::index_of(std::string_view relative) const {
    for (std::size_t i = 0; i < songs_.size(); ++i) {
        if (songs_[i].relative == relative) {
            return i;
        }
    }
    return std::nullopt;
}

void LibraryCatalogue::set_query(std::string_view query) {
    if (query == query_) {
        return;
    }
    query_.reserve(kQueryReserve); // once: a keystroke allocates nothing
    query_.assign(query);
    view_dirty_ = true;
}

void LibraryCatalogue::set_order(const BrowseOrder& order) {
    if (order == order_) {
        return;
    }
    order_ = order;
    view_dirty_ = true;
}

void LibraryCatalogue::set_scope(const LibraryScope& scope) {
    if (scope == scope_) {
        return;
    }
    scope_ = scope;
    view_dirty_ = true;
    members_dirty_ = true; // a group's mask
    collections_dirty_ = true;
}

void LibraryCatalogue::set_groups(const LibraryGroups& groups) {
    group_ids_.clear();
    group_names_.clear();
    group_hashes_.clear();
    for (const SongGroup& g : groups.groups()) {
        group_ids_.push_back(g.id);
        group_names_.push_back(g.name);
        const std::span<const std::uint64_t> songs = groups.songs_of(g.id);
        group_hashes_.emplace_back(songs.begin(), songs.end());
    }
    members_dirty_ = true;
    view_dirty_ = true;
}

std::optional<std::size_t> LibraryCatalogue::group_index(std::uint64_t id) const {
    for (std::size_t g = 0; g < group_ids_.size(); ++g) {
        if (group_ids_[g] == id) {
            return g;
        }
    }
    return std::nullopt;
}

void LibraryCatalogue::set_now(std::int64_t utc_s) {
    constexpr std::int64_t kHour = 3600;
    // The Inbox is a matter of days: worked out again once an hour at most.
    if (utc_s / kHour != now_utc_s_ / kHour) {
        songs_dirty_ = true;
    }
    now_utc_s_ = utc_s;
}

void LibraryCatalogue::rebuild_members() {
    const std::size_t n = songs_.size();
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> by_hash;
    for (std::uint32_t i = 0; i < n; ++i) {
        if (songs_[i].hash != 0) {
            by_hash[songs_[i].hash].push_back(i);
        }
        songs_[i].grouped = false;
    }
    group_offsets_.assign(1, 0);
    group_songs_.clear();
    scope_mask_.assign(scope_.kind == LibraryScope::Kind::Group ? n : 0, 0);
    for (std::size_t g = 0; g < group_hashes_.size(); ++g) {
        const bool scoped =
            scope_.kind == LibraryScope::Kind::Group && group_ids_[g] == scope_.group;
        for (const std::uint64_t h : group_hashes_[g]) {
            const auto it = by_hash.find(h);
            if (it == by_hash.end()) {
                continue;
            }
            for (const std::uint32_t i : it->second) {
                group_songs_.push_back(i);
                songs_[i].grouped = true;
                if (scoped) {
                    scope_mask_[i] = 1;
                }
            }
        }
        group_offsets_.push_back(static_cast<std::uint32_t>(group_songs_.size()));
    }
}

void LibraryCatalogue::mark_dirty(std::size_t i, std::uint8_t why) {
    const auto song = static_cast<std::uint32_t>(i);
    if (dirty_flag_[i] == 0) {
        dirty_.push_back(song);
    }
    dirty_flag_[i] = std::max(dirty_flag_[i], why);
    if (why == kDirtyEdit) {
        // The player's own edit is built next, ahead of the songs still queued.
        const auto head = dirty_.begin() + static_cast<std::ptrdiff_t>(dirty_head_);
        const auto at = std::find(head, dirty_.end(), song);
        std::rotate(head, at, at + 1);
    }
}

void LibraryCatalogue::prefs_changed(std::uint64_t hash) {
    for (std::size_t i = 0; i < songs_.size(); ++i) {
        if (songs_[i].hash == hash) {
            mark_dirty(i, kDirtyEdit);
        }
    }
}

void LibraryCatalogue::dates_stored(std::span<const std::uint64_t> hashes) {
    for (std::size_t i = 0; i < songs_.size(); ++i) {
        if (std::binary_search(hashes.begin(), hashes.end(), songs_[i].hash)) {
            mark_dirty(i, kDirty);
        }
    }
}

std::vector<std::uint64_t> LibraryCatalogue::take_unseen() { return std::exchange(unseen_, {}); }

// Whether the entry holds other facts than the song does for what the grouping of versions and the
// Melodies row read, with the same file stamp and content hash (an ABC tune read again with its chords
// as a left hand).
static bool entry_facts_differ(const SongEntry& e, const CatalogueSong& s) {
    return e.half_stars != s.half_stars || e.left_keys != s.left_keys || e.right_keys != s.right_keys ||
           e.bar_count != s.bars || e.note_count != s.notes || (e.left_notes > 0) != s.left;
}

// The values of `v` moved to where their songs went: place i gets what from[i] held, else `empty`.
template <class T>
static void move_rows(std::vector<T>& v, const std::vector<std::uint32_t>& from, const T& empty) {
    std::vector<T> next(from.size(), empty);
    for (std::size_t i = 0; i < from.size(); ++i) {
        if (from[i] != kNoSearchSong) {
            next[i] = std::move(v[from[i]]);
        }
    }
    v = std::move(next);
}

// Whether the song must be built again from its item.
static bool item_changed(const LibraryItem& item, const CatalogueSong& s) {
    return item.stamp != s.stamp || item.state != s.state ||
           (item.state == EntryState::Loaded &&
            (item.entry.hash != s.hash || entry_facts_differ(item.entry, s)));
}

// The list was rearranged (a scan, an ABC file split into its tunes): each song moves, with all
// that was made of it, to its place under its name; only new and changed songs are built again.
void LibraryCatalogue::rearrange(const std::vector<LibraryItem>& items) {
    const std::size_t n = items.size();
    std::vector<std::uint32_t> from(n, kNoSearchSong);
    {
        std::unordered_map<std::string_view, std::uint32_t> old;
        old.reserve(songs_.size());
        for (std::uint32_t j = 0; j < songs_.size(); ++j) {
            old.emplace(songs_[j].relative, j);
        }
        for (std::size_t i = 0; i < n; ++i) {
            if (const auto it = old.find(items[i].relative); it != old.end()) {
                from[i] = it->second;
            }
        }
    } // its keys are views of the names about to move
    move_rows(songs_, from, CatalogueSong{});
    move_rows(dirty_flag_, from, std::uint8_t{0});
    move_rows(recency_, from, std::int32_t{-1});
    move_rows(favourite_, from, std::uint8_t{0});
    move_rows(include_, from, std::uint8_t{1});
    move_rows(facts_, from, BrowseSong{});
    move_rows(version_inputs_, from, std::shared_ptr<const VersionInput>());
    move_rows(title_keys_, from, std::string());
    move_rows(composer_keys_, from, std::string());
    move_rows(genre_keys_, from, std::string());
    move_rows(folders_, from, std::string());
    index_.reorder(from);
    dirty_.clear();
    dirty_head_ = 0;
    for (std::size_t i = 0; i < n; ++i) {
        CatalogueSong& s = songs_[i];
        const bool arrived = from[i] == kNoSearchSong;
        if (arrived) {
            s.relative = items[i].relative;
            s.file_title = !items[i].file_title.empty()
                               ? items[i].file_title
                               : title_from_file_name(std::string_view(items[i].relative)
                                                          .substr(0, items[i].relative.find('#')));
            s.title = s.file_title;
        }
        if (arrived || dirty_flag_[i] != 0 || item_changed(items[i], s)) {
            dirty_flag_[i] = std::max(dirty_flag_[i], kDirty);
            dirty_.push_back(static_cast<std::uint32_t>(i));
        }
    }
    // The player's own edits still waiting stay at the front.
    std::stable_partition(dirty_.begin(), dirty_.end(),
                          [&](std::uint32_t i) { return dirty_flag_[i] == kDirtyEdit; });
    ++songs_version_;
    members_dirty_ = true;
    collections_dirty_ = true;
    ranks_dirty_ = true;
    songs_dirty_ = true;
    view_dirty_ = true; // the shown list holds the old indices: never left for later
}

void LibraryCatalogue::remap(const LibraryState& library) {
    const std::vector<LibraryItem>& items = library.items;
    bool structural = items.size() != songs_.size();
    for (std::size_t i = 0; !structural && i < items.size(); ++i) {
        structural = items[i].relative != songs_[i].relative;
    }
    if (structural) {
        rearrange(items);
    } else {
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (item_changed(items[i], songs_[i])) {
                mark_dirty(i, kDirty);
            }
        }
    }
    pending_ = 0;
    for (const LibraryItem& item : items) {
        pending_ += item.state == EntryState::Pending ? 1 : 0;
    }
}

// What a song takes from its entry: its facts, or none while it is not read. True when what the
// grouping of versions and the Melodies row's step sort read changed: the rating, the hands, the keys
// each covers, the bars and the notes (an ABC tune's chords turn on a left hand).
static bool take_entry(CatalogueSong& s, const LibraryItem& item, std::string_view path) {
    const auto sorted_by = [&] {
        return std::tuple(s.half_stars, s.left, s.right, s.left_keys, s.right_keys, s.bars, s.notes);
    };
    const auto before = sorted_by();
    if (item.state == EntryState::Loaded) {
        const SongEntry& e = item.entry;
        s.hash = e.hash;
        s.file_title = e.title;
        s.file_composer = e.composer;
        s.duration_s = e.duration_s;
        s.difficulty = e.difficulty;
        s.half_stars = e.half_stars;
        s.left = e.left_notes > 0;
        s.right = e.right_notes > 0 || (e.unknown_notes > 0 && e.left_notes == 0);
        s.left_keys = e.left_keys;
        s.right_keys = e.right_keys;
        s.bars = e.bar_count;
        s.notes = e.note_count;
    } else {
        s.hash = 0;
        s.file_title = title_from_file_name(path);
        s.file_composer.clear();
        s.duration_s = 0.0;
        s.difficulty = 0;
        s.half_stars = 0;
        s.left = s.right = false;
        s.left_keys = s.right_keys = s.bars = s.notes = 0;
    }
    return sorted_by() != before;
}

void LibraryCatalogue::build_song(std::size_t i, const LibraryItem& item, const Prefs& prefs) {
    CatalogueSong& s = songs_[i];
    const std::uint64_t old_hash = s.hash;
    const EntryState old_state = s.state;
    const bool same_file = s.relative == item.relative;
    s.relative = item.relative;
    s.stamp = item.stamp;
    s.state = item.state;
    const std::string_view path =
        std::string_view(item.relative).substr(0, item.relative.find('#'));
    const std::size_t slash = item.relative.rfind('/', path.size());
    s.folder = slash == std::string::npos ? std::string() : item.relative.substr(0, slash);
    s.file_name = slash == std::string::npos ? item.relative : item.relative.substr(slash + 1);
    const bool facts_changed = take_entry(s, item, path);
    if (s.hash != old_hash) {
        ++songs_version_;
    }
    const SongPrefs* p = nullptr;
    if (s.hash != 0) {
        if (const auto it = prefs.find(s.hash); it != prefs.end()) {
            p = &it->second;
        }
    }
    const std::string_view new_title =
        shown_text(p != nullptr ? std::string_view(p->title) : std::string_view(), s.file_title);
    const std::string_view new_composer = shown_text(
        p != nullptr ? std::string_view(p->composer) : std::string_view(), s.file_composer);
    // What the grouping of versions and the Melodies row read: when it changed, a new pass is due.
    if (s.hash != old_hash || facts_changed || s.state != old_state || !same_file ||
        s.title != new_title || s.composer != new_composer) {
        ++facts_version_;
        version_words_dirty_ = true; // a piece is named by its versions' titles
    }
    // The names are put in order again only when something the order or a header reads changed.
    ranks_dirty_ = ranks_dirty_ || !same_file || s.composer != new_composer;
    s.title.assign(new_title);
    s.renamed = p != nullptr && !p->title.empty();
    s.composer.assign(new_composer);
    s.chosen_s = p != nullptr ? p->chosen_utc_s : 0;
    const std::string_view first_folder =
        std::string_view(s.folder).substr(0, std::min(s.folder.find('/'), s.folder.size()));
    const std::string_view new_genre =
        shown_text(p != nullptr ? std::string_view(p->genre) : std::string_view(), first_folder);
    ranks_dirty_ = ranks_dirty_ || s.genre != new_genre;
    s.genre.assign(new_genre);
    s.favourite = p != nullptr && p->favourite;
    s.added_s = p != nullptr ? p->added_utc_s : 0;
    if (s.hash != 0 && s.added_s == 0) {
        unseen_.push_back(s.hash);
    }
    if (s.hash != old_hash) {
        members_dirty_ = true; // its groups are found by hash
    }
    if (folders_[i] != s.folder) {
        folders_[i] = s.folder;
        collections_dirty_ = true;
    }
    const auto take_key = [&](std::string& key, std::string next) {
        ranks_dirty_ = ranks_dirty_ || key != next;
        key = std::move(next);
    };
    take_key(title_keys_[i], fold_for_search(s.title));
    take_key(composer_keys_[i],
             s.composer.empty() ? std::string() : composer_sort_key(s.composer));
    take_key(genre_keys_[i], fold_for_search(s.genre));
    index_.set(i, {s.title, s.composer, s.genre, s.folder, s.file_name});
    if (s.state == EntryState::Loaded && s.hash != 0) {
        version_inputs_[i] = std::make_shared<const VersionInput>(
            VersionInput{s.hash,
                         {s.title, s.composer, s.file_name, s.folder, s.half_stars,
                          item.entry.melody}});
    } else {
        version_inputs_[i] = nullptr;
    }
    apply_plays(i);
}

void LibraryCatalogue::apply_plays(std::size_t i) {
    CatalogueSong& s = songs_[i];
    const auto it = s.hash != 0 ? plays_.find(s.hash) : plays_.end();
    const int old_best = s.best_permille;
    if (it != plays_.end()) {
        s.runs = it->second.runs;
        s.best_permille = it->second.best_permille;
        s.recency = it->second.last_run_index;
        s.last_day = it->second.last_day;
    } else {
        s.runs = 0;
        s.best_permille = -1;
        s.recency = -1;
        s.last_day = 0;
    }
    recency_[i] = s.recency;
    favourite_[i] = s.favourite ? 1 : 0;
    if (s.best_permille != old_best) {
        version_words_dirty_ = true; // a chip shows the best score
    }
}

bool LibraryCatalogue::sync(const LibraryState& library, std::span<const RunRecord> runs,
                            const Prefs& prefs, std::int64_t budget_ns) {
    const std::int64_t start = budget_ns > 0 ? clock_ns() : 0;
    if (library_dirty_) {
        library_dirty_ = false;
        remap(library);
    }
    if (prefs_dirty_) {
        // Every song may have a setting now (the history loaded, the player renamed one).
        prefs_dirty_ = false;
        unseen_.clear();
        for (std::size_t i = 0; i < songs_.size(); ++i) {
            mark_dirty(i, kDirty);
        }
    }
    if (history_dirty_) {
        history_dirty_ = false;
        plays_ = summarise_plays(runs);
        runs_summed_ = runs.size();
        for (std::size_t i = 0; i < songs_.size(); ++i) {
            apply_plays(i);
        }
        songs_dirty_ = true;
    }
    for (; runs_summed_ < runs.size(); ++runs_summed_) {
        add_play(plays_, runs, runs_summed_);
        const std::uint64_t played = runs[runs_summed_].song_hash;
        for (std::size_t i = 0; played != 0 && i < songs_.size(); ++i) {
            if (songs_[i].hash == played) {
                apply_plays(i);
                songs_dirty_ = true;
            }
        }
    }
    std::size_t done = 0;
    while (dirty_head_ < dirty_.size()) {
        const std::uint32_t i = dirty_[dirty_head_++];
        edited_ = edited_ || dirty_flag_[i] == kDirtyEdit;
        dirty_flag_[i] = 0;
        if (i < library.items.size()) {
            build_song(i, library.items[i], prefs);
        }
        ++done;
        songs_dirty_ = true;
        if (budget_ns > 0 && (done & 15) == 0 && clock_ns() - start > budget_ns) {
            break;
        }
    }
    if (dirty_head_ >= dirty_.size()) {
        dirty_.clear();
        dirty_head_ = 0;
    }
    return caught_up();
}

void LibraryCatalogue::rank() {
    const std::size_t n = songs_.size();
    std::vector<std::uint32_t> by(n);
    std::iota(by.begin(), by.end(), 0u);
    std::sort(by.begin(), by.end(), [&](std::uint32_t a, std::uint32_t b) {
        const int order = title_keys_[a].compare(title_keys_[b]);
        return order != 0 ? order < 0 : songs_[a].relative < songs_[b].relative;
    });
    for (std::uint32_t r = 0; r < n; ++r) {
        facts_[by[r]].name_rank = r;
    }
    // Composers and genres: one rank per distinct key, the name shown from its first song in name
    // order. Only the distinct keys are sorted.
    const auto rank_texts = [&](const std::vector<std::string>& keys, auto shown,
                                std::vector<std::string>& names, auto set_rank) {
        std::unordered_map<std::string_view, std::uint32_t> ids;
        std::vector<std::pair<std::string_view, std::uint32_t>> distinct; // key, its first song
        std::vector<std::uint32_t> id_of(n, kNoRank);
        for (const std::uint32_t i : by) {
            if (keys[i].empty()) {
                continue;
            }
            const auto [it, added] =
                ids.try_emplace(keys[i], static_cast<std::uint32_t>(distinct.size()));
            if (added) {
                distinct.emplace_back(keys[i], i);
            }
            id_of[i] = it->second;
        }
        std::vector<std::uint32_t> sorted(distinct.size());
        std::iota(sorted.begin(), sorted.end(), 0u);
        std::sort(sorted.begin(), sorted.end(), [&](std::uint32_t a, std::uint32_t b) {
            return distinct[a].first < distinct[b].first;
        });
        std::vector<std::uint32_t> rank_of(distinct.size());
        names.clear();
        for (std::uint32_t r = 0; r < sorted.size(); ++r) {
            rank_of[sorted[r]] = r;
            names.push_back(shown(distinct[sorted[r]].second));
        }
        for (std::uint32_t i = 0; i < n; ++i) {
            set_rank(i, id_of[i] == kNoRank ? kNoRank : rank_of[id_of[i]]);
        }
    };
    rank_texts(
        composer_keys_, [&](std::uint32_t i) { return songs_[i].composer; }, composer_names_,
        [&](std::uint32_t i, std::uint32_t r) { facts_[i].composer_rank = r; });
    rank_texts(
        genre_keys_, [&](std::uint32_t i) { return songs_[i].genre; }, genre_names_,
        [&](std::uint32_t i, std::uint32_t r) { facts_[i].genre_rank = r; });
}

void LibraryCatalogue::rebuild_collections() {
    const std::string_view parent = scope_.kind == LibraryScope::Kind::Folder
                                        ? std::string_view(scope_.path)
                                        : std::string_view();
    child_collections(folders_, parent, collections_);
    std::unordered_map<std::string_view, std::uint32_t> by_name;
    for (std::uint32_t c = 0; c < collections_.size(); ++c) {
        by_name.emplace(collections_[c].name, c);
    }
    song_collection_.assign(folders_.size(), kNoCollection);
    for (std::size_t i = 0; i < folders_.size(); ++i) {
        const std::string_view folder = folders_[i];
        if (!in_collection(folder, parent) || folder.size() == parent.size()) {
            continue;
        }
        const std::string_view rest = folder.substr(parent.empty() ? 0 : parent.size() + 1);
        if (const auto it = by_name.find(rest.substr(0, rest.find('/'))); it != by_name.end()) {
            song_collection_[i] = it->second;
        }
    }
}

void LibraryCatalogue::browse(std::int32_t today) {
    if (members_dirty_) {
        members_dirty_ = false;
        rebuild_members();
    }
    if (collections_dirty_) {
        collections_dirty_ = false;
        rebuild_collections();
    }
    if (versions_dirty_ || versions_built_for_ != songs_version_) {
        rebuild_versions();
    }
    // A piece is a favourite when any of its versions is, so the heart, the Favourites filter and
    // its shelf, and the search's ranking all count the piece (#215).
    for (std::size_t i = 0; i < songs_.size(); ++i) {
        songs_[i].piece_favourite = songs_[i].favourite;
        favourite_[i] = songs_[i].favourite ? 1 : 0;
    }
    for (std::uint32_t g = 0; g + 1 < ver_offsets_.size(); ++g) {
        bool any = false;
        for (std::uint32_t k = ver_offsets_[g]; k < ver_offsets_[g + 1]; ++k) {
            any = any || songs_[ver_songs_[k]].favourite;
        }
        for (std::uint32_t k = ver_offsets_[g]; k < ver_offsets_[g + 1]; ++k) {
            if (ver_group_[ver_songs_[k]] != kNoGroup) {
                songs_[ver_songs_[k]].piece_favourite = any;
                favourite_[ver_songs_[k]] = any ? 1 : 0;
            }
        }
    }
    inbox_count_ = 0;
    for (std::size_t i = 0; i < songs_.size(); ++i) {
        CatalogueSong& s = songs_[i];
        s.inbox = s.state == EntryState::Loaded &&
                  is_new_import(s.added_s, now_utc_s_, s.runs > 0, s.grouped);
        inbox_count_ += s.inbox ? 1 : 0;
    }
    for (std::size_t i = 0; i < songs_.size(); ++i) {
        const CatalogueSong& s = songs_[i];
        BrowseSong& f = facts_[i];
        f.difficulty = static_cast<std::uint8_t>(std::clamp(s.difficulty, 0, 5));
        f.best_permille = static_cast<std::int16_t>(std::clamp(s.best_permille, -1, 1000));
        f.recency = s.recency;
        f.last_day = s.last_day;
        f.duration_s = s.duration_s;
        f.added_s = s.added_s;
        f.favourite = s.piece_favourite;
        f.left = s.left;
        f.right = s.right;
        bool in_scope = true;
        switch (scope_.kind) {
        case LibraryScope::Kind::All:
            break;
        case LibraryScope::Kind::Folder:
            in_scope = in_collection(s.folder, scope_.path);
            break;
        case LibraryScope::Kind::Inbox:
            in_scope = s.inbox;
            break;
        case LibraryScope::Kind::Group:
            in_scope = i < scope_mask_.size() && scope_mask_[i] != 0;
            break;
        }
        // A file that cannot be read is not shown.
        include_[i] = s.state != EntryState::Failed && in_scope &&
                              passes_filter(f, order_.filter, today) && passes_facets(f, order_)
                          ? 1
                          : 0;
    }
    if (version_words_dirty_) {
        rebuild_version_words();
    }
    // Versions of one piece are one card: a song shows when it is its group's card. The player's
    // own groups list songs, so they keep every file.
    const bool collapse = has_versions_;
    near_.clear();
    near_.reserve(kNearMatches);
    searching_ = false;
    // A query with no word in it (a dash, an apostrophe) is no search: everything shows.
    const bool search = !query_.empty() && index_.query_words(query_) > 0;
    if (collapse) {
        pick_cards(!search); // a search finds every version, then shows each piece once
        card_groups();
    }
    view_groups_cards_ = collapse;
    if (search) {
        const std::vector<SearchHit>& hits =
            index_.search(query_, {recency_, favourite_}, include_);
        searching_ = true;
        if (collapse) {
            collapse_hits(hits);
            browser_.ranked(collapsed_);
        } else {
            browser_.ranked(hits);
        }
        if (hits.empty()) {
            for (const SearchHit& h :
                 index_.closest(query_, kNearMatches, {recency_, favourite_})) {
                if (songs_[h.song].state != EntryState::Failed) {
                    near_.push_back(h.song);
                }
            }
        }
    } else {
        browser_.browse(facts_, order_, today, include_,
                        collapse ? LibraryBrowser::GroupLists{view_offsets_, view_songs_}
                                 : LibraryBrowser::GroupLists{group_offsets_, group_songs_});
    }
    has_alpha_ = !searching_ && order_.sort == BrowseSort::Name &&
                 order_.group == BrowseGroup::None && !browser_.order().empty();
    if (has_alpha_) {
        alpha_index(browser_.order(), title_keys_, alpha_);
    }
    build_shelves();
}

bool LibraryCatalogue::update_view(std::int32_t today, double now_s) {
    // While songs keep arriving (still being read, or read and not built here yet) the names are put
    // in order and the list made again now and then, not on every one.
    const bool filling = (pending_ > 0 || !caught_up()) && !edited_;
    if (ranks_dirty_ && (!filling || view_dirty_ || now_s - ranked_at_s_ >= kRankEveryS)) {
        rank();
        ranks_dirty_ = false;
        ranked_at_s_ = now_s;
        songs_dirty_ = true;
    }
    const bool background = songs_dirty_ && !view_dirty_;
    if (!view_dirty_ && !songs_dirty_) {
        return false;
    }
    if (background && filling && now_s - browsed_at_s_ < kRankEveryS) {
        return false;
    }
    browse(today);
    browsed_at_s_ = now_s;
    edited_ = false;
    view_dirty_ = false;
    songs_dirty_ = false;
    ++view_version_;
    return true;
}

std::string_view LibraryCatalogue::section_label(const BrowseSection& section) const {
    if (searching_) {
        return {};
    }
    switch (order_.group) {
    case BrowseGroup::None:
        return {};
    case BrowseGroup::Composer:
        return section.key < composer_names_.size() ? std::string_view(composer_names_[section.key])
                                                    : std::string_view("Unknown composer");
    case BrowseGroup::Genre:
        return section.key < genre_names_.size() ? std::string_view(genre_names_[section.key])
                                                 : std::string_view("Other");
    case BrowseGroup::Difficulty:
        return kLevelLabels[std::min<std::size_t>(section.key, 5)];
    case BrowseGroup::MyGroups:
        return section.key < group_names_.size() ? std::string_view(group_names_[section.key])
                                                 : std::string_view("Not in a group");
    case BrowseGroup::Progress:
        switch (static_cast<Progress>(section.key)) {
        case Progress::NotStarted:
            return "Not started";
        case Progress::InProgress:
            return "In progress";
        case Progress::Mastered:
            return "Mastered";
        }
        break;
    }
    return {};
}

} // namespace etude::app
