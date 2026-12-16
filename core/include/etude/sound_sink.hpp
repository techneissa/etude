// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "etude/midi_event.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace etude {

struct KeyboardProfile;

// Where the notes the player plays without a piano go to be heard. A MIDI output to the piano
// implements it today; the built-in piano sound will implement it later. All calls come from the
// frame thread. Implementations never throw.
class SoundSink {
  public:
    virtual ~SoundSink() = default;

    // `channel` 0..15, `note` and `velocity` 0..127 (velocity 1..127 for note_on).
    virtual void note_on(int channel, int note, int velocity) = 0;
    // note_on for a press made at `time_ns` (MidiEvent::time_ns), for a sink that measures how long
    // the press takes to sound.
    virtual void note_on_at(int channel, int note, int velocity, std::int64_t time_ns) {
        (void)time_ns;
        note_on(channel, note, velocity);
    }
    virtual void note_off(int channel, int note) = 0;
    virtual void sustain(int channel, bool down) = 0;
    // Silences everything now: every note this sink started, and the pedal. Safe to call when
    // nothing sounds. Called on lost focus and on quit.
    virtual void all_off() = 0;
};

// The default: plays nothing.
class SilentSoundSink final : public SoundSink {
  public:
    void note_on(int, int, int) override {}
    void note_off(int, int) override {}
    void sustain(int, bool) override {}
    void all_off() override {}
};

// Passes one event to `sink` when it is the player's own virtual press: a NoteOn, a NoteOff, or the
// sustain pedal. Events from a MIDI keyboard (the piano already sounds those), synthetic resync
// events, and other controllers are not forwarded. Returns true when something was sent.
bool forward_to_sink(SoundSink& sink, const MidiEvent& ev);

// An open MIDI input as `is_piano_output` needs it: its name and the profile the app matched for it
// by USB id or name (nullptr: unknown keyboard). `name` must outlive the call.
struct OpenInput {
    std::string_view name;
    const KeyboardProfile* profile = nullptr;
};

// Whether a MIDI output port is the piano the player plays on, so virtual notes can be sent to it:
// its name names a built-in keyboard profile that makes its own sound (`find_profile`; a
// controller's port never counts), or, when it names no profile, equals, ignoring case, the name
// of an open MIDI input (the other half of the same device, which is how a piano shows up on
// CoreMIDI and ALSA) whose matched profile makes sound or is unknown. Software ports (names
// starting with "etude", "Midi Through", the app's own virtual ports) never match, and an empty
// name does not.
bool is_piano_output(std::string_view output_name, std::span<const OpenInput> open_inputs);

} // namespace etude
