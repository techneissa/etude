// SPDX-License-Identifier: GPL-3.0-or-later
// What the "Add songs" settings page needs from the two other ways songs come in: the network
// folder (Samba on the Pi) and a USB stick; and which of the page's own views is open (those two,
// or Find Songs on the Web). A read-only view of each and a few actions; the page
// draws from the views on the frame thread and never touches a file. app/sources_controller.hpp
// binds the port to the real readers, which run on threads of their own.
#pragma once

#include "about_port.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace etude::app::ui {

enum class ShareState : std::uint8_t {
    Checking,    // not read yet
    NotSetUp,    // not shared yet, and the Pi helper can turn it on
    SettingUp,   // the Pi helper is setting up the share or making a new password
    Shared,      // Samba runs and shares the folder
    Failed,      // the last setup attempt failed (reason explains why)
    Unavailable, // not a Raspberry Pi install, or Pi setup has not installed the share helper yet
};

struct NetworkView {
    ShareState state = ShareState::Checking;
    std::string user = "etude"; // sign-in user (etude in kiosk, login user in desktop mode)
    std::string password;       // shown once when newly made; cleared when leaving the sheet
    std::string reason;         // plain failure or unavailable reason
    bool can_setup = false;     // true when the Pi's share helper is installed and reachable
};

// What happened to a song on the stick in the import that ran last.
enum class SongMark : std::uint8_t { None, Copied, Duplicate, Failed };

struct UsbSong {
    std::string name; // the path on the stick, '/' separated
    std::uint64_t size = 0;
    SongMark mark = SongMark::None;
};

// How the last import ended.
enum class ImportEnd : std::uint8_t { None, Done, Removed, Failed };

struct UsbView {
    bool present = false;  // a stick is plugged in
    bool scanning = false; // and its songs are being looked for
    std::string label;
    int songs = 0;             // found on the stick
    bool truncated = false;    // there are more than the list holds
    std::vector<UsbSong> list; // in name order
    bool importing = false;    // a copy is running
    int import_total = 0;      // songs in it
    int import_done = 0;       // handled so far
    std::string current;       // the one being copied
    ImportEnd ended = ImportEnd::None;
    int copied = 0;
    int duplicates = 0;
    int failed = 0;
};

// Which of the page's own views is open instead of the Phone row and the tiles.
enum class SourcesSheet : std::uint8_t { None, Network, Usb, Web };

class SourcesPort {
  public:
    virtual ~SourcesPort() = default;

    SongSourcesView web; // where Find Songs on the Web is: the chosen site and its scroll

    // The latest views. A reference stays valid until the next call of the same function.
    virtual const NetworkView& network() = 0;
    virtual const UsbView& usb() = 0;
    // The page was opened: look at Samba and at the stick again (on the readers' own threads).
    virtual void recheck() = 0;
    // Ask the Pi's root helper to set up the network folder, or make a new share password.
    virtual void setup_network_share() = 0;
    virtual void reset_network_password() = 0;
    // Drop a newly generated password from memory once the player leaves the Network folder sheet.
    virtual void clear_network_password() = 0;
    // Copy every song on the stick (or the one at `index` of the list) into the Inbox.
    virtual void import_all() = 0;
    virtual void import_one(std::size_t index) = 0;
    virtual void cancel_import() = 0;
    // The view that is open. It lives here so that a developer flag can start with one open.
    virtual SourcesSheet open() const = 0;
    virtual void set_open(SourcesSheet sheet) = 0;
};

// A port with nothing behind it (the bench, the settings check): no share, no stick.
class NullSourcesPort final : public SourcesPort {
  public:
    const NetworkView& network() override { return network_; }
    const UsbView& usb() override { return usb_; }
    void recheck() override {}
    void setup_network_share() override {}
    void reset_network_password() override {}
    void clear_network_password() override {}
    void import_all() override {}
    void import_one(std::size_t) override {}
    void cancel_import() override {}
    SourcesSheet open() const override { return open_; }
    void set_open(SourcesSheet sheet) override { open_ = sheet; }

  private:
    NetworkView network_{ShareState::Unavailable, "etude", {}, "Only on a Raspberry Pi", false};
    UsbView usb_;
    SourcesSheet open_ = SourcesSheet::None;
};

} // namespace etude::app::ui
