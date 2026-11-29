// SPDX-License-Identifier: GPL-3.0-or-later
#include "output_retry.hpp"
#include "piano_synth.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include <doctest/doctest.h>

namespace {

// A SoundFont 2 with one preset that loops a square wave for as long as its key is held, so the
// test needs no piano samples and a stuck note never fades.
std::string looping_sf2() {
    const auto le = [](std::uint32_t value, int bytes) {
        std::string s;
        for (int i = 0; i < bytes; ++i) {
            s += static_cast<char>((value >> (8 * i)) & 0xFF);
        }
        return s;
    };
    const auto chunk = [&](const char* id, const std::string& body) {
        return id + le(static_cast<std::uint32_t>(body.size()), 4) + body;
    };
    // Bag and generator records are pairs of 16-bit numbers.
    const auto pairs = [&](std::initializer_list<std::uint32_t> values) {
        std::string s;
        for (const std::uint32_t v : values) {
            s += le(v, 2);
        }
        return s;
    };
    const auto name = [](const char* text) {
        std::string s = text;
        s.resize(20, '\0');
        return s;
    };

    constexpr std::uint32_t kPoints = 128;
    std::string samples;
    for (std::uint32_t i = 0; i < kPoints + 46; ++i) {
        samples += le(i % 64 < 32 ? 0x4000U : 0xC000U, 2);
    }
    const std::string end(12, '\0'); // library, genre and morphology of a preset header
    const std::string preset =
        name("square") + pairs({0, 0, 0}) + end + name("EOP") + pairs({0, 0, 1}) + end;
    // Generator 41 picks the instrument; 54 loops the sample; 53 picks the sample.
    const std::string instrument = name("square") + pairs({0}) + name("EOI") + pairs({1});
    const std::string sample = name("square") + le(0, 4) + le(kPoints, 4) + le(0, 4) +
                               le(kPoints, 4) + le(48000, 4) + le(60, 1) + le(0, 1) +
                               pairs({0, 1}) + std::string(46, '\0');
    const std::string tables = chunk("phdr", preset) + chunk("pbag", pairs({0, 0, 1, 0})) +
                               chunk("pmod", std::string(10, '\0')) +
                               chunk("pgen", pairs({41, 0, 0, 0})) + chunk("inst", instrument) +
                               chunk("ibag", pairs({0, 0, 2, 0})) +
                               chunk("imod", std::string(10, '\0')) +
                               chunk("igen", pairs({54, 1, 53, 0, 0, 0})) + chunk("shdr", sample);
    return chunk("RIFF", "sfbk" + chunk("LIST", "sdta" + chunk("smpl", samples)) +
                             chunk("LIST", "pdta" + tables));
}

} // namespace

TEST_CASE("a note-off dropped by a full command queue leaves no note held") {
    etude::app::PianoSynth synth;
    const std::string font = looping_sf2();
    REQUIRE(synth.load_memory(font.data(), font.size(), 48000));
    std::vector<float> out(2 * 4800);
    const auto sounding = [&] {
        synth.render(out.data(), 4800);
        return std::any_of(out.begin(), out.end(), [](float s) { return s != 0.0F; });
    };

    // The key's note-on is still queued when its note-off is dropped.
    while (synth.dropped_commands() == 0) {
        synth.note_on(60, 100);
    }
    synth.note_off(60);
    REQUIRE(synth.dropped_commands() == 2);
    synth.render(out.data(), 4800); // the voices' quick release
    CHECK_FALSE(sounding());

    synth.note_on(60, 100); // and the next press sounds
    CHECK(sounding());
}

TEST_CASE("a piano still loading drops note starts and keeps the pedal") {
    etude::app::PianoSynth synth;
    etude::app::StartingSynthSink piano(synth);
    std::vector<float> out(2 * 4800);
    const auto sounding = [&] {
        synth.render(out.data(), 4800);
        return std::any_of(out.begin(), out.end(), [](float s) { return s != 0.0F; });
    };
    etude::SongSoundEvent song_note;
    song_note.message.kind = etude::PlaybackMessage::Kind::NoteOn;
    song_note.message.data = 62;
    song_note.message.value = 100;

    // A key, a song note and the pedal, all before the samples are in.
    piano.note_on(60, 100);
    piano.song_event(song_note);
    piano.sustain(true);
    const std::string font = looping_sf2();
    REQUIRE(synth.load_memory(font.data(), font.size(), 48000));
    piano.open();
    CHECK_FALSE(sounding()); // nothing queued up to sound late

    piano.note_on(64, 100);
    piano.note_off(64);
    CHECK(sounding()); // held by the pedal pressed while loading

    piano.all_notes_off();
    synth.render(out.data(), 4800); // the voices' quick release
    piano.song_event(song_note);
    CHECK(sounding()); // the song's notes sound once the piano is ready
}

TEST_CASE("a piano output that would not open is opened when a device appears") {
    etude::app::OutputRetry output;
    std::vector<std::uint32_t> tried;
    const auto open = [&](std::uint32_t id) {
        tried.push_back(id);
        return id == 7; // the fake system: only device 7 opens
    };

    output.lost(); // no output at the start
    CHECK(output.take_notice());
    CHECK_FALSE(output.retry(false, open)); // no device event, no attempt
    CHECK(tried.empty());

    output.device_added(5);
    CHECK_FALSE(output.retry(false, open));
    output.lost();
    CHECK_FALSE(output.take_notice()); // told once

    output.device_added(7);
    CHECK(output.retry(false, open));
    CHECK(tried == std::vector<std::uint32_t>{0, 5, 0, 7}); // the default first
    output.device_added(8);                                 // open: nothing to retry
    CHECK_FALSE(output.due());
}
