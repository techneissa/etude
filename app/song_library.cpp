// SPDX-License-Identifier: GPL-3.0-or-later
#include "song_library.hpp"
#include "crash_thread.hpp"

#include "song_library_internal.hpp"

#include "hand_split_cache.hpp"

#include "etude/abc.hpp"
#include "etude/content_hash.hpp"
#include "etude/hand_split.hpp"
#include "etude/midi_file.hpp"
#include "etude/musicxml.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <set>
#include <system_error>
#include <tuple>
#include <unordered_set>
#include <utility>

namespace etude::app {

namespace fs = std::filesystem;

void SongLibrary::stop_worker() {
    stop_ = true;
    if (worker_.joinable()) {
        worker_.join();
    }
    stop_ = false;
    if (restart_pending_) {
        // A change of the ABC setting was waiting for the worker to end: the songs parsed under
        // the old one are parsed again.
        invalidate_abc();
        restart_pending_ = false;
    }
}

void SongLibrary::invalidate_abc() {
    for (std::size_t i = 0; i < state_.items.size(); ++i) {
        LibraryItem& item = state_.items[i];
        if (lower(paths_[i].extension().string()) == ".abc" && item.state == EntryState::Loaded) {
            item.state = EntryState::Pending;
            item.entry = SongEntry{};
        }
    }
}

std::vector<SongLibrary::Found> SongLibrary::list_folders(const std::vector<fs::path>& roots,
                                                          const std::vector<fs::path>& root_keys) {
    std::vector<Found> found;
    std::set<std::string> seen;
    for (std::size_t k = 0; k < roots.size(); ++k) {
        const fs::path& root = roots[k];
        std::error_code ec;
        if (!fs::is_directory(root, ec)) {
            continue;
        }
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied,
                                            ec);
        for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            const fs::path& p = it->path();
            if (!it->is_regular_file(ec) || !is_song_file_name(p)) {
                continue;
            }
            // The path under this root; the same relative path in an earlier folder wins.
            const fs::path under = p.lexically_relative(root);
            const std::string rel = generic(under);
            if (rel.empty() || rel.rfind("..", 0) == 0 || !seen.insert(rel).second) {
                continue;
            }
            std::error_code ec2;
            const std::uintmax_t size = it->file_size(ec2);
            const auto time = it->last_write_time(ec2);
            LibraryFile file;
            file.relative = rel;
            file.size = ec2 ? 0 : static_cast<std::uint64_t>(size);
            file.mtime = ec2 ? 0 : static_cast<std::int64_t>(time.time_since_epoch().count());
            found.push_back({p, std::move(file), {}, generic(root_keys[k] / under)});
        }
    }
    return found;
}

std::size_t SongLibrary::scan() {
    stop_worker();
    stop_lister();
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        done_.clear();
        priority_.clear();
        finished_ = true;
    }
    Listing listing = list_library(roots_, root_keys_, expanded_);
    prune_lengths(lengths_, listing);
    adopt(std::move(listing));
    retired_.clear();
    return state_.items.size();
}

void SongLibrary::prune_lengths(SongLengthBook& lengths, const Listing& listing) {
    if (lengths.empty()) {
        return;
    }
    std::unordered_set<std::string> keep;
    std::unordered_set<std::string> shared;
    keep.reserve(listing.paths.size());
    for (std::size_t i = 0; i < listing.paths.size(); ++i) {
        std::string key = listing.paths[i].lexically_normal().generic_string();
        if (!listing.tunes[i].empty()) {
            shared.insert(std::move(key));
        } else {
            keep.insert(std::move(key));
        }
    }
    for (const std::string& key : shared) {
        keep.erase(key);
    }
    lengths.prune(keep);
}

SongLibrary::Listing SongLibrary::list_library(const std::vector<fs::path>& roots,
                                               const std::vector<fs::path>& root_keys,
                                               const std::map<std::string, Expanded>& split) {
    std::vector<Found> files_found = list_folders(roots, root_keys);
    // An ABC file is one entry; the worker splits it into its tunes. One that was split and has
    // not changed stays split, with the results it had.
    Listing out;
    std::vector<Found> found;
    found.reserve(files_found.size());
    for (Found& f : files_found) {
        const std::string& rel = f.file.relative;
        const auto at = split.find(rel);
        if (at != split.end() && at->second.stamp == file_stamp(f.file.size, f.file.mtime) &&
            lower(f.path.extension().string()) == ".abc") {
            for (const std::string& address : at->second.addresses) {
                LibraryFile tune_file = f.file;
                tune_file.relative = join_abc_location(rel, address);
                found.push_back({f.path, std::move(tune_file), address, f.key});
            }
            out.expanded[rel] = at->second;
            continue;
        }
        found.push_back(std::move(f));
    }
    std::vector<LibraryFile> files;
    files.reserve(found.size());
    std::unordered_map<std::string_view, std::size_t> by_rel;
    by_rel.reserve(found.size());
    for (std::size_t i = 0; i < found.size(); ++i) {
        files.push_back(found[i].file);
        by_rel[found[i].file.relative] = i;
    }
    out.state = list_state(files);
    // The paths, tunes, keys and worker jobs in the order of the state.
    const std::size_t n = out.state.items.size();
    out.paths.reserve(n);
    out.tunes.reserve(n);
    out.file_keys.reserve(n);
    auto jobs = std::make_shared<std::vector<Job>>();
    jobs->reserve(n);
    for (const LibraryItem& item : out.state.items) {
        Found& f = found[by_rel[item.relative]];
        out.paths.push_back(f.path);
        out.tunes.push_back(f.tune);
        out.file_keys.push_back(f.key);
        jobs->push_back({item.relative, item.stamp, f.path, f.tune});
    }
    out.jobs = std::move(jobs);
    out.index = index_list(out.paths, out.file_keys, out.tunes);
    return out;
}

void SongLibrary::adopt(Listing&& listing) {
    keep_results(listing.state, state_);
    Listing old;
    old.state = std::move(state_);
    old.paths = std::move(paths_);
    old.tunes = std::move(tunes_);
    old.file_keys = std::move(file_keys_);
    old.expanded = std::move(expanded_);
    old.index = std::move(index_);
    old.jobs = std::move(all_jobs_);
    state_ = std::move(listing.state);
    paths_ = std::move(listing.paths);
    tunes_ = std::move(listing.tunes);
    file_keys_ = std::move(listing.file_keys);
    expanded_ = std::move(listing.expanded);
    index_ = std::move(listing.index);
    all_jobs_ = std::move(listing.jobs);
    index_dirty_ = false;
    has_listing_ = true;
    if (!old.state.items.empty()) {
        // Keep at most one retired listing for the worker or next lister to destroy off the frame
        // thread.
        if (retired_.size() > 1) {
            retired_.erase(retired_.begin());
        }
        retired_.push_back(std::move(old));
    }
}

void SongLibrary::wait_for_listing() {
    while (rescanning()) {
        if (lister_.joinable()) {
            lister_.join();
        }
        poll(); // takes the list in, and lists again if asked to meanwhile
    }
}

void SongLibrary::rescan() {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (lister_running_) {
            rescan_again_ = true; // what it lists may be from before the change
            return;
        }
        lister_running_ = true;
    }
    if (lister_.joinable()) {
        lister_.join(); // done already
    }
    lister_ = spawn_thread([this, roots = roots_, keys = root_keys_, split = expanded_,
                            version = expanded_version_, retired = std::move(retired_)]() mutable {
        retired.clear();
        Listing listing = list_library(roots, keys, split);
        prune_lengths(lengths_, listing);
        listing.split_version = version;
        const std::lock_guard<std::mutex> lock(mutex_);
        listed_ = std::move(listing);
        listed_ready_ = true;
        wake_loop(WakeSource::Library);
        lister_running_ = false;
    });
}

bool SongLibrary::rescanning() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return lister_running_ || listed_ready_ || rescan_again_;
}

void SongLibrary::stop_lister() {
    if (lister_.joinable()) {
        lister_.join();
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    listed_ = Listing{};
    listed_ready_ = false;
    lister_running_ = false;
    rescan_again_ = false;
}

SongLibrary::Index SongLibrary::index_list(const std::vector<fs::path>& paths,
                                           const std::vector<std::string>& file_keys,
                                           const std::vector<std::string>& tunes) {
    const std::size_t n = paths.size();
    Index index;
    index.by_path.resize(n);
    std::iota(index.by_path.begin(), index.by_path.end(), 0u);
    std::sort(index.by_path.begin(), index.by_path.end(), [&](std::uint32_t a, std::uint32_t b) {
        const int c = paths[a].native().compare(paths[b].native());
        return c != 0 ? c < 0 : a < b;
    });
    index.by_song.resize(n);
    std::iota(index.by_song.begin(), index.by_song.end(), 0u);
    std::sort(index.by_song.begin(), index.by_song.end(), [&](std::uint32_t a, std::uint32_t b) {
        const int c = file_keys[a].compare(file_keys[b]);
        if (c != 0) {
            return c < 0;
        }
        const int t = tunes[a].compare(tunes[b]);
        return t != 0 ? t < 0 : a < b;
    });
    index.by_file.resize(n);
    std::iota(index.by_file.begin(), index.by_file.end(), 0u);
    std::sort(index.by_file.begin(), index.by_file.end(), [&](std::uint32_t a, std::uint32_t b) {
        const int c = file_keys[a].compare(file_keys[b]);
        return c != 0 ? c < 0 : a < b;
    });
    return index;
}

void SongLibrary::ensure_index() const {
    if (!index_dirty_) {
        return;
    }
    index_ = index_list(paths_, file_keys_, tunes_);
    index_dirty_ = false;
}

std::optional<std::size_t> SongLibrary::find_relative(std::string_view relative) const {
    const auto it = std::lower_bound(
        state_.by_relative.begin(), state_.by_relative.end(), relative,
        [&](std::uint32_t i, std::string_view key) { return state_.items[i].relative < key; });
    if (it != state_.by_relative.end() && state_.items[*it].relative == relative) {
        return *it;
    }
    return std::nullopt;
}

std::optional<std::size_t> SongLibrary::find_path(std::string_view path) const {
    ensure_index();
    const auto it = std::lower_bound(
        index_.by_path.begin(), index_.by_path.end(), path,
        [&](std::uint32_t i, std::string_view key) { return paths_[i].native() < key; });
    if (it != index_.by_path.end() && paths_[*it].native() == path) {
        return *it;
    }
    return std::nullopt;
}

std::optional<std::size_t> SongLibrary::find_song(std::string_view key,
                                                  std::string_view tune) const {
    ensure_index();
    const auto it = std::lower_bound(
        index_.by_song.begin(), index_.by_song.end(), std::pair(key, tune),
        [&](std::uint32_t i, const std::pair<std::string_view, std::string_view>& want) {
            return std::tie(file_keys_[i], tunes_[i]) < std::tie(want.first, want.second);
        });
    if (it != index_.by_song.end() && file_keys_[*it] == key && tunes_[*it] == tune) {
        return *it;
    }
    return std::nullopt;
}

std::optional<std::size_t> SongLibrary::find_file(std::string_view key) const {
    ensure_index();
    const auto it = std::lower_bound(
        index_.by_file.begin(), index_.by_file.end(), key,
        [&](std::uint32_t i, std::string_view want) { return file_keys_[i] < want; });
    if (it != index_.by_file.end() && file_keys_[*it] == key) {
        return *it;
    }
    return std::nullopt;
}

std::vector<SongLibrary::Job> SongLibrary::pending_jobs() const {
    std::vector<Job> jobs;
    for (std::size_t i = 0; i < state_.items.size(); ++i) {
        if (state_.items[i].state == EntryState::Pending) {
            jobs.push_back({state_.items[i].relative, state_.items[i].stamp, paths_[i], tunes_[i]});
        }
    }
    return jobs;
}

void SongLibrary::set_abc_chords(bool on) {
    if (on == abc_chords_.load()) {
        return;
    }
    abc_chords_ = on;
    ++generation_; // what the running pass parses is for the old setting
    restart_pending_ = true;
    stop_ = true; // the worker leaves at its next job; poll() starts the next pass
}

void SongLibrary::prioritize(const fs::path& file) {
    const std::lock_guard<std::mutex> lock(mutex_);
    priority_.push_back(file);
}

std::vector<std::string> SongLibrary::take_notices() {
    std::vector<std::string> out;
    out.swap(notices_);
    return out;
}

std::optional<AbcKnown> SongLibrary::abc_known(const fs::path& file, std::string_view tune) const {
    if (lower(file.extension().string()) != ".abc") {
        return std::nullopt; // no other format has a listing
    }
    const std::string* key = listed_key(file);
    return key != nullptr ? abc_known_by_key(*key, tune) : std::nullopt;
}

std::optional<AbcKnown> SongLibrary::abc_known_at(std::size_t i) const {
    if (i >= paths_.size() || lower(paths_[i].extension().string()) != ".abc") {
        return std::nullopt;
    }
    return abc_known_by_key(file_keys_[i],
                            tunes_[i]); // the key the listing made: no file looked at
}

std::optional<AbcKnown> SongLibrary::abc_known_by_key(const std::string& key,
                                                      std::string_view tune) const {
    const auto at = abc_files_.find(key);
    if (at == abc_files_.end()) {
        return std::nullopt;
    }
    for (const AbcTune& t : at->second.tunes) {
        if (tune.empty() || t.address == tune) {
            AbcKnown known;
            known.tune = t;
            known.first = &t == &at->second.tunes.front();
            known.tune_count = at->second.tunes.size();
            known.file_size = at->second.size;
            known.file_mtime = at->second.mtime;
            return known;
        }
    }
    return std::nullopt;
}

AbcStatus SongLibrary::abc_status(const fs::path& file, std::string_view tune) const {
    if (lower(file.extension().string()) != ".abc") {
        return AbcStatus::NotInLibrary;
    }
    if (!has_listing_) {
        return AbcStatus::Pending; // the folders are being listed: not known yet
    }
    const std::string* found = listed_key(file);
    if (found == nullptr) {
        return AbcStatus::NotInLibrary;
    }
    const std::string& key = *found;
    const auto listed = abc_files_.find(key);
    if (listed != abc_files_.end()) {
        for (const AbcTune& t : listed->second.tunes) {
            if (tune.empty() || t.address == tune) {
                return AbcStatus::Listed;
            }
        }
        return AbcStatus::NoSuchTune;
    }
    const std::optional<std::size_t> at = index_by_key(key, {});
    if (at && state_.items[*at].state == EntryState::Pending) {
        return AbcStatus::Pending;
    }
    return AbcStatus::NotInLibrary;
}

AbcRestoreStep decide_abc_restore(const AbcRestoreState& state) {
    if (state.cancelled) {
        return AbcRestoreStep::Cancel;
    }
    if (!state.abc || state.scripted) {
        return AbcRestoreStep::Restore;
    }
    switch (state.status) {
    case AbcStatus::Listed:
    case AbcStatus::NotInLibrary:
        return AbcRestoreStep::Restore;
    case AbcStatus::Pending:
        return state.library_pending ? AbcRestoreStep::Wait : AbcRestoreStep::NotFound;
    case AbcStatus::NoSuchTune:
        return AbcRestoreStep::NotFound;
    }
    return AbcRestoreStep::Restore;
}

std::string SongLibrary::relative_path(const SongPlace& place, std::string_view tune) const {
    const fs::path key = place.key;
    for (const fs::path& root : root_keys_) {
        const fs::path rel = key.lexically_relative(root);
        const std::string text = generic(rel);
        if (rel.empty() || rel.is_absolute() || text == "." || text.rfind("..", 0) == 0) {
            continue;
        }
        // A file listed per tune is addressed per tune; any other file by its path alone.
        if (const auto at = index_by_key(generic(key), tune)) {
            if (!tunes_[*at].empty()) {
                return join_abc_location(text, tunes_[*at]);
            }
        }
        return text;
    }
    return {};
}

std::optional<fs::path> SongLibrary::resolve(std::string_view relative) const {
    const std::optional<SongPath> song = resolve_song(relative);
    return song ? std::optional<fs::path>(song->path) : std::nullopt;
}

std::optional<SongPath> SongLibrary::resolve_song(std::string_view relative) const {
    const AbcLocation where = split_abc_location(relative);
    if (where.file.empty()) {
        return std::nullopt;
    }
    const fs::path rel = fs::path(std::string(where.file));
    if (rel.is_absolute()) {
        return std::nullopt;
    }
    for (const fs::path& part : rel) {
        if (part == "..") {
            return std::nullopt;
        }
    }
    if (!has_listing_ && !roots_.empty()) {
        // No list to ask yet (a start-up restore): whoever reads the file finds out whether it
        // is there.
        return SongPath{roots_.front() / rel, std::string(where.tune)};
    }
    for (const fs::path& root : roots_) {
        const fs::path candidate = root / rel;
        if (find_path(candidate.generic_string()).has_value()) {
            return SongPath{candidate, std::string(where.tune)};
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> SongLibrary::index_of(const SongPlace& place,
                                                 std::string_view tune) const {
    return index_by_key(place.key, tune);
}

const std::string* SongLibrary::listed_key(const fs::path& file) const {
    const std::optional<std::size_t> at = find_path(file.generic_string());
    return at ? &file_keys_[*at] : nullptr;
}

std::optional<std::size_t> SongLibrary::listed_index(const fs::path& file,
                                                     std::string_view tune) const {
    const std::string* key = listed_key(file);
    return key != nullptr ? index_by_key(*key, tune) : std::nullopt;
}

std::optional<std::size_t> SongLibrary::index_by_key(const std::string& key,
                                                     std::string_view tune) const {
    if (const std::optional<std::size_t> exact = find_song(key, tune)) {
        return exact;
    }
    return find_file(key);
}

std::optional<std::size_t> SongLibrary::step(std::optional<std::size_t> current, int step) const {
    return step_item(state_, current, step);
}

} // namespace etude::app
