// SPDX-License-Identifier: GPL-3.0-or-later
#include "crash_thread.hpp"
#include "song_library.hpp"

#include "song_library_internal.hpp"

#include "hand_split_cache.hpp"
#include "log_ring.hpp"

#include "etude/abc.hpp"
#include "etude/content_hash.hpp"
#include "etude/hand_split.hpp"
#include "etude/midi_file.hpp"
#include "etude/musicxml.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <set>
#include <system_error>
#include <utility>

namespace etude::app {

namespace fs = std::filesystem;

namespace {

// For a catch block: logs what stopped the reading and returns the error the entry keeps. A throw
// that left the thread would end the app, at every start while the file is there.
std::string reading_threw(const std::string& relative) {
    try {
        throw;
    } catch (const std::exception& e) {
        log_printf("etude: reading %s failed: %s\n", relative.c_str(), e.what());
    } catch (...) {
        log_printf("etude: reading %s failed\n", relative.c_str());
    }
    return "the file could not be read";
}

// Updates a sorted index vector after expand_all() replaced a few entries with their tunes:
// surviving indices keep their relative order, and the few added tune indices are merged in.
template <class Cmp>
void patch_sorted_index(std::vector<std::uint32_t>& vec,
                        const std::vector<std::uint32_t>& old_to_new,
                        const std::vector<std::uint32_t>& added, Cmp&& cmp) {
    constexpr std::uint32_t kExpanded = ~std::uint32_t{0};
    std::size_t write = 0;
    for (const std::uint32_t old_idx : vec) {
        if (old_idx < old_to_new.size() && old_to_new[old_idx] != kExpanded) {
            vec[write++] = old_to_new[old_idx];
        }
    }
    vec.resize(write);
    std::vector<std::uint32_t> sorted_added = added;
    std::sort(sorted_added.begin(), sorted_added.end(), cmp);
    std::vector<std::uint32_t> merged;
    merged.reserve(vec.size() + sorted_added.size());
    if (sorted_added.size() <= 64) {
        std::size_t pos = 0;
        for (const std::uint32_t a : sorted_added) {
            const auto it =
                std::lower_bound(vec.begin() + static_cast<std::ptrdiff_t>(pos), vec.end(), a, cmp);
            const auto next = static_cast<std::size_t>(it - vec.begin());
            merged.insert(merged.end(), vec.begin() + static_cast<std::ptrdiff_t>(pos), it);
            merged.push_back(a);
            pos = next;
        }
        merged.insert(merged.end(), vec.begin() + static_cast<std::ptrdiff_t>(pos), vec.end());
    } else {
        std::merge(vec.begin(), vec.end(), sorted_added.begin(), sorted_added.end(),
                   std::back_inserter(merged), cmp);
    }
    vec = std::move(merged);
}

} // namespace

void SongLibrary::load_file(const fs::path& path, FileCache& file) {
    file = FileCache{};
    file.path = path;
    file.valid = true;
    if (!read_song_bytes(path, file.bytes, &file.error)) {
        return;
    }
    file.hash = content_hash(file.bytes.data(), file.bytes.size());
    file.format = sniff_song_format(file.bytes);
    std::error_code ec;
    file.size = static_cast<std::uint64_t>(fs::file_size(path, ec));
    if (ec) {
        file.size = file.bytes.size();
    }
    const auto time = fs::last_write_time(path, ec);
    file.mtime = ec ? 0 : static_cast<std::int64_t>(time.time_since_epoch().count());
    if (file.format == SongFileFormat::Abc) {
        file.tunes = list_abc_tunes(file.bytes);
    }
}

SongLibrary::Result SongLibrary::parse_entry(const std::string& relative, std::uint64_t stamp,
                                             const std::string& tune, FileCache& file,
                                             const JobContext& ctx) {
    Result r;
    r.relative = relative;
    r.stamp = stamp;
    r.generation = ctx.generation;
    if (!file.error.empty()) {
        r.error = file.error;
        return r;
    }
    std::string name = file.path.filename().string();
    std::uint64_t hash = file.hash;
    LibraryLoadOptions options;
    if (file.format == SongFileFormat::Abc) {
        const AbcTune* found = nullptr;
        for (const AbcTune& t : file.tunes) {
            if (tune.empty() || t.address == tune) {
                found = &t;
                break;
            }
        }
        if (found == nullptr) {
            r.error = tune.empty() ? "no ABC tune in the file" : "the file has no tune " + tune;
            return r;
        }
        hash = found->hash;
        options.tune = found->address;
        options.abc_tunes = &file.tunes;
        options.abc_chords = ctx.abc_chords;
        // The entry depends on the setting, so the cache keeps the two apart.
        name += ctx.abc_chords ? "|chords" : "|plain";
    }
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (const SongEntry* hit = cache_.find(hash, name)) {
            r.ok = true;
            r.entry = *hit;
            return r;
        }
    }
    // The scan splits the hands to make the entry; the open song takes the same split.
    options.split_hands = [](Song& song, std::uint64_t song_hash, bool abc_chords) {
        split_hands_cached(song, song_hash, abc_chords);
    };
    const LibraryLoad load = load_(file.bytes, file.path.filename().string(), options);
    if (!load.ok) {
        r.error = load.message.empty() ? std::string("not a song file") : load.message;
        return r;
    }
    r.ok = true;
    r.entry = load.entry;
    const std::lock_guard<std::mutex> lock(mutex_);
    cache_.insert(hash, name, r.entry, file.path.string() + "|" + tune + name);
    return r;
}

template <class Emit>
void SongLibrary::run_job(const Job& job, FileCache& file, const JobContext& ctx, Emit&& emit) {
    if (!file.valid || file.path != job.path) {
        try {
            load_file(job.path, file);
        } catch (...) {
            file.error = reading_threw(job.relative);
            file.tunes.clear();
        }
    }
    // One entry at a time, so a tune that throws leaves the file's other tunes alone.
    auto parse = [&](const std::string& relative, const std::string& tune) {
        try {
            return parse_entry(relative, job.stamp, tune, file, ctx);
        } catch (...) {
            Result r;
            r.relative = relative;
            r.stamp = job.stamp;
            r.generation = ctx.generation;
            r.error = reading_threw(relative);
            return r;
        }
    };
    // The file's listing goes with the first result of the file, for abc_known().
    auto with_listing = [&](Result r) {
        if (file.format == SongFileFormat::Abc && file.error.empty() && !file.listing_sent) {
            file.listing_sent = true;
            r.has_listing = true;
            r.tunes = file.tunes;
            r.file_size = file.size;
            r.file_mtime = file.mtime;
        }
        return r;
    };
    if (file.format == SongFileFormat::Abc && job.tune.empty() && file.tunes.size() > 1) {
        // The file holds several tunes: its entry becomes one per tune, then each is parsed.
        // A multi-tune file has no single length for the phone upload page.
        lengths_.erase(job.path);
        Result expand;
        expand.kind = Result::Kind::Expand;
        expand.relative = job.relative;
        expand.stamp = job.stamp;
        expand.generation = ctx.generation;
        emit(with_listing(std::move(expand)));
        for (const AbcTune& t : file.tunes) {
            if (stop_) {
                return;
            }
            emit(parse(join_abc_location(job.relative, t.address), t.address));
        }
        return;
    }
    Result r = parse(job.relative, job.tune);
    if (!job.tune.empty() || !r.ok || !(r.entry.duration_s > 0.0)) {
        lengths_.erase(job.path);
    } else {
        lengths_.put(job.path, r.entry.duration_s);
    }
    emit(with_listing(std::move(r)));
}

void SongLibrary::launch_worker() {
    std::shared_ptr<const std::vector<Job>> jobs;
    std::vector<std::uint32_t> pending;
    if (all_jobs_ && all_jobs_->size() == state_.items.size()) {
        jobs = all_jobs_;
        for (std::size_t i = 0; i < state_.items.size(); ++i) {
            if (state_.items[i].state == EntryState::Pending) {
                pending.push_back(static_cast<std::uint32_t>(i));
            }
        }
    } else {
        auto built = std::make_shared<std::vector<Job>>(pending_jobs());
        pending.resize(built->size());
        std::iota(pending.begin(), pending.end(), 0u);
        jobs = std::move(built);
    }
    if (pending.empty()) {
        return;
    }
    stop_ = false;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        finished_ = false;
    }
    const JobContext ctx{generation_, abc_chords_.load()};
    worker_ = spawn_thread([this, jobs = std::move(jobs), pending = std::move(pending), ctx,
                            retired = std::move(retired_)]() mutable {
        retired.clear();
        FileCache file;
        std::vector<bool> taken(pending.size(), false);
        std::size_t cursor = 0;
        for (;;) {
            if (stop_) {
                break;
            }
            // A file asked for first goes before the rest, which keep their order.
            std::size_t pick = pending.size();
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                while (pick == pending.size() && !priority_.empty()) {
                    const fs::path wanted = priority_.front();
                    priority_.erase(priority_.begin());
                    for (std::size_t i = cursor; i < pending.size(); ++i) {
                        if (!taken[i] && (*jobs)[pending[i]].path == wanted) {
                            pick = i;
                            break;
                        }
                    }
                }
            }
            if (pick == pending.size()) {
                while (cursor < pending.size() && taken[cursor]) {
                    ++cursor;
                }
                if (cursor == pending.size()) {
                    break;
                }
                pick = cursor;
            }
            taken[pick] = true;
            run_job((*jobs)[pending[pick]], file, ctx, [this](Result&& r) {
                const std::lock_guard<std::mutex> lock(mutex_);
                done_.push_back(std::move(r));
                wake_loop(WakeSource::Library);
            });
        }
        const std::lock_guard<std::mutex> lock(mutex_);
        finished_ = true;
        cv_.notify_all();
    });
}

void SongLibrary::start_loading() {
    stop_worker();
    launch_worker();
}

void SongLibrary::load_all_now() {
    stop_worker();
    FileCache file;
    const JobContext ctx{generation_, abc_chords_.load()};
    for (const Job& job : pending_jobs()) {
        run_job(job, file, ctx, [this](Result&& r) {
            const std::lock_guard<std::mutex> lock(mutex_);
            done_.push_back(std::move(r));
        });
    }
    poll();
}

bool SongLibrary::expand_all(std::vector<Result>& batch) {
    // Every file of the batch that became several tunes is replaced in one pass over the list, so
    // a library of hundreds of such files costs one rebuild, not one per file.
    ensure_index();
    std::unordered_map<std::size_t, const Result*> at; // list position -> its Expand
    for (Result& r : batch) {
        if (r.kind != Result::Kind::Expand || r.generation != generation_) {
            continue;
        }
        const std::optional<std::size_t> found = find_relative(r.relative);
        if (!found) {
            continue;
        }
        const LibraryItem& old = state_.items[*found];
        if (old.stamp != r.stamp || old.state != EntryState::Pending || r.tunes.size() < 2) {
            continue;
        }
        at[*found] = &r;
        std::vector<std::string> addresses;
        addresses.reserve(r.tunes.size());
        for (const AbcTune& t : r.tunes) {
            addresses.push_back(t.address);
        }
        expanded_[r.relative] = Expanded{r.stamp, std::move(addresses)};
        ++expanded_version_;
        if (r.tunes.back().more_tunes_follow) {
            notices_.push_back("Only the first " + std::to_string(kMaxAbcTunes) + " tunes of " +
                               r.relative + " are listed");
        }
        if (r.has_listing) {
            abc_files_[file_keys_[*found]] = AbcFile{r.file_size, r.file_mtime, r.tunes};
        }
    }
    if (at.empty()) {
        return false;
    }
    constexpr std::uint32_t kExpanded = ~std::uint32_t{0};
    std::vector<std::uint32_t> old_to_new(state_.items.size(), kExpanded);
    std::vector<std::uint32_t> added;
    std::vector<LibraryItem> items;
    std::vector<fs::path> paths;
    std::vector<std::string> tunes;
    std::vector<std::string> keys;
    const std::size_t total = state_.items.size() + at.size() * 8;
    items.reserve(total);
    paths.reserve(total);
    tunes.reserve(total);
    keys.reserve(total);
    for (std::size_t i = 0; i < state_.items.size(); ++i) {
        const auto split = at.find(i);
        if (split == at.end()) {
            old_to_new[i] = static_cast<std::uint32_t>(items.size());
            items.push_back(std::move(state_.items[i]));
            paths.push_back(std::move(paths_[i]));
            tunes.push_back(std::move(tunes_[i]));
            keys.push_back(std::move(file_keys_[i]));
            continue;
        }
        const Result& r = *split->second;
        for (const AbcTune& t : r.tunes) {
            added.push_back(static_cast<std::uint32_t>(items.size()));
            LibraryItem item;
            item.relative = join_abc_location(r.relative, t.address);
            item.stamp = r.stamp;
            item.file_title = state_.items[i].file_title;
            items.push_back(std::move(item));
            paths.push_back(paths_[i]);
            tunes.push_back(t.address);
            keys.push_back(file_keys_[i]);
        }
    }
    state_.items = std::move(items);
    paths_ = std::move(paths);
    tunes_ = std::move(tunes);
    file_keys_ = std::move(keys);
    all_jobs_.reset();
    patch_sorted_index(state_.by_relative, old_to_new, added,
                       [&](std::uint32_t a, std::uint32_t b) {
                           return state_.items[a].relative < state_.items[b].relative;
                       });
    patch_sorted_index(index_.by_path, old_to_new, added, [&](std::uint32_t a, std::uint32_t b) {
        const int c = paths_[a].native().compare(paths_[b].native());
        return c != 0 ? c < 0 : a < b;
    });
    patch_sorted_index(index_.by_song, old_to_new, added, [&](std::uint32_t a, std::uint32_t b) {
        const int c = file_keys_[a].compare(file_keys_[b]);
        if (c != 0) {
            return c < 0;
        }
        const int t = tunes_[a].compare(tunes_[b]);
        return t != 0 ? t < 0 : a < b;
    });
    patch_sorted_index(index_.by_file, old_to_new, added, [&](std::uint32_t a, std::uint32_t b) {
        const int c = file_keys_[a].compare(file_keys_[b]);
        return c != 0 ? c < 0 : a < b;
    });
    return true;
}

bool SongLibrary::apply(Result& r) {
    const std::optional<std::size_t> at = find_relative(r.relative);
    if (!at) {
        return false;
    }
    if (r.has_listing) {
        abc_files_[file_keys_[*at]] = AbcFile{r.file_size, r.file_mtime, std::move(r.tunes)};
    }
    return r.ok ? apply_loaded(state_, *at, r.stamp, std::move(r.entry))
                : apply_failed(state_, *at, r.stamp, std::move(r.error));
}

bool SongLibrary::take_listing(Listing&& listed, std::vector<Result>& batch, bool again) {
    // The folders as the lister found them, under the worker's feet: its results for songs
    // still listed apply as before, those for songs gone are dropped (by name), and a song
    // new to the list is read by the pass that starts once this one has ended.
    bool changed = expand_all(batch);
    ensure_index();
    for (Result& r : batch) {
        if (r.kind == Result::Kind::Entry && r.generation == generation_) {
            changed |= apply(r);
        }
    }
    batch.clear();
    if (listed.split_version == expanded_version_) {
        adopt(std::move(listed));
        relaunch_pending_ = true;
        changed = true;
    } else {
        again = true; // a file was split into its tunes while this was being listed
    }
    if (again) {
        rescan();
    }
    return changed;
}

bool SongLibrary::poll() {
    std::vector<Result> batch;
    Listing listed;
    bool relist = false;
    bool again = false;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        batch.swap(done_);
        if (listed_ready_) {
            listed = std::move(listed_);
            listed_ready_ = false;
            relist = true;
            again = std::exchange(rescan_again_, false);
        }
    }
    bool changed = relist && take_listing(std::move(listed), batch, again);
    changed |= expand_all(batch);
    ensure_index();
    for (Result& r : batch) {
        if (r.kind == Result::Kind::Entry && r.generation == generation_) {
            changed |= apply(r);
        }
    }
    if (restart_pending_) {
        bool ended = false;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            ended = finished_;
        }
        if (ended) {
            // The pass under the old setting is over (its worker only has to return): parse the
            // ABC songs again under the new one.
            if (worker_.joinable()) {
                worker_.join();
            }
            stop_ = false;
            restart_pending_ = false;
            invalidate_abc();
            relaunch_pending_ = false;
            launch_worker();
            changed = true;
        }
    }
    if (relaunch_pending_ && !restart_pending_) {
        bool ended = false;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            ended = finished_;
        }
        if (ended) {
            // The songs a new listing brought in are read now that the pass before it has ended.
            if (worker_.joinable()) {
                worker_.join();
            }
            relaunch_pending_ = false;
            launch_worker();
        }
    }
    return changed;
}

void SongLibrary::wait_until_settled() {
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this] { return finished_; });
        }
        if (worker_.joinable()) {
            worker_.join();
        }
        poll();
        const std::lock_guard<std::mutex> lock(mutex_);
        if (finished_ && done_.empty()) {
            break; // everything is applied, and poll() did not start another pass
        }
    }
}

} // namespace etude::app
