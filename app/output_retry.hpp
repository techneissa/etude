// SPDX-License-Identifier: GPL-3.0-or-later
// When an audio output that would not open, or went away, is tried again.
#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace etude::app {

class OutputRetry {
  public:
    // Opening this id opens the system's default output.
    static constexpr std::uint32_t kDefaultOutput = 0;

    // The output would not open, or went away.
    void lost() {
        notice_ = notice_ || !down_;
        down_ = true;
    }
    // An output device appeared. Ignored while the output is not lost.
    void device_added(std::uint32_t id) {
        if (down_) {
            added_.push_back(id);
        }
    }
    bool due() const { return !added_.empty(); }
    // One attempt for the devices that appeared: the default output, and where the system names
    // none (ALSA, for a card plugged in after the start) each new device until one opens.
    // `open(id)` says whether it opened. True when the output is back.
    template <class Open> bool retry(bool has_default, Open&& open) {
        if (!due()) {
            return false;
        }
        bool opened = open(kDefaultOutput);
        for (std::size_t i = 0; !opened && !has_default && i < added_.size(); ++i) {
            opened = open(added_[i]);
        }
        added_.clear();
        down_ = !opened;
        return opened;
    }
    // True once after each loss: the player is to be told.
    bool take_notice() { return std::exchange(notice_, false); }

  private:
    bool down_ = false;
    bool notice_ = false;
    std::vector<std::uint32_t> added_;
};

} // namespace etude::app
