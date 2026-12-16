// SPDX-License-Identifier: GPL-3.0-or-later
// A stand-in for the update check's port with a fixed view, for `--about-demo` (the headless shots
// and the icon audit of the About page, which must look the same on every run and reach no
// network). A link never opens a browser, so its sheet shows. No SDL.
#pragma once

#include "update_status.hpp"
#include "ui/about_port.hpp"

#include <chrono>
#include <string>

namespace etude::app {

class DemoAboutPort final : public ui::AboutPort {
  public:
    // `state`: "notchecked", "checking", "uptodate", "available" (installs here), "available-page"
    // (a machine that opens the release page instead), "available-blocked" (a Mac whose app cannot be
    // replaced where it runs: the status line says why), "restarting" (a Mac install handing over to
    // its relaunch script), "downloading", "installing", "failed",
    // "failed-install" (a long reason, behind the (!) icon), "failed-wrap" (a short form that needs
    // two lines at the narrowest side by side), "waiting" (an install that waits until nothing is
    // playing), "notset", "versions" (the Versions page with its list), "versions-closed" (the row
    // only; the page reads the list when opened), "versions-confirm" (the confirm of going back to a
    // version whose data is put back), "versions-keep" (the same where the data stays), "versions-notes" (one release's notes), "going-back" (a
    // beta runs with "Beta versions" off: the stable version below it is offered) or "going-back-confirm"
    // (its confirm).
    bool can_close() const override { return true; }

    explicit DemoAboutPort(const std::string& state) {
        using ui::UpdatePhase;
        // Two hours ago, so "Last checked 2 h ago" holds for any shot taken within the hour.
        const std::int64_t some_time =
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch())
                .count() -
            2 * 60 * 60 - 30;
        view_.release_page = "https://github.com/techneissa/etude/releases/tag/v1.1.0";
        view_.last_checked_s = some_time;
        if (state.rfind("versions", 0) == 0) {
            view_.phase = UpdatePhase::UpToDate;
            view_.versions.offered = true;
            if (state != "versions-closed") {
                fill_versions(some_time);
            }
            if (state == "versions" || state == "versions-confirm" || state == "versions-keep") {
                versions_page.open = true;
            }
            if (state == "versions-notes") {
                versions_page.open = true;
                versions_page.notes = "1.0.0";
            }
            if (state == "versions-confirm") {
                versions_page.confirm = "1.0.0";
            } else if (state == "versions-keep") {
                versions_page.confirm = "1.0.1";
            }
        } else if (state == "going-back" || state == "going-back-confirm") {
            view_.phase = UpdatePhase::Available;
            view_.version = "1.1.0";
            view_.going_back = true;
            view_.installable = true;
            view_.detail = "You run a beta. Go Back installs the stable version";
            view_.back.version = "1.1.0";
            view_.back.kind = ui::VersionChoice::Kind::Older;
            view_.back.data = OlderData::Restore;
            view_.back.backup_s = some_time - 2 * 24 * 60 * 60;
            if (state == "going-back-confirm") {
                versions_page.open = true;
                versions_page.confirm = "1.1.0";
                versions_page.from_update = true;
            }
        } else if (state == "notset") {
            view_.phase = UpdatePhase::NotSetUp;
            view_.last_checked_s = 0;
        } else if (state == "notchecked") {
            view_.last_checked_s = 0;
        } else if (state == "checking") {
            view_.phase = UpdatePhase::Checking;
        } else if (state == "uptodate") {
            view_.phase = UpdatePhase::UpToDate;
        } else if (state == "failed" || state == "failed-install" || state == "failed-wrap") {
            view_.phase = UpdatePhase::Failed;
            // The words the page would show for these, from the same functions the service uses.
            FetchResult limited;
            limited.status = 403;
            const FailureText why =
                state == "failed"
                    ? fetch_failure_text(limited)
                : state == "failed-wrap"
                    ? FailureText{"The installer did not pick the update up within five minutes",
                                  "Installer did not pick it up in time"}
                    : helper_failure_text(
                          "1.1.0", "the new version did not reach its first frame, so version "
                                   "0.1.0 was put back");
            view_.failure = why.full;
            view_.failure_summary = why.summary;
            view_.retry_is_check = state == "failed";
        } else {
            view_.phase = UpdatePhase::Available;
            view_.version = "1.1.0";
            view_.notes = {"Learn: the circle of fifths for every key",
                           "A new About page, with updates",
                           "Faster start on the Pi",
                           "Fixes for the section editor"};
            view_.installable = state != "available-page" && state != "available-blocked";
            if (state == "available-blocked") { // a Mac that cannot replace its bundle where it stands
                view_.detail = "Can't install here: it runs from a disk image. Update opens the release page";
            }
            if (state == "downloading") {
                view_.phase = UpdatePhase::Downloading;
                view_.percent = 62;
                view_.cancellable = true;
            } else if (state == "installing") {
                view_.phase = UpdatePhase::Installing;
            } else if (state == "restarting") { // the Mac's last step before the app closes
                view_.phase = UpdatePhase::Installing;
                view_.detail = "Restarting to finish the install";
            } else if (state == "waiting") { // an install waiting for the idle screen
                view_.phase = UpdatePhase::Installing;
                view_.detail = "Waiting until nothing is playing";
                view_.cancellable = true;
            }
        }
    }

    const ui::UpdateView& update() override { return view_; }
    void check_now() override {}
    void update_now() override {}
    void cancel() override {}
    void want_versions() override {
        if (view_.versions.state == ui::VersionsState::NotLoaded) {
            fill_versions(view_.last_checked_s);
        }
    }
    void set_auto_check(bool) override {}
    void set_beta_versions(bool) override {}
    void set_busy(bool busy) override { view_.busy = busy; }
    void startup_progress(bool, HistoryOpen) override {}
    bool open_link(const std::string& url) override {
        sheet_ = url;
        return false;
    }
    const std::string& link_sheet() const override { return sheet_; }
    void set_link_sheet(std::string url) override { sheet_ = std::move(url); }

  private:
    // The list the page shows: a newer version, the installed one (1.1.0), an older one whose data is
    // put back from a backup, one that reads today's data as it is, and one with no backup to go back to.
    void fill_versions(std::int64_t backup_s) {
        using ui::VersionChoice;
        view_.versions.state = ui::VersionsState::Ready;
        view_.versions.items = {
            {"1.2.0-beta.1", {"Learn: the circle of fifths for every key", "Faster start on the Pi"}, VersionChoice::Kind::Newer,
             OlderData::Keep, 0, "", true},
            {"1.1.0", {"A new About page, with updates", "Fixes for the section editor"}, VersionChoice::Kind::Installed,
             OlderData::Keep, 0, ""},
            {"1.0.1", {"Fixes for the metronome"}, VersionChoice::Kind::Older, OlderData::Keep, 0, ""},
            {"1.0.0", {"The first release"}, VersionChoice::Kind::Older, OlderData::Restore, backup_s - 3 * 24 * 60 * 60, ""},
            {"0.9.0", {"A first look for testers"}, VersionChoice::Kind::Older, OlderData::NoBackup, 0,
             older_blocked_text(true)},
        };
        for (VersionChoice& item : view_.versions.items) { // the notes page: a heading, the lines, more
            item.all_notes = {{NoteBlock::Kind::Heading, "What's new"}};
            for (const std::string& line : item.notes) {
                item.all_notes.push_back({NoteBlock::Kind::Bullet, line});
            }
            item.all_notes.push_back({NoteBlock::Kind::Text, "Thank you to everyone who tried the early versions and sent notes."});
        }
    }

    ui::UpdateView view_;
    std::string sheet_;
};

} // namespace etude::app
