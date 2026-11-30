// SPDX-License-Identifier: GPL-3.0-or-later
// Worker thread that runs compute_library_view (sort or search) on shared, immutable per-song
// data, latest request wins. No SDL, no files: std only, so tests can run it directly.
#pragma once

#include "library_view_compute.hpp"

#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace etude::app {

class LibraryViewWorker {
  public:
    LibraryViewWorker();
    ~LibraryViewWorker();
    LibraryViewWorker(const LibraryViewWorker&) = delete;
    LibraryViewWorker& operator=(const LibraryViewWorker&) = delete;

    // Queues a pass; a queued pass not yet started is replaced. Never waits.
    void request(LibraryViewJob job);
    // Takes the latest finished pass, once; null when none finished since. Never waits.
    std::unique_ptr<LibraryViewResult> take();
    // Waits until no pass is queued or running (tests).
    void wait_idle();

  private:
    void run();

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable idle_cv_;
    LibraryViewJob pending_;
    bool has_pending_ = false;
    bool running_ = false;
    bool quit_ = false;
    std::unique_ptr<LibraryViewResult> done_;
    std::thread thread_;
};

} // namespace etude::app
