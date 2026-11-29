// SPDX-License-Identifier: GPL-3.0-or-later
// A time limit on quitting. Quit waits for threads that may be inside a read or a write on storage
// that stopped answering, and no such wait can end them. When this object still stands
// kQuitTimeLimit after arm(), the process ends where it is: the app's files are written so that
// they may be cut off at any point, and a quit that hangs would otherwise end as a crash (the Pi's
// watchdog). No SDL.
#pragma once

#include "crash_thread.hpp"
#include "log_ring.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>

namespace etude::app {

// Long enough that a normal quit on a slow SD card should not be cut (not measured), and well under
// the Pi unit's WatchdogSec=60.
inline constexpr std::chrono::seconds kQuitTimeLimit{30};

class QuitDeadline {
  public:
    // What runs, on the deadline's own thread, when the time is up.
    using Expired = std::function<void(int exit_code)>;
    // Waits on `wake` until `stopped` holds or the time is up; false when the time ran out.
    using Wait =
        std::function<bool(std::condition_variable& wake, std::unique_lock<std::mutex>& lock,
                           const std::function<bool()>& stopped)>;

    static void end_process(int exit_code) {
        log_printf("etude: quitting took too long (storage not answering?): ending now\n");
        std::_Exit(exit_code);
    }

    static bool wait_for_limit(std::condition_variable& wake, std::unique_lock<std::mutex>& lock,
                               const std::function<bool()>& stopped) {
        return wake.wait_for(lock, kQuitTimeLimit, stopped);
    }

    // A test gives its own `wait`, so it needs no clock.
    explicit QuitDeadline(Expired expired = end_process, Wait wait = wait_for_limit)
        : expired_(std::move(expired)), wait_(std::move(wait)) {}
    ~QuitDeadline() { disarm(); }
    QuitDeadline(const QuitDeadline&) = delete;
    QuitDeadline& operator=(const QuitDeadline&) = delete;

    // Starts the time, from now. `exit_code`: what the process would have returned.
    void arm(int exit_code) {
        disarm();
        armed_ = true;
        thread_ = spawn_thread([this, exit_code] {
            std::unique_lock<std::mutex> lock(mutex_);
            if (!wait_(wake_, lock, [this] { return !armed_; })) {
                expired_(exit_code);
            }
        });
    }

    // Stops the time: the quit is done, or it now waits for the player.
    void disarm() {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            armed_ = false;
        }
        wake_.notify_all();
        if (thread_.joinable()) {
            thread_.join();
        }
    }

  private:
    const Expired expired_;
    const Wait wait_;
    std::mutex mutex_;
    std::condition_variable wake_;
    bool armed_ = false; // under mutex_ while the thread runs
    std::thread thread_;
};

} // namespace etude::app
