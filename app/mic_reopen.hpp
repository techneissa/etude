// SPDX-License-Identifier: GPL-3.0-or-later
// Which recording device the microphone opens, and when it is opened again. No SDL here: the ids
// are SDL's, 0 standing for the system default.
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace etude::app {

struct MicDevice {
    std::uint32_t id = 0;
    std::string name;
};

// The listed device named `name`, or null.
inline const MicDevice* find_mic(std::span<const MicDevice> devices, std::string_view name) {
    const auto it = std::find_if(devices.begin(), devices.end(),
                                 [&](const MicDevice& d) { return d.name == name; });
    return it == devices.end() ? nullptr : &*it;
}

// What to open for the `chosen` name (empty: the system default): that device while it is listed,
// else the default while its device (`default_name`) is listed, else the first one listed. The
// default can be missing or dead with a microphone there (ALSA, one plugged in after the start).
// Nothing with no device listed.
inline std::optional<std::uint32_t> pick_mic(std::span<const MicDevice> devices,
                                             std::string_view chosen,
                                             std::string_view default_name) {
    if (devices.empty()) {
        return std::nullopt;
    }
    if (const MicDevice* d = chosen.empty() ? nullptr : find_mic(devices, chosen)) {
        return d->id;
    }
    return find_mic(devices, default_name) != nullptr ? 0 : devices.front().id;
}

// Opens at once when capture is first wanted or another microphone is chosen. After that only a
// device event opens it again: after a failure, when the chosen device came or went, or when the
// one in use is gone.
class MicReopen {
  public:
    // A recording device appeared or went away.
    void devices_changed() { changed_ = true; }
    // Capture was closed on purpose: the next frame that wants it opens it.
    void closed() { state_ = State::Closed; }

    // Ask once a frame while the microphone is wanted: open it now? `list` returns the recording
    // devices and is called only after a device event.
    template <class List> bool due(std::string_view chosen, List&& list) {
        const bool changed = std::exchange(changed_, false);
        if (state_ == State::Closed || chosen != chosen_) {
            return true;
        }
        if (!changed) {
            return false;
        }
        if (state_ == State::Failed) {
            return true;
        }
        const auto& devices = list();
        const MicDevice* d = chosen_.empty() ? nullptr : find_mic(devices, chosen_);
        return (d != nullptr ? d->id : 0) != chosen_id_ || find_mic(devices, in_use_) == nullptr;
    }

    // How the open went. `devices` is the list it was picked from, `in_use` the name of the device
    // capture is on.
    void opened(std::string_view chosen, std::span<const MicDevice> devices,
                std::string_view in_use) {
        const MicDevice* d = chosen.empty() ? nullptr : find_mic(devices, chosen);
        state_ = State::Open;
        chosen_ = chosen;
        chosen_id_ = d != nullptr ? d->id : 0;
        in_use_ = in_use;
    }
    void failed(std::string_view chosen) {
        state_ = State::Failed;
        chosen_ = chosen;
    }

  private:
    enum class State { Closed, Open, Failed };
    State state_ = State::Closed;
    bool changed_ = false;
    std::string chosen_;
    std::uint32_t chosen_id_ = 0; // the chosen device's id while capture is on it, else 0
    std::string in_use_;
};

} // namespace etude::app
