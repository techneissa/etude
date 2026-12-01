// SPDX-License-Identifier: GPL-3.0-or-later
#include "thread_priority.hpp"

#if defined(__linux__)
#include "log_ring.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <pthread.h>
#include <sched.h>
#include <sys/resource.h>
#endif

namespace etude::app {

namespace {

#if defined(__linux__)

// Audio callbacks run above MIDI (45 > 40); both sit below kernel threaded IRQ defaults (50) and
// LimitRTPRIO=60, and above all normal (SCHED_OTHER) threads.
constexpr int kRealtimeAudioPriority = 45;
constexpr int kRealtimeMidiPriority = 40;

std::atomic<bool> g_refusal_logged{false};
std::atomic<int> g_pending_refusal{0};

int target_priority(ThreadPriority priority) noexcept {
    const int lo = ::sched_get_priority_min(SCHED_FIFO);
    const int hi = ::sched_get_priority_max(SCHED_FIFO);
    if (lo < 0 || hi < lo) {
        return 0;
    }
    int want =
        priority == ThreadPriority::RealtimeAudio ? kRealtimeAudioPriority : kRealtimeMidiPriority;
    rlimit lim{};
    if (::getrlimit(RLIMIT_RTPRIO, &lim) == 0 && lim.rlim_cur > 0 &&
        lim.rlim_cur != RLIM_INFINITY) {
        const int cap = static_cast<int>(std::min<rlim_t>(lim.rlim_cur, static_cast<rlim_t>(hi)));
        want = std::min<int>(want, cap);
    }
    return std::clamp(want, lo, hi);
}

int try_set_fifo(ThreadPriority priority) noexcept {
    if (priority == ThreadPriority::Normal) {
        return 0;
    }
    const int want = target_priority(priority);
    if (want <= 0) {
        return EINVAL;
    }
    int cur_policy = 0;
    sched_param cur_param{};
    if (::pthread_getschedparam(::pthread_self(), &cur_policy, &cur_param) == 0 &&
        (cur_policy == SCHED_FIFO || cur_policy == SCHED_RR) && cur_param.sched_priority >= want) {
        return 0;
    }
    sched_param param{};
    param.sched_priority = want;
    return ::pthread_setschedparam(::pthread_self(), SCHED_FIFO, &param);
}

void log_refusal_once(int err) {
    if (!g_refusal_logged.exchange(true, std::memory_order_acq_rel)) {
        log_printf("real-time thread priority (SCHED_FIFO) refused (%s, errno %d); running at "
                   "normal priority\n",
                   err == EPERM ? "no CAP_SYS_NICE or LimitRTPRIO" : "scheduler rejected", err);
    }
}

#endif

} // namespace

bool set_current_thread_priority(ThreadPriority priority) {
#if defined(__linux__)
    if (priority == ThreadPriority::Normal) {
        return false;
    }
    const int err = try_set_fifo(priority);
    if (err != 0) {
        log_refusal_once(err);
        return false;
    }
    return true;
#else
    (void)priority;
    return false;
#endif
}

void ensure_realtime_callback_priority(ThreadPriority priority) noexcept {
#if defined(__linux__)
    if (priority == ThreadPriority::Normal) {
        return;
    }
    thread_local bool attempted = false;
    if (attempted) {
        return;
    }
    attempted = true;
    const int err = try_set_fifo(priority);
    if (err != 0) {
        int expected = 0;
        g_pending_refusal.compare_exchange_strong(expected, err, std::memory_order_release,
                                                  std::memory_order_relaxed);
    }
#else
    (void)priority;
#endif
}

void flush_thread_priority_log() {
#if defined(__linux__)
    const int err = g_pending_refusal.exchange(0, std::memory_order_acquire);
    if (err != 0) {
        log_refusal_once(err);
    }
#endif
}

ScopedThreadPriority::ScopedThreadPriority(ThreadPriority priority) {
#if defined(__linux__)
    if (priority == ThreadPriority::Normal) {
        return;
    }
    const int want = target_priority(priority);
    if (want <= 0) {
        return;
    }
    int cur_policy = 0;
    sched_param cur_param{};
    if (::pthread_getschedparam(::pthread_self(), &cur_policy, &cur_param) != 0) {
        return;
    }
    if ((cur_policy == SCHED_FIFO || cur_policy == SCHED_RR) && cur_param.sched_priority >= want) {
        return;
    }
    prev_policy_ = cur_policy;
    prev_priority_ = cur_param.sched_priority;
    if (set_current_thread_priority(priority)) {
        restore_ = true;
    }
#else
    (void)priority;
#endif
}

ScopedThreadPriority::~ScopedThreadPriority() {
#if defined(__linux__)
    if (restore_) {
        sched_param param{};
        param.sched_priority = prev_priority_;
        (void)::pthread_setschedparam(::pthread_self(), prev_policy_, &param);
    }
#endif
}

} // namespace etude::app
