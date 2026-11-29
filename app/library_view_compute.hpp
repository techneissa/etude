// SPDX-License-Identifier: GPL-3.0-or-later
// Pure view algorithms shared by synchronous LibraryCatalogue and LibraryViewWorker: ranking,
// collection building, A to Z indexing, shelf building and full view computation. No threads, no
// SDL, no files.
#pragma once

#include "etude/library_browse.hpp"
#include "etude/library_collections.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace etude::app {

// What part of the library the screen shows: all of it, one collection (a folder and those inside
// it), the Inbox, or one of the player's groups.
struct LibraryScope {
    enum class Kind : std::uint8_t { All, Folder, Inbox, Group };
    Kind kind = Kind::All;
    std::string path;        // Folder
    std::uint64_t group = 0; // Group

    friend bool operator==(const LibraryScope&, const LibraryScope&) = default;
};

// One shelf of the Shelves view: a row of songs shown[begin, end) of shelf_order(), `total` songs
// in it in all (a shelf shows at most kShelfSongs).
struct LibraryShelf {
    enum class Kind : std::uint8_t {
        Recent, // played lately, the latest first
        Favourites,
        InProgress,
        Inbox,
        Collection, // key: into collections()
        Group,      // key: into the groups' order
        Section,    // grouped or searching: key into sections()
        Here,       // the songs right in the folder shown (the whole of a group or the Inbox)
    };
    Kind kind = Kind::Section;
    std::uint32_t key = 0;
    std::uint32_t begin = 0;
    std::uint32_t end = 0;
    std::uint32_t total = 0;
};

inline constexpr std::uint32_t kLibraryShelfSongs = 40;
inline constexpr std::uint32_t kNoLibraryCollection = ~std::uint32_t{0};

// Immutable per-song text facts read by ranking and collection building, made once when a song is
// built and shared read-only with the worker thread.
struct LibraryRankKey {
    std::string title_key;
    std::string relative;
    std::string composer;
    std::string composer_key;
    std::string genre;
    std::string genre_key;
    std::string folder;
};

struct LibraryViewJob {
    std::uint64_t songs_version = 0;
    std::uint64_t serial = 0;
    std::uint64_t rank_serial = 0;
    std::uint64_t collections_serial = 0;
    bool need_rank = false;
    bool need_collections = false;
    std::vector<std::shared_ptr<const LibraryRankKey>> rank_keys;
    std::vector<BrowseSong> facts;
    std::vector<std::uint8_t> include;
    std::vector<std::uint8_t> alpha_slots;
    std::vector<std::uint8_t> inbox;
    std::vector<std::uint8_t> in_here;
    std::vector<std::uint32_t> song_collection;
    std::size_t collection_count = 0;
    std::vector<std::uint32_t> group_offsets;
    std::vector<std::uint32_t> group_songs;
    std::vector<std::uint64_t> group_ids;
    std::vector<std::string> group_names;
    BrowseOrder order;
    std::int32_t today = 0;
    LibraryScope scope;
};

struct LibraryViewResult {
    std::uint64_t songs_version = 0;
    std::uint64_t serial = 0;
    std::uint64_t rank_serial = 0;
    std::uint64_t collections_serial = 0;
    bool ranked = false;
    bool has_collections = false;
    std::vector<std::uint32_t> name_rank;
    std::vector<std::uint32_t> composer_rank;
    std::vector<std::uint32_t> genre_rank;
    std::vector<std::string> composer_names;
    std::vector<std::string> genre_names;
    std::vector<Collection> collections;
    std::vector<std::uint32_t> song_collection;
    std::vector<std::uint32_t> order;
    std::vector<BrowseSection> sections;
    std::vector<LibraryShelf> shelves;
    std::vector<std::uint32_t> shelf_order;
    BrowseGroup group = BrowseGroup::None;
    LibraryScope scope;
    std::vector<std::uint64_t> group_ids;
    std::vector<std::string> group_names;
    bool has_alpha = false;
    AlphaIndex alpha{};
};

inline bool view_has_alpha(const BrowseOrder& order, bool searching, std::size_t shown_count) {
    return !searching && order.sort == BrowseSort::Name && order.group == BrowseGroup::None &&
           shown_count > 0;
}

void compute_library_ranks(std::span<const std::shared_ptr<const LibraryRankKey>> keys,
                           std::vector<std::uint32_t>& name_rank,
                           std::vector<std::uint32_t>& composer_rank,
                           std::vector<std::uint32_t>& genre_rank,
                           std::vector<std::string>& composer_names,
                           std::vector<std::string>& genre_names);

void compute_library_collections(std::span<const std::shared_ptr<const LibraryRankKey>> keys,
                                 std::string_view parent, std::vector<Collection>& collections,
                                 std::vector<std::uint32_t>& song_collection);

void compute_alpha_from_slots(std::span<const std::uint32_t> order,
                              std::span<const std::uint8_t> slots, AlphaIndex& out);

struct ShelfScratch {
    std::vector<std::uint32_t> scratch;
    std::vector<std::uint32_t> total;
    std::vector<std::uint32_t> at;
    std::vector<std::uint32_t> place;
};

void compute_library_shelves(std::span<const std::uint32_t> shown,
                             std::span<const BrowseSection> sections,
                             std::span<const BrowseSong> facts,
                             std::span<const std::uint8_t> inbox,
                             std::span<const std::uint8_t> in_here,
                             std::span<const std::uint32_t> song_collection,
                             std::size_t collection_count,
                             std::span<const std::uint32_t> group_offsets,
                             std::span<const std::uint32_t> group_songs, const BrowseOrder& order,
                             const LibraryScope& scope, bool searching,
                             std::vector<LibraryShelf>& shelves,
                             std::vector<std::uint32_t>& shelf_order, ShelfScratch& scratch);

LibraryViewResult compute_library_view(LibraryViewJob job);

} // namespace etude::app
