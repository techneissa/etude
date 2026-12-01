// SPDX-License-Identifier: GPL-3.0-or-later
// The release notes behind the "What's new" card, in the update service's worker. An install keeps
// GitHub's answer beside the settings (the list of releases, so skipped versions are in it); the
// version that starts reads it there, and asks GitHub for the list only when what was kept does not
// reach it. Nothing here runs on the frame thread. The answer is parsed by the same strict reader
// as the check's (core update_feed.hpp).
#include "log_ring.hpp"
#include "loop_wake.hpp"
#include "update_service_shared.hpp"

#include <utility>
#include <vector>

namespace etude::app {

namespace {

// A list of releases (GitHub's, or one kept as it came), rather than `releases/latest`'s one.
bool is_list(const std::string& json) {
    const std::size_t at = json.find_first_not_of(" \t\r\n");
    return at != std::string::npos && json[at] == '[';
}

std::vector<ui::VersionNotes> notes_of(const ReleaseListResult& list, const std::string& last_run,
                                       const std::string& current) {
    std::vector<ui::VersionNotes> notes;
    for (const LatestRelease* release : releases_since(list.releases, last_run, current)) {
        std::vector<NoteBlock> blocks = release_notes_blocks(release->notes);
        if (!blocks.empty()) {
            notes.push_back({release->version, std::move(blocks)});
        }
    }
    return notes;
}

} // namespace

void UpdateService::Shared::keep_notes(const std::string& feed) {
    if (options.notes_file.empty() || !options.writes_state || feed.empty()) {
        return;
    }
    std::string kept = feed;
    if (!is_list(kept)) {
        // A stable check read one release: the list holds the versions skipped on the way to it.
        FetchResult list = options.fetcher->fetch(
            kReleaseListUrl, update_fetch_hosts(), kMaxFeedListBytes,
            [this](std::uint64_t, std::uint64_t) { return !stop_requested(); });
        if (list.ok && parse_release_list(list.body).ok()) {
            kept = std::move(list.body);
        }
    }
    if (!write_file_atomic(options.notes_file, kept)) {
        log_printf("update: the release notes could not be kept\n");
    }
}

void UpdateService::Shared::gather_notes(const std::string& last_run) {
    std::string kept;
    if (!options.notes_file.empty()) {
        kept = read_file_start(options.notes_file, kMaxFeedListBytes);
    }
    const bool whole = is_list(kept);
    std::vector<ui::VersionNotes> found_notes = notes_of(
        parse_release_list(whole ? kept : "[" + kept + "]"), last_run, options.current_version);
    const auto reaches = [this](const std::vector<ui::VersionNotes>& n) {
        return !n.empty() && n.front().version == options.current_version;
    };
    // One release kept alone says nothing of the versions skipped before it.
    if (options.key_ready && !(whole && reaches(found_notes))) {
        const FetchResult list =
            options.fetcher->fetch(kReleaseListUrl, update_fetch_hosts(), kMaxFeedListBytes,
                                   [this](std::uint64_t, std::uint64_t) { return !stopping(); });
        if (list.ok) {
            std::vector<ui::VersionNotes> read =
                notes_of(parse_release_list(list.body), last_run, options.current_version);
            if (reaches(read)) {
                found_notes = std::move(read);
            }
        }
    }
    {
        std::lock_guard lock(mutex);
        notes = std::move(found_notes);
    }
    wake_loop(WakeSource::Update);
}

} // namespace etude::app
