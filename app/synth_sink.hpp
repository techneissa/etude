// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "etude/song_schedule.hpp"

#include <cstdint>

namespace etude::app {

// Where notes played without a MIDI keyboard (taps, the computer keyboard) go to make a sound.
// Called from the main thread only. Every call returns at once: it queues a small command for the
// audio thread and never waits for it.
class SynthSink {
  public:
    virtual ~SynthSink() = default;

    // note: MIDI note number 0 to 127. velocity: 1 to 127 (0 means note_off).
    virtual void note_on(int note, int velocity) = 0;
    // note_on with the time the press happened (steady clock ns, as midi_clock_ns), for latency.
    virtual void note_on_at(int note, int velocity, std::int64_t event_ns) {
        (void)event_ns;
        note_on(note, velocity);
    }
    virtual void note_off(int note) = 0;
    // The sustain pedal: while down, released notes keep sounding until it comes up.
    virtual void sustain(bool down) = 0;
    // Silences everything within a few milliseconds and lifts the pedal (focus loss, quit).
    virtual void all_notes_off() = 0;
    // The song's sound (etude/song_schedule.hpp): a message to start at its due time, a cancel
    // of the notes not yet started, or a stop of everything the song started. The song never
    // shares notes with the player's, so these leave the player's notes alone.
    virtual void song_event(const etude::SongSoundEvent& event) = 0;
};

// The piano while it cannot sound: until open(), and after close(), note starts are dropped, so
// none pile up and sound late. Releases, pedals and stops go through, so the piano comes up in the
// state the player and the song left it in.
class StartingSynthSink final : public SynthSink {
  public:
    explicit StartingSynthSink(SynthSink& piano) : piano_(piano) {}
    void open() { open_ = true; }
    void close() { open_ = false; }

    void note_on(int note, int velocity) override {
        if (open_ || velocity <= 0) {
            piano_.note_on(note, velocity);
        }
    }
    void note_on_at(int note, int velocity, std::int64_t event_ns) override {
        if (open_ || velocity <= 0) {
            piano_.note_on_at(note, velocity, event_ns);
        }
    }
    void note_off(int note) override { piano_.note_off(note); }
    void sustain(bool down) override { piano_.sustain(down); }
    void all_notes_off() override { piano_.all_notes_off(); }
    void song_event(const etude::SongSoundEvent& event) override {
        if (open_ || event.kind != etude::SongSoundEvent::Kind::Message ||
            !etude::starts_note(event.message)) {
            piano_.song_event(event);
        }
    }

  private:
    SynthSink& piano_;
    bool open_ = false;
};

} // namespace etude::app
