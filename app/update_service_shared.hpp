// SPDX-License-Identifier: GPL-3.0-or-later
// What the update service's worker thread shares with the frame thread's side of the service
// (update_service.cpp), and the two things the worker does: the check (update_service.cpp) and the
// install (update_install.cpp). Internal to those files.
#pragma once

#include "update_files.hpp"
#include "update_service.hpp"
#include "update_status.hpp"

#include "etude/release_info.hpp"

#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace etude::app {

// The release the last check found for this machine, kept for "Update".
struct UpdateOffer {
    bool valid = false;
    LatestRelease release;
    ReleaseInfo info;
    AssetPick pick;
    std::string feed; // GitHub's answer it came from: one release, or the list of them
    // An older version the player confirmed going back to, and whether its data is put back from the
    // backup that was taken before the update from it.
    bool older = false;
    bool restore = false;
};

// When the backup the helper took before the update from `version` was made, unix seconds; 0 for none
// (also where this system keeps none: `backup_dir` empty).
std::int64_t backup_time(const std::filesystem::path& backup_dir, const std::string& version);

// What installing `offer.release`, older than the running version, does to the data (core
// older_data_plan, from the release's data format and the backup there is): the choice as the page
// shows it, and the flags the request carries. An offer that cannot be installed is not valid.
void plan_older(const UpdateOptions& options, ui::VersionChoice& choice, UpdateOffer& offer);

struct UpdateService::Shared {
    explicit Shared(UpdateOptions o);

    UpdateOptions options;
    std::mutex mutex;
    std::condition_variable cv;
    bool quit = false;
    bool check_wanted = false;
    bool install_wanted = false;
    bool versions_wanted = false;
    // The version picked in the list ("" for the offer of the last check); kept after the install so that
    // Retry repeats it. Under the mutex.
    std::string install_choice;
    std::vector<UpdateOffer> choices; // what the list was made from, under the mutex
    bool cancel_wanted = false;
    bool ready_wanted = false; // the first frame is on screen: write the ready file
    bool auto_check = false;
    std::optional<bool> betas;   // "Beta versions"; empty until the app first says
    bool choice_changed = false; // `betas` was switched: the worker drops the last answer
    bool busy = false;         // a song plays, a run or a recording is on
    ui::UpdateView latest;     // the worker's, under the mutex
    std::uint64_t serial = 1;  // bumped on each change of `latest`
    // What is stored between runs, and what the daily check goes by. Only the worker changes them
    // (the constructor, before the worker starts, loads them).
    std::int64_t last_ok_s = 0;    // the last check that got an answer
    std::int64_t last_try_s = 0;   // the last attempt, an automatic or a manual one
    bool last_was_current = false;   // that answer was "up to date" for `options.current_version`
    bool last_was_available = false; // or "an update is out" (what it was is not stored)
    UpdateOffer found;             // under the mutex
    // The "What's new" card's: the version asked about and the answer not yet taken (under the
    // mutex).
    std::optional<std::string> notes_since;
    std::optional<std::vector<ui::VersionNotes>> notes;

    // ---- update_service.cpp
    std::string state_version() const;
    void publish(ui::UpdateView next);
    ui::UpdateView current();
    bool stopping();
    void save_state() const;
    void load_state();
    void run_check();
    void forget_answer();
    enum class Offer : std::uint8_t { Done, Cancelled, Failed };
    Offer attach_offer(const LatestRelease& release, const FetchProgress& wanted,
                       ui::UpdateView& next, FailureText& why, bool going_back = false);
    void work();

    // ---- update_versions.cpp
    // Reads the releases and publishes the list under Versions.
    void run_versions();
    // Forgets the list (the "Beta versions" choice changed).
    void forget_versions();

    // ---- update_notes.cpp
    // Keeps the notes of the versions the offered release brings, before it is handed over.
    void keep_notes(const std::string& feed);
    // Finds the notes since `last_run` and leaves them in `notes`.
    void gather_notes(const std::string& last_run);

    // ---- update_install.cpp
    // Reads the helper's verdict on the last update, when one ended badly: the words for the page.
    FailureText last_update_failure() const;
    void write_ready() const;
    // Downloads, checks and hands over the offered release; every way it ends is a
    // published view.
    void run_install();

  private:
    bool begin_install(UpdateOffer& offered, ui::UpdateView& base, ui::UpdateView& view);
    // The Mac's: the same download, then the steps of update_install_mac.cpp.
    void run_install_mac();
    bool check_mac_zip(const UpdateOffer& offer, const std::string& zip, const std::string& signature,
                       ui::UpdateView& view, FailureText& why);
    bool prepare_mac_bundle(const UpdateOffer& offer, ui::UpdateView& view, std::filesystem::path& staged,
                            FailureText& why);
    bool start_mac_relaunch(const UpdateOffer& offer, ui::UpdateView& view,
                            const std::filesystem::path& staged, FailureText& why);
    // True when the player cancelled or the service is quitting.
    bool stop_requested();
    void fail_install(const ui::UpdateView& base, FailureText why);
    bool fetch_release(const UpdateOffer& offer, ui::UpdateView& view, std::string& tarball,
                       std::string& signature, bool& cancelled, FailureText& why);
    bool leave_release(const UpdateOffer& offer, const std::string& tarball,
                       const std::string& signature, FailureText& why);
    bool wait_until_idle(ui::UpdateView& view);
    bool hand_over(const UpdateOffer& offer, ui::UpdateView& view);
};

} // namespace etude::app
