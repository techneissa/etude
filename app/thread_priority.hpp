// SPDX-License-Identifier: GPL-3.0-or-later
// Real-time thread scheduling on Linux (SCHED_FIFO where allowed by LimitRTPRIO or CAP_SYS_NICE).
// No-op on other platforms (macOS sets its own time-constraint policy where needed). No SDL.
#pragma once

#include <cstdint>

namespace etude::app {

enum class ThreadPriority : std::uint8_t {
    Normal,
    // Audio playback and capture callbacks: wait-free and bounded, highest app real-time tier.
    RealtimeAudio,
    // MIDI sender and MIDI input threads: below audio callbacks, above all normal threads.
    RealtimeMidi,
};

// Requests SCHED_FIFO on Linux for the calling thread. Leaves the thread alone if it is already
// running under a real-time policy at or above the target priority. Logs once via log_printf if
// the kernel refuses, and returns true when the thread is running real-time.
bool set_current_thread_priority(ThreadPriority priority);

// Wait-free variant for library-owned audio and MIDI callbacks: runs once per thread without
// locking, allocating or logging, and records any refusal for flush_thread_priority_log().
void ensure_realtime_callback_priority(ThreadPriority priority) noexcept;

// Logs a refusal recorded by ensure_realtime_callback_priority() once, from a non-real-time thread.
void flush_thread_priority_log();

// Raises the calling thread while opening a library thread that inherits scheduling policy (such
// as libremidi's ALSA input thread), then restores the previous policy on scope exit.
class ScopedThreadPriority {
  public:
    explicit ScopedThreadPriority(ThreadPriority priority);
    ~ScopedThreadPriority();
    ScopedThreadPriority(const ScopedThreadPriority&) = delete;
    ScopedThreadPriority& operator=(const ScopedThreadPriority&) = delete;

  private:
#if defined(__linux__)
    bool restore_ = false;
    int prev_policy_ = 0;
    int prev_priority_ = 0;
#endif
};

} // namespace etude::app
