// SPDX-License-Identifier: GPL-3.0-or-later
// The "What's new" card after an update (ui/whats_new_card.hpp). The first start of a newer version
// (core note_version_start) asks the update service for the notes; the card waits for the idle
// start screen and, once closed, the device's `last_version_run` moves to this version, so it never
// comes back. A first install only stores its version. A developer run shows it with
// --whats-new-demo alone.
#include "window_state.hpp"

#include "history_store.hpp"
#include "settings_store.hpp"
#include "whats_new_demo.hpp"

#include "etude/version.hpp"

#include <string>
#include <system_error>
#include <utility>

namespace etude::app {
namespace {

// Quiet for this long after the last key before the card comes.
constexpr std::int64_t kWhatsNewQuietNs = 1'000'000'000;
constexpr long kWhatsNewDemoFrame = 8;

} // namespace

bool earlier_run_in(const std::filesystem::path& data_dir) {
    std::error_code ec;
    const auto holds = [&](std::string_view name) {
        return std::filesystem::exists(data_dir / name, ec);
    };
    return holds(kSettingsFileName) || holds(kSettingsBackupName) || holds(kHistoryFileName);
}

void WindowState::start_whats_new() {
    whats_new_stage = WhatsNewStage::Done;
    // --whats-new-demo saved: the settings folder read as a player's, as 0.1.2 would.
    const bool saved_demo = opt.whats_new_demo == "saved";
    if (!opt.whats_new_demo.empty() && !saved_demo) {
        show_when_idle(kWhatsNewDemoVersion, whats_new_demo_notes(opt.whats_new_demo));
        return;
    }
    if (!saved_demo && (developer_run(opt) || etude::app_is_dev_build())) {
        return;
    }
    const std::string current(saved_demo ? "0.1.2" : etude::app_version());
    if (!etude::note_version_start(model.app, ran_before, current)) {
        return;
    }
    if (saved_demo) {
        show_when_idle(current, whats_new_demo_notes(model.app.last_version_run, current));
        return;
    }
    whats_new.version = current;
    about_port->want_notes_since(model.app.last_version_run);
    whats_new_stage = WhatsNewStage::Asked;
}

void WindowState::show_when_idle(std::string version, std::vector<ui::VersionNotes> notes) {
    whats_new.title = (notes.empty() ? "Updated to " : "What's new in ") + version;
    whats_new.release_page = std::string(etude::kRepositoryUrl) + "/releases/tag/v" + version;
    whats_new.version = std::move(version);
    whats_new.notes = std::move(notes);
    whats_new_stage = WhatsNewStage::Due;
}

void WindowState::update_whats_new(std::int64_t now) {
    if (whats_new_stage == WhatsNewStage::Unchecked) {
        start_whats_new();
    }
    if (whats_new_stage == WhatsNewStage::Asked) {
        if (auto notes = about_port->take_notes()) {
            show_when_idle(whats_new.version, std::move(*notes));
        }
    }
    if (whats_new_stage != WhatsNewStage::Due) {
        return;
    }
    // The start screen only: nothing opened over it, nothing played or being brought in, and no
    // other card, the medal's among them.
    const bool blocked = ui.panel_open() || ui.profile_open() || songs.playing() ||
                         songs.counting_down() || shown_run().phase() != etude::RunPhase::Idle ||
                         sections.view().plan_running || replay.viewing() || results_card ||
                         device_check.open() || crash.view() != nullptr || ui.celebrating() ||
                         restore_waiting || saved_restore.active() || pending_open;
    if (blocked) {
        whats_new_up = false;
    } else if (!whats_new_up) {
        whats_new_up = opt.whats_new_demo.empty() ? session.keys.held_count() == 0 &&
                                                        now - last_activity_ns >= kWhatsNewQuietNs
                                                  : frame_index >= kWhatsNewDemoFrame;
    }
}

void WindowState::close_whats_new() {
    if (opt.whats_new_demo.empty()) {
        model.app.last_version_run = whats_new.version;
    }
    whats_new_stage = WhatsNewStage::Done;
    whats_new_up = false;
    about_port->set_link_sheet("");
}

bool WindowState::whats_new_key(const SDL_KeyboardEvent& key) {
    if (!whats_new_up) {
        return false;
    }
    if (!key.repeat && (key.scancode == SDL_SCANCODE_SPACE || key.scancode == SDL_SCANCODE_RETURN ||
                        key.scancode == SDL_SCANCODE_KP_ENTER)) {
        close_whats_new();
    }
    return true;
}

} // namespace etude::app
