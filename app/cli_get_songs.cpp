// SPDX-License-Identifier: GPL-3.0-or-later
#include "cli_get_songs.hpp"

#include "catalogue_service.hpp"
#include "song_library.hpp"

#include "etude/song_categories.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

namespace etude::app {

namespace {

// The system's HTTPS, keeping the last failure so a line can say what happened.
class CheckFetcher final : public Fetcher {
  public:
    FetchResult fetch(std::string_view url, std::span<const std::string_view> hosts,
                      std::uint64_t max_bytes, const FetchProgress& progress) override {
        FetchResult r = curl_.fetch(url, hosts, max_bytes, progress);
        if (!r.ok) {
            std::string what = r.detail.empty() ? r.reason : r.detail;
            if (r.status >= 300 && r.status < 400) {
                what = "redirect refused (HTTP " + std::to_string(r.status) + "): " + r.reason;
            } else if (r.status != 0 && r.status != 200) {
                what = "HTTP " + std::to_string(r.status);
            }
            failure = what + " " + std::string(url);
        }
        return r;
    }
    std::string failure; // why the last failed fetch failed, and its address

  private:
    CurlFetcher curl_;
};

struct FileCounts {
    int tried = 0;
    int loaded = 0;
    int fetch = 0;
    int sniff = 0;
    int load = 0;
    int empty = 0;
};

void check_file(CheckFetcher& fetcher, const CatalogueEntry& e, FileCounts& n) {
    const CatalogueInfo& info = catalogue_info(e.source);
    const std::string name(info.name);
    auto fail = [&](int& stage_count, const char* stage, const std::string& why) {
        ++stage_count;
        std::printf("%s: %s: %s\n", name.c_str(), stage, why.c_str());
    };
    ++n.tried;
    const FetchResult r = fetcher.fetch(e.url, info.hosts, CatalogueService::kMaxFileBytes, {});
    if (!r.ok) {
        fail(n.fetch, "fetch", fetcher.failure);
        return;
    }
    if (!catalogue_file_looks_like(catalogue_file_extension(e), r.body)) {
        fail(n.sniff, "format sniff", "not a " + catalogue_file_extension(e) + " file " + e.url);
        return;
    }
    const SongFileLoad load =
        load_song_bytes({reinterpret_cast<const std::uint8_t*>(r.body.data()), r.body.size()},
                        catalogue_file_name(e));
    if (!load.ok) {
        fail(load.no_notes ? n.empty : n.load, load.no_notes ? "empty song" : "load",
             load.error + " " + e.url);
        return;
    }
    const auto& notes = load.song.song.notes;
    if (std::none_of(notes.begin(), notes.end(),
                     [](const Note& note) { return !note.drum && !note.accompaniment; })) {
        fail(n.empty, "empty song", "nothing to play " + e.url);
        return;
    }
    ++n.loaded;
}

// How many entries each style and each era has (a song may have several styles).
void print_category_counts(const std::vector<CatalogueEntry>& entries) {
    std::array<std::size_t, kSongStyleCount> styles{};
    std::array<std::size_t, kSongEraCount> eras{};
    std::size_t no_style = 0;
    for (const CatalogueEntry& e : entries) {
        const SongCategories c = categories_of(e);
        ++eras[static_cast<std::size_t>(c.era)];
        no_style += c.styles == 0 ? 1 : 0;
        for (int s = 0; s < kSongStyleCount; ++s) {
            styles[static_cast<std::size_t>(s)] +=
                (c.styles & category_bit(static_cast<SongStyle>(s))) != 0 ? 1 : 0;
        }
    }
    std::printf("  styles:");
    for (int s = 0; s < kSongStyleCount; ++s) {
        std::printf(" %s %zu,", std::string(song_style_name(static_cast<SongStyle>(s))).c_str(),
                    styles[static_cast<std::size_t>(s)]);
    }
    std::printf(" none %zu\n  eras:", no_style);
    for (int i = 0; i < kSongEraCount; ++i) {
        std::printf(" %s %zu%s", std::string(song_era_name(static_cast<SongEra>(i))).c_str(),
                    eras[static_cast<std::size_t>(i)], i + 1 < kSongEraCount ? "," : "\n");
    }
}

} // namespace

int run_get_songs_check(int files) {
    CheckFetcher fetcher;
    bool failed = false;
    for (const CatalogueInfo& info : catalogue_infos()) {
        const std::string name(info.name);
        if (!info.enabled) {
            std::printf("%-17s off\n", name.c_str());
            continue;
        }
        std::vector<CatalogueEntry> entries;
        std::string reason;
        fetcher.failure.clear();
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = fetch_catalogue_index(fetcher, info.id, entries, reason, {});
        const double s =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        if (!ok) {
            failed = true;
            std::printf("%s: listing: %s (after %.1f s)\n", name.c_str(),
                        fetcher.failure.empty() ? reason.c_str() : fetcher.failure.c_str(), s);
            continue;
        }
        const CatalogueEntry& first = entries.front();
        std::printf("%-17s %5zu songs in %5.1f s, first: %s - %s (%s) %s\n", name.c_str(),
                    entries.size(), s, first.composer.c_str(), first.title.c_str(),
                    first.licence.c_str(), first.url.c_str());
        print_category_counts(entries);
        if (!reason.empty()) {
            failed = true;
            std::printf("%s: listing: %s: %s\n", name.c_str(), reason.c_str(),
                        fetcher.failure.c_str());
        }
        std::fflush(stdout);
        if (files <= 0) {
            continue;
        }
        // The middle of each of `count` equal stretches, so the picks cover the whole listing.
        const std::size_t count = std::min(static_cast<std::size_t>(files), entries.size());
        FileCounts n;
        for (std::size_t i = 0; i < count; ++i) {
            check_file(fetcher, entries[(2 * i + 1) * entries.size() / (2 * count)], n);
            std::fflush(stdout);
        }
        failed = failed || n.loaded != n.tried;
        std::printf("%s: listed %zu, tried %d, loaded %d, failed %d (fetch %d, format sniff %d, "
                    "load %d, empty song %d)\n",
                    name.c_str(), entries.size(), n.tried, n.loaded, n.tried - n.loaded, n.fetch,
                    n.sniff, n.load, n.empty);
        std::fflush(stdout);
    }
    return failed ? 1 : 0;
}

} // namespace etude::app
