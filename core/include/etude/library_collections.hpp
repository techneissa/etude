// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace etude {

// Collections: the folders inside the Songs folder, nested as they are on disk. A song's folder is
// its path's folders joined by '/' ("Classical/Baroque"; empty at the top). A collection holds the
// songs in its folder and in the folders inside it.

// The Inbox folder inside Songs ("Inbox"), where uploads and USB imports land.
inline constexpr std::string_view kInboxFolderName = "Inbox";

// Whether a song in `folder` is in the collection at `path` (empty: the whole library).
bool in_collection(std::string_view folder, std::string_view path);

// Whether `folder` is the Inbox folder or inside it.
bool is_inbox_folder(std::string_view folder);

// Whether a song belongs to the Inbox: either its file lives in the Inbox folder or it is a new
// import.
bool in_inbox(std::string_view folder, bool new_import);

// Compares two folder or place names in the library's fixed order: case- and accent-folded, then
// raw bytes for ties.
bool folder_name_before(std::string_view a, std::string_view b);

struct Collection {
    std::string path; // "Classical/Baroque"
    std::string name; // "Baroque"
    std::uint32_t songs = 0;
};

// Sorts collections in the library's fixed order. When `pin_inbox` is true (at the top level),
// the Inbox folder stays first; all other folders follow by `folder_name_before`.
void sort_collections(std::vector<Collection>& collections, bool pin_inbox = false);

// Sorts relative folder paths ("" for the main Songs folder) in the library's fixed order: main
// folder first, then Inbox (and any folders inside it), then all other folders component by
// component under `folder_name_before`.
void sort_folder_paths(std::vector<std::string>& folders);

// Top-level library places in their one fixed order: the main folder ("Songs"), then Inbox, then
// folders by folded name, then groups in their saved order.
enum class LibraryPlaceKind : std::uint8_t { Main, Inbox, Folder, Group };

struct LibraryPlace {
    LibraryPlaceKind kind = LibraryPlaceKind::Folder;
    std::string name;
    std::string path;        // Folder: relative path
    std::uint64_t group = 0; // Group: SongGroup::id
    std::uint32_t songs = 0;
    std::uint32_t order = 0; // Group: saved position
};

// Orders `places` by the fixed rule: Main, Inbox, Folders (`folder_name_before`), then Groups
// (`order`, then `folder_name_before`, then `group`).
void sort_library_places(std::vector<LibraryPlace>& places);

// The collections right inside `parent`, with the songs in each (its own folders' counted in),
// ordered by `sort_collections`. `out` is reused.
void child_collections(std::span<const std::string> folders, std::string_view parent,
                       std::vector<Collection>& out);

// The parts of a collection's path, top first, each with the path up to it: "A/B" gives
// {"A", "A"}, {"B", "A/B"}. Views into `path`.
struct Crumb {
    std::string_view name;
    std::string_view path;
};
void breadcrumb(std::string_view path, std::vector<Crumb>& out);

// The Inbox: songs new to the library that the player has not done anything with yet. A song is a
// new import for kInboxDays after the library first listed it, until it is played or put in a
// group. The Inbox shows first among the collections while it holds any.
inline constexpr std::int64_t kInboxDays = 7;
bool is_new_import(std::int64_t added_utc_s, std::int64_t now_utc_s, bool played, bool grouped);

// The A to Z index beside a list sorted by name: slot 0..25 for a title starting with a to z
// (folded), 26 for anything else ("#"). Each slot holds the first place in the order of a song in
// it, or -1.
inline constexpr int kAlphaSlots = 27;
using AlphaIndex = std::array<std::int32_t, kAlphaSlots>;
int alpha_slot(std::string_view folded_title);
void alpha_index(std::span<const std::uint32_t> order, std::span<const std::string> folded_titles,
                 AlphaIndex& out);
// The slot to scroll to for a finger on `slot`: that slot when it holds songs, else the nearest
// one after it that does, else the nearest before; -1 when the index is empty.
int alpha_target(const AlphaIndex& index, int slot);

} // namespace etude
