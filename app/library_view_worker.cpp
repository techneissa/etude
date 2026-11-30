// SPDX-License-Identifier: GPL-3.0-or-later
#include "library_view_worker.hpp"

#include "crash_thread.hpp"
#include "loop_wake.hpp"

#include <utility>

namespace etude::app {

LibraryViewWorker::LibraryViewWorker() : thread_(spawn_thread([this] { run(); })) {}

LibraryViewWorker::~LibraryViewWorker() {
    {
        std::lock_guard lock(mutex_);
        quit_ = true;
    }
    cv_.notify_all();
    thread_.join();
}

void LibraryViewWorker::request(LibraryViewJob job) {
    {
        std::lock_guard lock(mutex_);
        pending_ = std::move(job);
        has_pending_ = true;
    }
    cv_.notify_one();
}

std::unique_ptr<LibraryViewResult> LibraryViewWorker::take() {
    std::lock_guard lock(mutex_);
    return std::exchange(done_, nullptr);
}

void LibraryViewWorker::wait_idle() {
    std::unique_lock lock(mutex_);
    idle_cv_.wait(lock, [this] { return !has_pending_ && !running_; });
}

void LibraryViewWorker::run() {
    LibrarySearch search; // this thread's own
    std::unique_lock lock(mutex_);
    for (;;) {
        cv_.wait(lock, [this] { return quit_ || has_pending_; });
        if (quit_) {
            return;
        }
        LibraryViewJob job = std::move(pending_);
        pending_ = {};
        has_pending_ = false;
        running_ = true;
        lock.unlock();
        auto result =
            std::make_unique<LibraryViewResult>(compute_library_view(std::move(job), search));
        lock.lock();
        done_ = std::move(result);
        running_ = false;
        wake_loop(WakeSource::Library);
        idle_cv_.notify_all();
    }
}

} // namespace etude::app
