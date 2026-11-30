// SPDX-License-Identifier: GPL-3.0-or-later
// The songs that come with the app, the manifest's `song` lines ("Traditional Songs"): written
// into a folder of the app's own, which the library lists like any other, and known by content hash
// for what the library shows beside them. The caller hands in the manifest's text and its files.
#pragma once

#include "etude/song_catalogue.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>

namespace etude::app {

// The bytes of a bundled file by name; empty for none.
using MelodyFileFn = std::function<std::span<const std::uint8_t>(std::string_view name)>;

struct BundledSong {
    std::string country; // shown where a song's genre shows, unless the player set one
    SongOrigin origin;   // the details card's line: its name in English and its licence
};
using BundledSongs = std::unordered_map<std::uint64_t, BundledSong>;

// The folder's name inside the settings folder.
inline constexpr const char* kBundledFolder = "Bundled songs";

// Writes each song into `root`/Traditional Songs, only where the file there differs. The folder of the
// pack's old name moves whole into `removed`. A song file under `root` that the manifest does not name (an older version's) moves into `removed`, in the
// folders it had; nothing is erased. A manifest with errors changes nothing.
void write_bundled_songs(const std::filesystem::path& root, const std::filesystem::path& removed,
                         std::string_view manifest, const MelodyFileFn& files);
// What the library shows beside each of them.
BundledSongs bundled_songs(std::string_view manifest, const MelodyFileFn& files);

} // namespace etude::app
