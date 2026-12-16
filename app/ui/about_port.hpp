// SPDX-License-Identifier: GPL-3.0-or-later
// What the About page needs from the update check and from the links it shows: a read-only view of
// where the update stands, and the actions the page's buttons take. The page draws from the view on
// the frame thread; app/update_service.hpp binds the port to the real check, which runs on a thread
// of its own.
#pragma once

#include "etude/update_feed.hpp"
#include "etude/update_handoff.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace etude::app::ui {

enum class UpdatePhase : std::uint8_t {
    NotSetUp,    // this build has no update key: nothing is offered
    NotChecked,  // not asked since the start
    Checking,
    UpToDate,
    Available,   // a newer version is out (`version`, `notes`)
    Downloading, // `percent`
    Installing,
    Failed,      // `failure` says why
};

// One release in the list of versions the page offers to install.
struct VersionChoice {
    enum class Kind : std::uint8_t { Installed, Newer, Older };
    std::string version;            // "1.2.3"
    std::vector<std::string> notes; // the first lines of its release notes
    Kind kind = Kind::Newer;
    // An older version only: what becomes of the data (core OlderData) and, for Restore, when the
    // backup it comes from was made (unix seconds), so the confirm can say which runs are lost.
    etude::OlderData data = etude::OlderData::Keep;
    std::int64_t backup_s = 0;
    std::string blocked; // an older version that cannot be installed: why, a sentence for the player
    bool beta = false;   // a beta (its number says so too); the list marks it
    std::vector<etude::NoteBlock> all_notes = {}; // all of its release notes, for the notes page
};

enum class VersionsState : std::uint8_t { NotLoaded, Loading, Ready, Failed };

// The releases for this machine, newest first, once the player asked for them.
struct VersionsView {
    bool offered = false; // this machine installs a chosen version (else the card is not drawn)
    VersionsState state = VersionsState::NotLoaded;
    std::vector<VersionChoice> items;
    std::string failure; // while Failed: the whole reason
};

struct UpdateView {
    UpdatePhase phase = UpdatePhase::NotChecked;
    std::string version;            // the newer version, "1.2.3"
    std::vector<std::string> notes; // the first lines of its release notes
    int percent = 0;                // while Downloading, 0..100
    std::string failure;            // while Failed: the whole reason, a sentence for the player
    std::string failure_summary;    // and a short one-line form of it ("" : `failure` is short enough)
    std::string detail;             // one more line under the status ("" for none)
    std::string release_page;       // the release's page, for a machine that cannot install it
    std::int64_t last_checked_s = 0; // unix seconds of the last check that got an answer; 0: never
    // "Update" installs on this machine; else it opens the release page.
    bool installable = false;
    // The phase that Retry repeats is the check (else the install).
    bool retry_is_check = true;
    // Cancel is offered: a download, an unpack, or the wait for the idle screen is on.
    bool cancellable = false;
    // A song is playing, counting in, or a run or recording is on: an install waits for the idle
    // screen, so Update is off until it ends.
    bool busy = false;
    // A beta is running with "Beta versions" off: `version` is the newest stable release below it, offered
    // as the way back to stable (installed behind the confirm of going back, with the data rule of an
    // older version); `back` is that release as the list shows it. Never offered by anything newer.
    bool going_back = false;
    VersionChoice back;
    VersionsView versions;
};

// One version's release notes, for the "What's new" card.
struct VersionNotes {
    std::string version; // "1.2.3"
    std::vector<etude::NoteBlock> blocks;
};

// The Song Sources page inside About. It lives with the port so that Get songs' credits can ask
// for it.
struct SongSourcesView {
    bool open = false;
    bool asked = false;  // asked for from elsewhere: the next visit to About keeps it open
    bool detail = false; // a narrow page: the chosen source's details in the list's place
    int chosen = 0;
    float list_scroll = 0.0f;    // where the list was when a source was opened
    bool restore_scroll = false; // put the list back there on its next frame
};

class AboutPort {
  public:
    virtual ~AboutPort() = default;

    SongSourcesView sources;
    // The Versions page (a row on About opens it in the page's place) and the version whose "go back"
    // confirm is open over it ("" for none): the page's own state, kept here like `sources`.
    struct VersionsPage {
        bool open = false;
        std::string confirm;
        std::string notes; // the version whose release notes are open ("" for none)
        bool from_update = false; // the confirm was opened from the Updates card: Cancel closes the page
    };
    VersionsPage versions_page;

    // The latest view. The reference stays valid until the next call.
    virtual const UpdateView& update() = 0;
    // "Check now" and "Retry" after a failed check. Return at once.
    virtual void check_now() = 0;
    // "Update": installs where this machine installs, else opens the release page. "Retry" after a
    // failed install is the same call.
    virtual void update_now() = 0;
    // "Cancel" while downloading.
    virtual void cancel() = 0;
    // Reads the releases for this machine (the list under Versions). Returns at once.
    virtual void want_versions() {}
    // Installs `version` from that list, the same way "Update" does; for an older one the page asked
    // the player first. Returns at once.
    virtual void install_version(const std::string& /*version*/) {}
    // Asks for the notes of the versions after `last_run` up to the running one: those kept when
    // the update was installed, else read from GitHub. Returns at once.
    virtual void want_notes_since(const std::string& /*last_run*/) {}
    // The answer, once, when it is in: newest first, empty when there are none to be had.
    virtual std::optional<std::vector<VersionNotes>> take_notes() { return std::nullopt; }
    // The app reads this each frame: whether the page's "Check automatically" switch is on.
    virtual void set_auto_check(bool on) = 0;
    // Read each frame too: whether "Beta versions" is on, so betas are offered. Switching it drops
    // what the last check found.
    virtual void set_beta_versions(bool on) = 0;
    // The app says each frame whether it is busy (a song plays, a run or a recording is on): an
    // update starts, and the app restarts for it, only while it is not.
    virtual void set_busy(bool busy) = 0;
    // How this start stands, said each frame once the first one is on screen: whether it is, and
    // whether the history database has opened and migrated. A freshly installed version tells the
    // install helper it is ready only when both are true (core ReadyGate); a history that failed
    // means it never does, and the helper goes back to the old version.
    virtual void startup_progress(bool frame_shown, HistoryOpen history) = 0;

    // Opens `url` in the browser where the machine has one and returns true; else returns false
    // and the page shows the address and its QR code (`link_sheet`).
    virtual bool open_link(const std::string& url) = 0;
    // Whether this machine has a browser that `open_link` opens.
    virtual bool opens_links() const { return false; }
    // The address whose sheet is open ("" for none). It lives here so that a developer flag can
    // start with one open.
    virtual const std::string& link_sheet() const = 0;
    virtual void set_link_sheet(std::string url) = 0;

    // Whether "Close Etude" is offered: on a desktop, not under the kiosk units (a service would
    // start the app again).
    virtual bool can_close() const { return false; }
    // Closes the app the way the window's close does, so history and settings are saved.
    virtual void close_app() {}
};

// A port with nothing behind it (the bench, the settings check): never checked, no browser.
class NullAboutPort final : public AboutPort {
  public:
    const UpdateView& update() override { return view_; }
    void check_now() override {}
    void update_now() override {}
    void cancel() override {}
    void set_auto_check(bool) override {}
    void set_beta_versions(bool) override {}
    void set_busy(bool) override {}
    void startup_progress(bool, HistoryOpen) override {}
    bool open_link(const std::string& url) override {
        sheet_ = url;
        return false;
    }
    const std::string& link_sheet() const override { return sheet_; }
    void set_link_sheet(std::string url) override { sheet_ = std::move(url); }

  private:
    UpdateView view_;
    std::string sheet_;
};

} // namespace etude::app::ui
