// SPDX-License-Identifier: GPL-3.0-or-later
// Every thread the app starts goes through `spawn_thread`, which gives it an alternate stack for the
// crash handlers before it runs its function. No SDL.
#pragma once

#include "thread_priority.hpp"

#include <thread>
#include <utility>

namespace etude::app {

// Defined in crash_handler.cpp.
void crash_thread_init();

struct ThreadOptions {
    ThreadPriority priority = ThreadPriority::Normal;
};

template <class Fn> std::thread spawn_thread(ThreadOptions options, Fn&& fn) {
    return std::thread([options, fn = std::forward<Fn>(fn)]() mutable {
        crash_thread_init();
        if (options.priority != ThreadPriority::Normal) {
            set_current_thread_priority(options.priority);
        }
        fn();
    });
}

template <class Fn> std::thread spawn_thread(Fn&& fn) {
    return spawn_thread(ThreadOptions{}, std::forward<Fn>(fn));
}

} // namespace etude::app
