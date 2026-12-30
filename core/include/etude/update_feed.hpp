// SPDX-License-Identifier: GPL-3.0-or-later
// Reading the public repository's releases for the update check: GitHub's answer for
// `releases/latest` (stable only) or for the list of releases (betas too), which one to offer, the
// release's notes, and the choice of the files to download. Pure text in,
// plain structs out: no file system, no network. The fetching is app/update_service.hpp's.
//
// Nothing here is trusted by itself. Every address that leaves this file must have the shape of a
// download of this repository's own release, and the downloaded tarball is trusted only through
// its minisign signature (update_key.hpp).
#pragma once

#include "etude/release_info.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace etude {

inline constexpr std::string_view kRepositoryUrl = "https://github.com/techneissa/etude";
inline constexpr std::string_view kBuyMeACoffeeUrl = "https://buymeacoffee.com/techneissa";
inline constexpr std::string_view kLatestReleaseUrl =
    "https://api.github.com/repos/techneissa/etude/releases/latest";
// The newest releases, pre-releases among them, which `releases/latest` never answers with.
inline constexpr std::string_view kReleaseListUrl =
    "https://api.github.com/repos/techneissa/etude/releases?per_page=10";
// The file of a release that says which tarball it holds (release_info.hpp).
inline constexpr std::string_view kReleaseInfoAsset = "release.json";
// The same for the Mac's zip. It is a file of its own so that the Pi's release.json, which versions
// already out read, never describes another system's file.
inline constexpr std::string_view kReleaseInfoAssetMac = "release-macos.json";

// The release-info file to read on this machine: kReleaseInfoAssetMac on a Mac, else kReleaseInfoAsset.
std::string_view release_info_asset_for(const MachineOs& machine);

// The only hosts the update check and download may reach: the API, GitHub's download address, and
// the hosts GitHub sends a release asset's redirect to (its current one and the older ones).
std::span<const std::string_view> update_fetch_hosts();

struct ReleaseAsset {
    std::string name;
    std::string url;
    std::uint64_t size = 0;
};

struct LatestRelease {
    std::string tag;      // "v1.2.3", or "v1.2.3-beta.1" for a beta
    std::string version;  // "1.2.3", "1.2.3-beta.1"
    std::string notes;    // the release's text, as written
    std::string page_url; // this repository's page for the release, built from the tag
    std::vector<ReleaseAsset> assets;
};

enum class FeedError : std::uint8_t {
    None,
    TooLarge,     // over kMaxFeedBytes
    NotJson,      // not JSON, nested too deep, or not an object (a list: not an array)
    MissingField, // tag_name is absent
    BadField,     // a tag that is not "v" and a release version
    Withdrawn,    // a draft, or a stable version marked pre-release: never offered
};

struct LatestReleaseResult {
    LatestRelease release;
    FeedError error = FeedError::None;
    std::string field;

    bool ok() const { return error == FeedError::None; }
};

inline constexpr std::size_t kMaxFeedBytes = 512 * 1024;
inline constexpr std::size_t kMaxFeedListBytes = 2 * 1024 * 1024;

// Reads the answer of `releases/latest`: tag_name, body, draft, prerelease and assets
// (name, size, browser_download_url). An asset whose address is not the download of that name from
// this repository's release `tag` is left out, so every address in the result is one we may fetch.
LatestReleaseResult parse_latest_release(std::string_view json);

struct ReleaseListResult {
    std::vector<LatestRelease> releases;
    FeedError error = FeedError::None; // TooLarge or NotJson

    bool ok() const { return error == FeedError::None; }
};

// Reads the answer of the releases list (up to kMaxFeedListBytes), each entry as above. An entry
// that would be refused alone is left out.
ReleaseListResult parse_release_list(std::string_view json);

// The release to offer a player who runs `installed`: the newest of `releases` that is newer than
// it, a beta only with `betas` on. Null when there is none; a player who turned betas off while
// running one is offered the way back to a stable release by release_to_leave_beta. With
// `installed_dev`, `installed` is an unreleased build of that version, so the finished release of
// the same version is offered once out, while older versions never are.
const LatestRelease* release_to_offer(std::span<const LatestRelease> releases,
                                      std::string_view installed, bool betas,
                                      bool installed_dev = false);

// For a player who runs a beta with "Beta versions" off and has no newer stable release to move to:
// the newest stable release older than the beta, the way back to stable. Null for a stable or
// unreleased dev `installed`, or when no stable release is older.
const LatestRelease* release_to_leave_beta(std::span<const LatestRelease> releases,
                                           std::string_view installed, bool installed_dev = false);

// The releases to list for a player who runs `installed`, newest first, at most `max`: stable ones,
// betas too with `betas` on, and the installed one whatever it is (not when `installed_dev`). A
// version is listed once.
std::vector<const LatestRelease*> release_choices(std::span<const LatestRelease> releases,
                                                  std::string_view installed, bool betas,
                                                  std::size_t max, bool installed_dev = false);

// The asset called `name`, or null.
const ReleaseAsset* find_release_asset(const LatestRelease& release, std::string_view name);

// What the release holds for this machine, given the release.json it announced.
enum class PickResult : std::uint8_t {
    Ok,
    WrongVersion,     // release.json is for another version than the release's tag
    NotThisMachine,   // built for another arch, or a system this one is not (release_fits_machine)
    MissingTarball,   // the release has no file of the name release.json gives
    MissingSignature, // ... or no .minisig for it
};

struct AssetPick {
    PickResult result = PickResult::MissingTarball;
    ReleaseAsset tarball;
    ReleaseAsset signature;
};

AssetPick pick_release_assets(const LatestRelease& release, const ReleaseInfo& info,
                              const MachineOs& machine);

// One line of a release's notes as it is shown: what it was in the markdown, and its words with the
// marks (emphasis, code ticks, links, a pull request's "by @who in <address>" tail) dropped.
struct NoteBlock {
    enum class Kind : std::uint8_t { Heading, Bullet, Text };
    Kind kind = Kind::Text;
    std::string text;

    friend bool operator==(const NoteBlock&, const NoteBlock&) = default;
};

// The lines of a release's notes: blank lines, code blocks, rules, comments and the generated
// headings and changelog line left out.
std::vector<NoteBlock> release_notes_blocks(std::string_view notes);

// The first `max_lines` of those, as plain text for a small card, each whole.
std::vector<std::string> release_notes_lines(std::string_view notes, std::size_t max_lines);

// Stands for the version last run on a device that ran one from before versions were stored.
inline constexpr std::string_view kEarlierVersion = "0.0.0";

// The releases whose notes are new to a player who last ran `last_run` and now runs `current`:
// those after `last_run` up to `current`, newest first, each version once, betas only when
// `current` is one; `current` alone when `last_run` is kEarlierVersion. None when `last_run` is
// empty (a first install) or `current` is not newer.
std::vector<const LatestRelease*> releases_since(std::span<const LatestRelease> releases,
                                                 std::string_view last_run,
                                                 std::string_view current);

} // namespace etude
