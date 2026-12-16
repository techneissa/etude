// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/sound_sink.hpp"

#include "etude/keyboard.hpp"

#include <algorithm>
#include <cctype>

namespace etude {

bool forward_to_sink(SoundSink& sink, const MidiEvent& ev) {
    if (!ev.is_virtual() || ev.synthetic) {
        return false;
    }
    switch (ev.type) {
    case MidiEventType::NoteOn:
        sink.note_on_at(ev.channel, ev.data1, ev.data2, ev.time_ns);
        return true;
    case MidiEventType::NoteOff:
        sink.note_off(ev.channel, ev.data1);
        return true;
    case MidiEventType::ControlChange:
        if (ev.data1 == kCcSustain) {
            sink.sustain(ev.channel, ev.data2 >= 64);
            return true;
        }
        return false;
    case MidiEventType::Other:
        break;
    }
    return false;
}

namespace {

bool equal_ignoring_case(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) ==
                      std::tolower(static_cast<unsigned char>(y));
           });
}

bool contains_ignoring_case(std::string_view text, std::string_view part) {
    return std::search(text.begin(), text.end(), part.begin(), part.end(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) ==
                      std::tolower(static_cast<unsigned char>(y));
           }) != text.end();
}

} // namespace

bool is_piano_output(std::string_view output_name, std::span<const OpenInput> open_inputs) {
    if (output_name.empty() || output_name.starts_with("etude") ||
        contains_ignoring_case(output_name, "Midi Through")) {
        return false;
    }
    // A keyboard that makes no sound (a controller) is never the piano, by its own name or by an
    // open input of the same name whose profile (matched by USB id too) makes none.
    if (const KeyboardProfile* profile = find_profile(output_name)) {
        return profile->makes_sound;
    }
    return std::any_of(open_inputs.begin(), open_inputs.end(), [&](const OpenInput& in) {
        return equal_ignoring_case(in.name, output_name) &&
               (in.profile == nullptr || in.profile->makes_sound);
    });
}

} // namespace etude
