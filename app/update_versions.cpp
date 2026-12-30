// SPDX-License-Identifier: GPL-3.0-or-later
// The list under About's Versions, in the update service's worker: the newest few releases that hold
// files for this machine, and for each older one what becomes of the player's data if it is installed
// (core older_data_plan). The list is read when the player asks for it, never by the automatic check.
// Installing one is the update's own path (update_install.cpp). Nothing here runs on the frame thread.
#include "update_service_shared.hpp"

#include "update_status.hpp"

#include "etude/semver.hpp"

#include <chrono>
#include <filesystem>
#include <system_error>
#include <utility>

namespace etude::app {

namespace {

namespace fs = std::filesystem;

constexpr std::size_t kListed = 5;      // releases the list holds
constexpr std::size_t kCandidates = 10; // releases looked at to find them (GitHub's page of the list)
constexpr std::size_t kNotesLines = 2;

} // namespace

// (the marker is written last, so a backup without it is not whole)
std::int64_t backup_time(const fs::path& backup_dir, const std::string& version) {
    if (backup_dir.empty()) {
        return 0;
    }
    std::error_code ec;
    const fs::path marker = backup_dir / version / ".complete";
    if (!fs::is_regular_file(marker, ec) || ec) {
        return 0;
    }
    const auto written = fs::last_write_time(marker, ec);
    if (ec) {
        return 0;
    }
    const auto on_system_clock = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        written - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
    return std::chrono::duration_cast<std::chrono::seconds>(on_system_clock.time_since_epoch()).count();
}

void plan_older(const UpdateOptions& options, ui::VersionChoice& choice, UpdateOffer& offer) {
    choice.kind = ui::VersionChoice::Kind::Older;
    choice.backup_s = backup_time(options.backup_dir, offer.release.version);
    choice.data = older_data_plan(options.data_format, offer.info.data_format, choice.backup_s != 0);
    offer.older = true;
    offer.restore = choice.data == OlderData::Restore;
    if (choice.data == OlderData::NoBackup) {
        offer.valid = false;
        choice.blocked = older_blocked_text(!options.backup_dir.empty());
    }
}

void UpdateService::Shared::forget_versions() {
    {
        std::lock_guard lock(mutex);
        choices.clear();
    }
    ui::UpdateView view = current();
    if (view.versions.state != ui::VersionsState::NotLoaded) {
        view.versions.state = ui::VersionsState::NotLoaded;
        view.versions.items.clear();
        view.versions.failure.clear();
        publish(std::move(view));
    }
}

void UpdateService::Shared::run_versions() {
    ui::UpdateView view = current();
    view.versions = ui::VersionsView{};
    view.versions.offered = options.installs && !options.update_dir.empty() && options.mac.blocked.empty();
    view.versions.state = ui::VersionsState::Loading;
    publish(view);
    const auto still_wanted = [this](std::uint64_t, std::uint64_t) { return !stopping(); };
    const auto give_up = [&](FailureText why) {
        view.versions.state = ui::VersionsState::Failed;
        view.versions.failure = std::move(why.full);
        publish(view);
    };
    const auto cancelled = [&] {
        view.versions.state = ui::VersionsState::NotLoaded;
        publish(view);
    };
    bool with_betas = false;
    {
        std::lock_guard lock(mutex);
        with_betas = betas.value_or(false);
    }
    FetchResult feed = options.fetcher->fetch(kReleaseListUrl, update_fetch_hosts(), kMaxFeedListBytes,
                                              still_wanted);
    if (feed.cancelled) {
        cancelled();
        return;
    }
    if (!feed.ok) {
        give_up(fetch_failure_text(feed));
        return;
    }
    const ReleaseListResult list = parse_release_list(feed.body);
    if (!list.ok()) {
        give_up({"GitHub's answer could not be read", "Unreadable answer"});
        return;
    }
    std::vector<UpdateOffer> offers;
    const std::string_view info_name = release_info_asset_for(options.machine.view());
    for (const LatestRelease* release : release_choices(
             list.releases, options.current_version, with_betas, kCandidates, options.dev_build)) {
        if (offers.size() >= kListed) {
            break;
        }
        const ReleaseAsset* info_asset = find_release_asset(*release, info_name);
        if (info_asset == nullptr) {
            continue; // made before releases carried files for this system
        }
        const FetchResult info_file = options.fetcher->fetch(info_asset->url, update_fetch_hosts(),
                                                             kMaxReleaseInfoBytes, still_wanted);
        if (info_file.cancelled) {
            cancelled();
            return;
        }
        if (!info_file.ok && info_file.status != 404) {
            give_up(fetch_failure_text(info_file));
            return;
        }
        const ReleaseInfoResult info = info_file.ok ? parse_release_info(info_file.body) : ReleaseInfoResult{};
        if (!info_file.ok || !info.ok()) {
            continue;
        }
        const AssetPick pick = pick_release_assets(*release, info.info, options.machine.view());
        if (pick.result != PickResult::Ok) {
            continue; // not built for this system
        }
        ui::VersionChoice choice;
        choice.version = release->version;
        choice.notes = release_notes_lines(release->notes, kNotesLines);
        choice.all_notes = release_notes_blocks(release->notes);
        choice.beta = release->version.find('-') != std::string::npos;
        UpdateOffer offer{view.versions.offered, *release, info.info, pick, {}, false, false};
        switch (compare_versions(release->version, options.current_version, options.dev_build)) {
        case VersionOrder::Same:
            choice.kind = ui::VersionChoice::Kind::Installed;
            offer.valid = false;
            break;
        case VersionOrder::Older:
            plan_older(options, choice, offer);
            break;
        default:
            choice.kind = ui::VersionChoice::Kind::Newer;
            if (options.dev_build && options.mac.bundle.empty() &&
                release->version == options.current_version) {
                offer.valid = false;
                choice.blocked = "Can't install over a development build in the same version "
                                 "folder. You can download it from GitHub.";
            } else {
                offer.feed = feed.body;
            }
            break;
        }
        view.versions.items.push_back(std::move(choice));
        offers.push_back(std::move(offer));
    }
    view.versions.state = ui::VersionsState::Ready;
    {
        std::lock_guard lock(mutex);
        // "Beta versions" switched during this read: its list is not kept.
        if (choice_changed) {
            return;
        }
        choices = std::move(offers);
    }
    publish(std::move(view));
}

} // namespace etude::app
