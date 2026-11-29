// SPDX-License-Identifier: GPL-3.0-or-later
#include "mic_reopen.hpp"

#include <vector>

#include <doctest/doctest.h>

TEST_CASE("a microphone unplugged and plugged back in is reopened once each time") {
    using etude::app::MicDevice;
    std::vector<MicDevice> devices{{1, "Built-in"}, {2, "USB"}};
    const auto list = [&]() -> const std::vector<MicDevice>& { return devices; };
    etude::app::MicReopen mic;
    const auto after_event = [&] {
        mic.devices_changed();
        return mic.due("USB", list);
    };

    CHECK(mic.due("USB", list));
    CHECK(etude::app::pick_mic(devices, "USB", "Built-in") == 2);
    mic.opened("USB", devices, "USB");
    CHECK_FALSE(after_event()); // the list is the same

    devices = {{1, "Built-in"}};
    CHECK(after_event());
    CHECK(etude::app::pick_mic(devices, "USB", "Built-in") == 0);
    mic.opened("USB", devices, "Built-in");
    CHECK_FALSE(mic.due("USB", list));
    CHECK_FALSE(after_event());

    devices = {{1, "Built-in"}, {3, "USB"}}; // back, with a new id
    CHECK(after_event());
    mic.opened("USB", devices, "USB");
    CHECK_FALSE(after_event());

    // No microphone at all: tried again only on a device event.
    devices.clear();
    CHECK(after_event());
    CHECK_FALSE(etude::app::pick_mic(devices, "USB", "Built-in"));
    mic.failed("USB");
    CHECK_FALSE(mic.due("USB", list));
    devices = {{4, "USB"}};
    CHECK(after_event());
    // A default that is dead or was never there gives way to a listed microphone.
    CHECK(etude::app::pick_mic(devices, "", "Built-in") == 4);
}
