// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "output_retry.hpp"
#include "piano_synth.hpp"
#include "sample_clock.hpp"
#include "synth_sink.hpp"

#include "etude/latency_stats.hpp"
#include "etude/midi_event.hpp"
#include "etude/spsc_queue.hpp"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_events.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

namespace etude::app {

struct AudioOptions {
    std::string sound_font;   // --sound-font PATH; empty searches beside the executable
    bool latency_log = false; // --audio-latency-log
    int sample_frames = 128;  // requested device buffer; falls back to 256 on underruns
};

// The built-in piano on the default audio output: an SDL3 audio stream at 48 kHz, stereo float,
// whose callback renders PianoSynth. Main thread only, apart from the callback and the thread that
// reads the samples.
//
// Until the output is open, and for good without the piano samples (etude-piano.sf2), sink()
// starts no note, so callers never need to check. An output that would not open, or went away, is
// tried again when an output device appears.
class AudioOut {
  public:
    static constexpr int kSampleRate = 48000;
    static constexpr int kFallbackFrames = 256;

    AudioOut() = default;
    ~AudioOut();
    AudioOut(const AudioOut&) = delete;
    AudioOut& operator=(const AudioOut&) = delete;

    // Starts reading the samples on their own thread and returns at once.
    void start_loading(const AudioOptions& options);
    // Opens the default output once the samples are in; before that, and after, does nothing.
    // Prints one line on stdout saying what it got (or on stderr why there is no sound).
    void open_when_loaded() {
        if (load_done_.load(std::memory_order_acquire)) {
            finish_start();
        }
    }
    // Both at once, waiting for the samples. False when there is no sound.
    bool start(const AudioOptions& options);
    // Silences, closes the device and quits SDL's audio subsystem. Safe to call twice.
    void stop();
    bool running() const { return stream_ != nullptr; }
    // True once each time the output is found to be unavailable, for a message to the player.
    bool take_failure_notice() { return retry_.take_notice(); }

    SynthSink& sink() { return gate_; }
    // The synth, or null when silent: for timed note-ons and volume.
    PianoSynth* synth() { return running() ? &synth_ : nullptr; }

    // Plays a MIDI note or pedal event, stamped with its arrival time. For --audio-latency-log
    // only: a connected piano makes its own sound.
    void play_midi(const MidiEvent& event);
    // All notes off when the window loses focus, the app goes to the background, or quits; notes
    // output devices that appear and the loss of the one in use.
    void handle_event(const SDL_Event& event);
    // Call once a frame (or every few ms). Opens an unavailable output again once a device has
    // appeared, reopens at 256 frames after repeated underruns at 128, and with --audio-latency-log
    // prints the press-to-sound summary every 5 s.
    void update(std::int64_t now_ns);
    // Prints the latency summary now (if any notes were timed) and the callback counters.
    void report(std::int64_t now_ns);

    int device_frames() const { return device_frames_; }
    // For measuring the song's timing: once recording is on, how far each callback ran from the
    // sample clock's line, in ns (positive: late). False when none are waiting.
    void record_clock_residuals(bool on) { record_residuals_.store(on, std::memory_order_relaxed); }
    bool take_clock_residual(std::int64_t& ns) { return clock_residuals_.pop(ns); }

  private:
    static void SDLCALL callback(void* userdata, SDL_AudioStream* stream, int additional_amount,
                                 int total_amount);
    void finish_start(); // waits for the loader, then opens the output
    // `device` is an SDL playback device, or OutputRetry::kDefaultOutput.
    bool open_device(int frames, std::uint32_t device = OutputRetry::kDefaultOutput);
    void close_device();
    // The output is unavailable: no new note queues up until it is back.
    void lose_output();
    void reopen_lost_output();
    int requested_frames() const;
    void print_device_line() const;
    // Estimated time from the callback writing a sample to it leaving the speaker: SDL's own
    // queue plus what the OS reports for the device. 0 parts are unknown.
    struct DeviceLatency {
        double sdl_queue_ms = 0.0;
        double os_ms = 0.0; // CoreAudio device + stream latency, safety offset and IO buffer
        double total_ms() const { return sdl_queue_ms + os_ms; }
    };
    DeviceLatency device_latency() const;

    // The loader owns synth_'s loading until it is joined; gate_ only queues commands meanwhile.
    PianoSynth synth_;
    StartingSynthSink gate_{synth_};
    OutputRetry retry_;
    std::thread loader_;
    std::atomic<bool> load_done_{false};
    AudioOptions options_;
    SDL_AudioStream* stream_ = nullptr;
    bool subsystem_ = false;
    int device_frames_ = 0;
    int device_rate_ = 0;
    bool fell_back_ = false;
    std::int64_t opened_ns_ = 0;
    std::uint64_t late_seen_ = 0;

    // Shared with the callback.
    std::atomic<std::uint64_t> callbacks_{0};
    std::atomic<std::uint64_t> late_callbacks_{0};
    std::atomic<std::int64_t> max_render_ns_{0};
    // Callback only (set before the device starts).
    std::int64_t period_ns_ = 0;
    std::int64_t late_ns_ = 0; // a gap longer than this between callbacks counts as an underrun
    std::int64_t last_callback_ns_ = 0;
    std::array<float, 2 * 1024> buffer_{};
    SampleClock clock_;
    std::int64_t frames_written_ = 0;
    SpscQueue<std::int64_t, 1024> clock_residuals_; // callback -> main
    std::atomic<bool> record_residuals_{false};

    // --audio-latency-log
    LatencyStats latency_;
    std::int64_t next_report_ns_ = 0;
};

} // namespace etude::app
