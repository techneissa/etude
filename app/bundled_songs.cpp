// SPDX-License-Identifier: GPL-3.0-or-later
#include "bundled_songs.hpp"

#include "library_files.hpp"
#include "log_ring.hpp"
#include "song_library.hpp"
#include "update_files.hpp"

#include "etude/melody_manifest.hpp"

#include <algorithm>
#include <set>
#include <system_error>
#include <vector>

namespace etude::app {

namespace fs = std::filesystem;

namespace {

constexpr const char* kTraditionalFolder = "Traditional Songs";
constexpr const char* kOldTraditionalFolder = "Songs of the World"; // an older version's

// The song files under `root` that are not in `named` (paths under `root`) go to `removed`.
void move_unnamed(const fs::path& root, const fs::path& removed,
                  const std::set<std::string>& named) {
    std::vector<fs::path> gone;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code type_ec;
        const fs::path under = it->path().lexically_relative(root);
        if (it->is_regular_file(type_ec) && is_song_file_name(under) &&
            named.count(under.generic_string()) == 0) {
            gone.push_back(under);
        }
    }
    for (const fs::path& under : gone) {
        std::string error;
        if (move_into(root / under, removed / under.parent_path(), &error).outcome ==
            MoveOutcome::Failed) {
            log_printf("etude: could not move an old bundled song: %s\n", error.c_str());
        }
    }
}

} // namespace

void write_bundled_songs(const fs::path& root, const fs::path& removed, std::string_view manifest,
                         const MelodyFileFn& files) {
    const MelodyManifest list = parse_melody_manifest(manifest);
    if (!list.ok()) {
        return;
    }
    std::set<std::string> named;
    for (const MelodySongEntry& song : list.songs) {
        named.insert(std::string(kTraditionalFolder) + "/" + song.file);
    }
    std::error_code ec;
    if (fs::is_directory(root / kOldTraditionalFolder, ec)) {
        std::string error;
        if (move_folder_into(root / kOldTraditionalFolder, removed, &error).outcome ==
            MoveOutcome::Failed) {
            log_printf("etude: could not move the old bundled songs: %s\n", error.c_str());
        }
    }
    // Before the writes: a name that changed only in its letters' case is then written afresh.
    move_unnamed(root, removed, named);
    for (const MelodySongEntry& song : list.songs) {
        const std::span<const std::uint8_t> bytes = files(song.file);
        const fs::path to = root / kTraditionalFolder / song.file;
        std::vector<std::uint8_t> there;
        if (read_song_bytes(to, there, nullptr) && std::ranges::equal(there, bytes)) {
            continue; // left alone, so the library need not read it again
        }
        int error = 0;
        if (!write_file_atomic(to, std::string(bytes.begin(), bytes.end()), &error)) {
            log_printf("etude: could not write the bundled song %s (error %d)\n", song.file.c_str(),
                       error);
        }
    }
}

BundledSongs bundled_songs(std::string_view manifest, const MelodyFileFn& files) {
    BundledSongs out;
    for (const MelodySongEntry& song : parse_melody_manifest(manifest).songs) {
        const SongFileLoad load = load_song_bytes(files(song.file), song.file);
        if (!load.ok) {
            log_printf("etude: the bundled song %s does not load\n", song.file.c_str());
            continue;
        }
        BundledSong shown;
        shown.country = song.country;
        shown.origin.title = song.english;
        shown.origin.licence = song.licence;
        out.emplace(load.song.hash, std::move(shown));
    }
    return out;
}

} // namespace etude::app
