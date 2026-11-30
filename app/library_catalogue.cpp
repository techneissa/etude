// SPDX-License-Identifier: GPL-3.0-or-later
#include "library_catalogue.hpp"

#include <algorithm>
#include <chrono>
#include <numeric>
#include <tuple>
#include <unordered_set>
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

const std::string kEmptyString;

} // namespace

const std::string& LibraryCatalogue::title_key(std::size_t i) const {
    const auto& rk = row(i).rank_key;
    return rk ? rk->title_key : kEmptyString;
}

std::optional<std::size_t> LibraryCatalogue::index_of(std::string_view relative) const {
    for (std::size_t i = 0; i < size(); ++i) {
        if (song(i).relative == relative) {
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
    view_floor_serial_ = ++view_request_serial_;
}

void LibraryCatalogue::set_scope(const LibraryScope& scope) {
    if (scope == scope_) {
        return;
    }
    scope_ = scope;
    view_dirty_ = true;
    view_floor_serial_ = ++view_request_serial_;
    members_dirty_ = true; // a group's mask
    mark_collections_dirty();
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
    view_floor_serial_ = ++view_request_serial_;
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
        mark_songs_dirty();
    }
    now_utc_s_ = utc_s;
}

void LibraryCatalogue::rebuild_members() {
    const std::size_t n = size();
    group_offsets_.assign(1, 0);
    group_songs_.clear();
    scope_mask_.assign(scope_.kind == LibraryScope::Kind::Group ? n : 0, 0);
    for (std::uint32_t i = 0; i < n; ++i) {
        song_mut(i).grouped = false;
    }
    if (group_hashes_.empty()) {
        return;
    }
    std::unordered_set<std::uint64_t> wanted;
    for (const std::vector<std::uint64_t>& hashes : group_hashes_) {
        wanted.insert(hashes.begin(), hashes.end());
    }
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> by_hash;
    if (!wanted.empty()) {
        by_hash.reserve(wanted.size());
        for (std::uint32_t i = 0; i < n; ++i) {
            const std::uint64_t h = song(i).hash;
            if (h != 0 && wanted.contains(h)) {
                by_hash[h].push_back(i);
            }
        }
    }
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
                song_mut(i).grouped = true;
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
    for (std::size_t i = 0; i < size(); ++i) {
        if (song(i).hash == hash) {
            mark_dirty(i, kDirtyEdit);
        }
    }
}

void LibraryCatalogue::dates_stored(std::span<const std::uint64_t> hashes) {
    for (std::size_t i = 0; i < size(); ++i) {
        if (std::binary_search(hashes.begin(), hashes.end(), song(i).hash)) {
            mark_dirty(i, kDirty);
        }
    }
}

std::vector<std::uint64_t> LibraryCatalogue::take_unseen() { return std::exchange(unseen_, {}); }

// Whether the entry holds other facts than the song does for what the grouping of versions and the
// Melodies row read, with the same file stamp and content hash (an ABC tune read again with its
// chords as a left hand).
static bool entry_facts_differ(const SongEntry& e, const CatalogueSong& s) {
    return e.half_stars != s.half_stars || e.left_keys != s.left_keys ||
           e.right_keys != s.right_keys || e.bar_count != s.bars || e.note_count != s.notes ||
           e.plays_left() != s.left;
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

void LibraryCatalogue::remap_view_indices(std::span<const std::uint32_t> to) {
    browser_.remap_indices(to, kNoPlace);
    std::vector<LibraryShelf> next_shelves;
    next_shelves.reserve(shelves_.size());
    std::uint32_t write = 0;
    for (LibraryShelf shelf : shelves_) {
        const std::uint32_t begin = write;
        std::uint32_t kept = 0;
        for (std::uint32_t k = shelf.begin; k < shelf.end && k < shelf_order_.size(); ++k) {
            const std::uint32_t old = shelf_order_[k];
            if (old < to.size() && to[old] != kNoPlace) {
                shelf_order_[write++] = to[old];
                ++kept;
            }
        }
        if (kept > 0) {
            const std::uint32_t dropped = (shelf.end - shelf.begin) - kept;
            shelf.begin = begin;
            shelf.end = write;
            shelf.total = shelf.total > dropped ? shelf.total - dropped : kept;
            next_shelves.push_back(shelf);
        }
    }
    shelf_order_.resize(write);
    shelves_ = std::move(next_shelves);
    std::size_t near_w = 0;
    for (std::uint32_t old : near_) {
        if (old < to.size() && to[old] != kNoPlace) {
            near_[near_w++] = to[old];
        }
    }
    near_.resize(near_w);
    has_alpha_ = false;
}

// The list was rearranged (a scan, an ABC file split into its tunes): each song stays in its pool
// slot while its index moves to its new place under its name; only new and changed songs are built
// again.
void LibraryCatalogue::rearrange(const LibraryState& library) {
    const std::vector<LibraryItem>& items = library.items;
    const std::size_t old_n = size();
    const std::size_t n = items.size();
    std::vector<std::uint32_t> from(n, kNoSearchSong);
    if (old_n > 0) {
        // Common case: match with a running offset; on a miss, binary-search the previous
        // listing's sorted relative index (no hash table allocation on the frame thread), falling
        // back to a map only for hand-built LibraryStates that lack by_relative.
        const bool has_index = by_relative_.size() == old_n;
        std::unordered_map<std::string_view, std::uint32_t> old_map;
        bool map_built = false;
        const auto ensure_map = [&] {
            if (!map_built) {
                map_built = true;
                old_map.reserve(old_n);
                for (std::uint32_t j = 0; j < old_n; ++j) {
                    old_map.emplace(song(j).relative, j);
                }
            }
        };
        std::ptrdiff_t shift = 0;
        std::size_t matched = 0;
        for (std::size_t i = 0; i < n && matched < old_n; ++i) {
            const std::ptrdiff_t guess = static_cast<std::ptrdiff_t>(i) + shift;
            if (guess >= 0 && static_cast<std::size_t>(guess) < old_n &&
                song(static_cast<std::size_t>(guess)).relative == items[i].relative) {
                from[i] = static_cast<std::uint32_t>(guess);
                ++matched;
                continue;
            }
            if (has_index) {
                const auto it =
                    std::lower_bound(by_relative_.begin(), by_relative_.end(), items[i].relative,
                                     [&](std::uint32_t idx, const std::string& key) {
                                         return song(idx).relative < key;
                                     });
                if (it != by_relative_.end() && song(*it).relative == items[i].relative) {
                    from[i] = *it;
                    shift = static_cast<std::ptrdiff_t>(*it) - static_cast<std::ptrdiff_t>(i);
                    ++matched;
                }
                continue;
            }
            ensure_map();
            if (const auto it = old_map.find(items[i].relative); it != old_map.end()) {
                from[i] = it->second;
                shift = static_cast<std::ptrdiff_t>(it->second) - static_cast<std::ptrdiff_t>(i);
                ++matched;
            }
        }
    }
    std::vector<std::uint32_t> to(old_n, kNoPlace);
    std::vector<std::uint32_t> next_row_of(n);
    if (old_n == 0 && free_slots_.empty()) {
        pool_.resize(n);
        for (std::size_t i = 0; i < n; ++i) {
            next_row_of[i] = static_cast<std::uint32_t>(i);
        }
    } else {
        std::size_t arrived = 0;
        for (std::size_t i = 0; i < n; ++i) {
            if (from[i] == kNoSearchSong) {
                ++arrived;
            }
        }
        if (arrived > free_slots_.size()) {
            pool_.reserve(pool_.size() + (arrived - free_slots_.size()));
        }
        for (std::size_t i = 0; i < n; ++i) {
            if (from[i] != kNoSearchSong) {
                next_row_of[i] = row_of_[from[i]];
                to[from[i]] = static_cast<std::uint32_t>(i);
            } else if (!free_slots_.empty()) {
                next_row_of[i] = free_slots_.back();
                free_slots_.pop_back();
            } else {
                next_row_of[i] = static_cast<std::uint32_t>(pool_.size());
                pool_.emplace_back();
            }
        }
        for (std::size_t j = 0; j < old_n; ++j) {
            if (to[j] == kNoPlace) {
                pool_[row_of_[j]] = SongRow{};
                free_slots_.push_back(row_of_[j]);
            }
        }
    }
    row_of_ = std::move(next_row_of);
    move_rows(dirty_flag_, from, std::uint8_t{0});
    move_rows(recency_, from, std::int32_t{-1});
    move_rows(favourite_, from, std::uint8_t{0});
    move_rows(include_, from, std::uint8_t{1});
    move_rows(facts_, from, BrowseSong{});
    move_rows(alpha_slots_, from, static_cast<std::uint8_t>(kAlphaSlots - 1));
    index_.reorder(from);
    if (old_n > 0) {
        remap_view_indices(to);
    } else {
        browser_.adopt({}, {});
        shelves_.clear();
        shelf_order_.clear();
        near_.clear();
        has_alpha_ = false;
    }
    dirty_.clear();
    dirty_head_ = 0;
    bool has_edit = false;
    for (std::size_t i = 0; i < n; ++i) {
        CatalogueSong& s = song_mut(i);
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
            has_edit = has_edit || dirty_flag_[i] == kDirtyEdit;
            dirty_.push_back(static_cast<std::uint32_t>(i));
        }
    }
    // The player's own edits still waiting stay at the front.
    if (has_edit) {
        std::stable_partition(dirty_.begin(), dirty_.end(),
                              [&](std::uint32_t i) { return dirty_flag_[i] == kDirtyEdit; });
    }
    by_relative_ = library.by_relative;
    ++songs_version_;
    members_dirty_ = true;
    mark_collections_dirty();
    mark_ranks_dirty();
    mark_songs_dirty();
    view_dirty_ = true;
    view_floor_serial_ = ++view_request_serial_;
}

void LibraryCatalogue::remap(const LibraryState& library) {
    const std::vector<LibraryItem>& items = library.items;
    bool structural = items.size() != size();
    for (std::size_t i = 0; !structural && i < items.size(); ++i) {
        structural = items[i].relative != song(i).relative;
    }
    if (structural) {
        rearrange(library);
    } else {
        if (by_relative_.size() != items.size() && library.by_relative.size() == items.size()) {
            by_relative_ = library.by_relative;
        }
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (item_changed(items[i], song(i))) {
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
// grouping of versions and the Melodies row's step sort read changed: the rating, the hands, the
// keys each covers, the bars and the notes (an ABC tune's chords turn on a left hand).
static bool take_entry(CatalogueSong& s, const LibraryItem& item, std::string_view path) {
    const auto sorted_by = [&] {
        return std::tuple(s.half_stars, s.left, s.right, s.left_keys, s.right_keys, s.bars,
                          s.notes);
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
        s.left = e.plays_left();
        s.right = e.plays_right();
        s.duet = e.duet;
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
        s.left = s.right = s.duet = false;
        s.left_keys = s.right_keys = s.bars = s.notes = 0;
    }
    return sorted_by() != before;
}

// What kind of piece the song is. A downloaded one keeps its catalogue's style word and the
// composer's birth year.
static SongCategories song_categories(const CatalogueSong& s, const LibraryItem& item,
                                      const SongOrigin* origin) {
    CategoryFacts f;
    f.title = s.title;
    f.composer = s.composer;
    f.genre = s.genre;
    f.level = s.difficulty;
    f.duration_s = s.duration_s;
    if (item.state == EntryState::Loaded) {
        f.left_notes = item.entry.left_notes;
        f.right_notes = item.entry.right_notes;
        f.unknown_notes = item.entry.unknown_notes;
    }
    if (origin != nullptr) {
        f.style_tag = origin->style;
        f.composer_born = origin->composer_born;
        f.born_of = origin->composer;
    }
    return categories_of(f);
}

void LibraryCatalogue::build_song(std::size_t i, const LibraryItem& item, const Prefs& prefs,
                                  const Origins& origins) {
    SongRow& r = row_mut(i);
    CatalogueSong& s = r.song;
    const std::uint64_t old_hash = s.hash;
    const EntryState old_state = s.state;
    const bool same_file = s.relative == item.relative;
    const std::string old_folder = s.folder;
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
    bool rank_changed = !same_file || s.composer != new_composer;
    s.title.assign(new_title);
    s.renamed = p != nullptr && !p->title.empty();
    s.composer.assign(new_composer);
    s.chosen_s = p != nullptr ? p->chosen_utc_s : 0;
    const BundledSong* shipped = bundled(s.hash);
    s.bundled = shipped != nullptr;
    const std::string_view first_folder =
        std::string_view(s.folder).substr(0, std::min(s.folder.find('/'), s.folder.size()));
    const std::string_view new_genre =
        shown_text(p != nullptr ? std::string_view(p->genre) : std::string_view(),
                   shipped != nullptr ? std::string_view(shipped->country) : first_folder);
    rank_changed = rank_changed || s.genre != new_genre;
    s.genre.assign(new_genre);
    s.favourite = p != nullptr && p->favourite;
    s.added_s = p != nullptr ? p->added_utc_s : 0;
    if (s.hash != 0 && s.added_s == 0) {
        unseen_.push_back(s.hash);
    }
    if (s.hash != old_hash) {
        members_dirty_ = true; // its groups are found by hash
    }
    const bool folder_changed = r.rank_key == nullptr || old_folder != s.folder;
    if (folder_changed) {
        mark_collections_dirty();
    }
    std::string new_title_key = fold_for_search(s.title);
    std::string new_composer_key =
        s.composer.empty() ? std::string() : composer_sort_key(s.composer);
    std::string new_genre_key = fold_for_search(s.genre);
    if (r.rank_key == nullptr || r.rank_key->title_key != new_title_key ||
        r.rank_key->composer_key != new_composer_key || r.rank_key->genre_key != new_genre_key ||
        r.rank_key->relative != s.relative) {
        rank_changed = true;
    }
    if (rank_changed) {
        mark_ranks_dirty();
    }
    if (r.rank_key == nullptr || rank_changed || folder_changed) {
        auto rk = std::make_shared<LibraryRankKey>();
        rk->title_key = std::move(new_title_key);
        rk->relative = s.relative;
        rk->composer = s.composer;
        rk->composer_key = std::move(new_composer_key);
        rk->genre = s.genre;
        rk->genre_key = std::move(new_genre_key);
        rk->folder = s.folder;
        alpha_slots_[i] = static_cast<std::uint8_t>(alpha_slot(rk->title_key));
        r.rank_key = std::move(rk);
    }
    const auto origin = s.hash != 0 ? origins.find(s.hash) : origins.end();
    s.categories = song_categories(s, item, origin != origins.end() ? &origin->second : nullptr);
    index_.set(i, {s.title, s.composer, s.genre, s.folder, s.file_name, s.categories});
    if (s.state == EntryState::Loaded && s.hash != 0) {
        r.version_input = std::make_shared<const VersionInput>(
            VersionInput{s.hash,
                         {s.title, s.composer, s.file_name, s.folder, s.half_stars,
                          item.entry.melody, bundled(s.hash) != nullptr}});
    } else {
        r.version_input = nullptr;
    }
    apply_plays(i);
}

void LibraryCatalogue::apply_plays(std::size_t i) {
    CatalogueSong& s = song_mut(i);
    const auto& map = plays_.plays();
    const auto it = s.hash != 0 ? map.find(s.hash) : map.end();
    const int old_best = s.best_permille;
    if (it != map.end()) {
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
                            const Prefs& prefs, std::int64_t budget_ns, const Origins& origins) {
    const std::int64_t start = budget_ns > 0 ? clock_ns() : 0;
    const bool remapped = library_dirty_;
    if (library_dirty_) {
        library_dirty_ = false;
        remap(library);
        if (plays_applying_) {
            plays_apply_cursor_ = 0;
        }
    }
    if (prefs_dirty_) {
        // Every song may have a setting now (the history loaded, the player renamed one).
        prefs_dirty_ = false;
        unseen_.clear();
        for (std::size_t i = 0; i < size(); ++i) {
            mark_dirty(i, kDirty);
        }
    }
    if (history_dirty_) {
        history_dirty_ = false;
        plays_.reset();
        plays_applying_ = false;
        plays_apply_cursor_ = 0;
    }
    // Step the play summary (full rebuild on history load/profile switch, or O(1) per added run)
    // within the frame's time budget so a long history never stalls one frame.
    constexpr std::size_t kRunChunk = 256;
    plays_touched_.clear();
    bool plays_rebuilt = false;
    for (;;) {
        const PlaySummariser::StepResult step =
            plays_.step(runs, budget_ns > 0 ? kRunChunk : 0, &plays_touched_);
        if (step == PlaySummariser::StepResult::Rebuilt) {
            plays_rebuilt = true;
            break;
        }
        if (step == PlaySummariser::StepResult::Idle || plays_.caught_up(runs.size())) {
            break;
        }
        if (budget_ns > 0 && clock_ns() - start > budget_ns) {
            break;
        }
    }
    if (plays_rebuilt) {
        plays_applying_ = true;
        plays_apply_cursor_ = 0;
    }
    if (plays_applying_) {
        std::size_t applied = 0;
        while (plays_apply_cursor_ < size()) {
            apply_plays(plays_apply_cursor_++);
            ++applied;
            if (budget_ns > 0 && (applied & 63) == 0 && clock_ns() - start > budget_ns) {
                break;
            }
        }
        if (plays_apply_cursor_ >= size()) {
            plays_applying_ = false;
            mark_songs_dirty();
        }
    }
    if (!plays_touched_.empty()) {
        for (const std::uint64_t played : plays_touched_) {
            for (std::size_t i = 0; i < size(); ++i) {
                if (song(i).hash == played) {
                    apply_plays(i);
                    mark_songs_dirty();
                }
            }
        }
    }
    std::size_t done = 0;
    while (dirty_head_ < dirty_.size()) {
        if (budget_ns > 0 && (done > 0 || remapped || plays_.rebuilding() || plays_applying_) &&
            (done & 15) == 0 && clock_ns() - start > budget_ns) {
            break;
        }
        const std::uint32_t i = dirty_[dirty_head_++];
        edited_ = edited_ || dirty_flag_[i] == kDirtyEdit;
        dirty_flag_[i] = 0;
        if (i < library.items.size()) {
            build_song(i, library.items[i], prefs, origins);
        }
        ++done;
        mark_songs_dirty();
    }
    if (dirty_head_ >= dirty_.size()) {
        dirty_.clear();
        dirty_head_ = 0;
    }
    return caught_up();
}

void LibraryCatalogue::collect_rank_keys(
    std::vector<std::shared_ptr<const LibraryRankKey>>& out) const {
    const std::size_t n = size();
    out.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        out[i] = row(i).rank_key;
    }
}

void LibraryCatalogue::rank() {
    const std::size_t n = size();
    collect_rank_keys(rank_keys_scratch_);
    compute_library_ranks(rank_keys_scratch_, rank_name_scratch_, rank_composer_scratch_,
                          rank_genre_scratch_, composer_names_, genre_names_);
    for (std::size_t i = 0; i < n; ++i) {
        facts_[i].name_rank = rank_name_scratch_[i];
        facts_[i].composer_rank = rank_composer_scratch_[i];
        facts_[i].genre_rank = rank_genre_scratch_[i];
    }
}

void LibraryCatalogue::rebuild_collections() {
    collect_rank_keys(rank_keys_scratch_);
    const std::string_view parent = scope_.kind == LibraryScope::Kind::Folder
                                        ? std::string_view(scope_.path)
                                        : std::string_view();
    compute_library_collections(rank_keys_scratch_, parent, collections_, song_collection_);
}

void LibraryCatalogue::prepare_browse(std::int32_t today, bool search) {
    const std::size_t n = size();
    if (members_dirty_) {
        members_dirty_ = false;
        rebuild_members();
    }
    if (versions_dirty_ || versions_built_for_ != songs_version_) {
        rebuild_versions();
    }
    // A piece is a favourite when any of its versions is, so the heart, the Favourites filter and
    // its shelf, and the search's ranking all count the piece (#215).
    for (std::size_t i = 0; i < n; ++i) {
        CatalogueSong& s = song_mut(i);
        s.piece_favourite = s.favourite;
        favourite_[i] = s.favourite ? 1 : 0;
    }
    for (std::uint32_t g = 0; g + 1 < ver_offsets_.size(); ++g) {
        bool any = false;
        for (std::uint32_t k = ver_offsets_[g]; k < ver_offsets_[g + 1]; ++k) {
            any = any || song(ver_songs_[k]).favourite;
        }
        for (std::uint32_t k = ver_offsets_[g]; k < ver_offsets_[g + 1]; ++k) {
            if (ver_group_[ver_songs_[k]] != kNoGroup) {
                song_mut(ver_songs_[k]).piece_favourite = any;
                favourite_[ver_songs_[k]] = any ? 1 : 0;
            }
        }
    }
    inbox_count_ = 0;
    inbox_flags_.resize(n);
    in_here_flags_.resize(n);
    const bool by_folder =
        scope_.kind == LibraryScope::Kind::All || scope_.kind == LibraryScope::Kind::Folder;
    offered_ = {};
    const CategoryFilter chosen = category_filter(order_);
    base_.resize(n);
    faceted_.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        CatalogueSong& s = song_mut(i);
        s.inbox = s.state == EntryState::Loaded && !s.bundled &&
                  is_new_import(s.added_s, now_utc_s_, s.runs > 0, s.grouped);
        inbox_count_ += s.inbox ? 1 : 0;
        inbox_flags_[i] = s.inbox ? 1 : 0;
        in_here_flags_[i] = (!by_folder || s.folder == scope_.path) ? 1 : 0;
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
        f.categories = s.categories;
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
        const bool base =
            s.state != EntryState::Failed && in_scope && passes_filter(f, order_.filter, today);
        base_[i] = base ? 1 : 0;
        include_[i] = base && passes_facets(f, order_) ? 1 : 0;
        // A search offers the values of its hits instead (browse).
        if (base && !search) {
            offer_facets(f, chosen, order_.hands, offered_);
        }
    }
    if (version_words_dirty_) {
        rebuild_version_words();
    }
    // Versions of one piece are one card: a song shows when it is its group's card. The player's
    // own groups list songs, so they keep every file.
    const bool collapse = has_versions_;
    if (collapse) {
        pick_cards(!search); // a search finds every version, then shows each piece once
        card_groups();
    }
    view_groups_cards_ = collapse;
}

void LibraryCatalogue::browse(std::int32_t today) {
    if (collections_dirty_) {
        collections_dirty_ = false;
        rebuild_collections();
    }
    // A query with no word in it (a dash, an apostrophe) is no search: everything shows.
    const bool search = !query_.empty() && index_.query_words(query_) > 0;
    prepare_browse(today, search);
    near_.clear();
    near_.reserve(kNearMatches);
    searching_ = false;
    if (search) {
        // The facets go over the hits, which also say what the filter rows may offer.
        faceted_.clear();
        const CategoryFilter chosen = category_filter(order_);
        for (const SearchHit& h : index_.search(query_, {recency_, favourite_}, base_)) {
            offer_facets(facts_[h.song], chosen, order_.hands, offered_);
            if (include_[h.song] != 0) {
                faceted_.push_back(h);
            }
        }
        const std::vector<SearchHit>& hits = faceted_;
        searching_ = true;
        if (view_groups_cards_) {
            collapse_hits(hits);
            browser_.ranked(collapsed_);
        } else {
            browser_.ranked(hits);
        }
        if (hits.empty()) {
            for (const SearchHit& h :
                 index_.closest(query_, kNearMatches, {recency_, favourite_})) {
                if (song(h.song).state != EntryState::Failed) {
                    near_.push_back(h.song);
                }
            }
        }
    } else {
        browser_.browse(facts_, order_, today, include_,
                        view_groups_cards_
                            ? LibraryBrowser::GroupLists{view_offsets_, view_songs_}
                            : LibraryBrowser::GroupLists{group_offsets_, group_songs_});
    }
    has_alpha_ = view_has_alpha(order_, searching_, browser_.order().size());
    if (has_alpha_) {
        compute_alpha_from_slots(browser_.order(), alpha_slots_, alpha_);
    }
    shown_group_ = order_.group;
    shown_scope_ = scope_;
    shown_group_ids_ = group_ids_;
    shown_group_names_ = group_names_;
    build_shelves();
}

} // namespace etude::app
