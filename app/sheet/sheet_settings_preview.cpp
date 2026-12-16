// SPDX-License-Identifier: GPL-3.0-or-later
#include "sheet_settings_preview.hpp"

#include "../gfx.hpp"
#include "../ui/icon_audit.hpp"
#include "../ui/kit_core.hpp"
#include "../ui/sections_port.hpp"
#include "../ui/song_port.hpp"
#include "sheet_view.hpp"

#include "etude/key_signature.hpp"
#include "etude/musicxml.hpp"
#include "etude/screen_layout.hpp"
#include "etude/sheet_view.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace etude::app {

namespace {

// An open song's preview plays this many bars from where the song stands; the example plays whole.
constexpr std::size_t kLoopBars = 4;
// A preview shorter than this on the screen (a large UI scale) draws everything smaller, the note
// names with the music: at their own size they would leave the staves no room.
constexpr float kFullSizeCardMm = 50.0f;
// The last notes stay played this long before the loop starts again.
constexpr double kLoopHoldS = 1.0;
// The old picture fades out over this long once the new engraving is in.
constexpr double kFadeS = 0.2;
// The old picture stays up this long, at most, while its replacement is made; a slower engraving
// goes on showing live pictures of the old one.
constexpr std::int64_t kFreezeMaxNs = 500'000'000;

// The loop's start and end in song seconds: kLoopBars whole bars from the bar of the first note at
// or after `at_s`, moved back where the song ends sooner.
void loop_span(const Song& song, double at_s, double& from_s, double& to_s) {
    from_s = 0.0;
    to_s = std::max(1.0, song.duration_s);
    const std::vector<Measure>& bars = song.measures;
    if (bars.empty()) {
        return;
    }
    const auto note = std::find_if(song.notes.begin(), song.notes.end(), [&](const Note& n) {
        return !n.drum && !n.accompaniment && n.start_s + n.duration_s > at_s;
    });
    const double start = note != song.notes.end() ? std::max(at_s, note->start_s) : at_s;
    const auto after = std::upper_bound(bars.begin(), bars.end(), start + 1e-6,
                                        [](double t, const Measure& m) { return t < m.start_s; });
    std::size_t first =
        after == bars.begin() ? 0 : static_cast<std::size_t>(after - bars.begin()) - 1;
    first = std::min(first, bars.size() - std::min(bars.size(), kLoopBars));
    from_s = bars[first].start_s;
    if (first + kLoopBars < bars.size()) {
        to_s = bars[first + kLoopBars].start_s;
    }
    to_s = std::max(to_s, from_s + 1.0);
}

// A short six-bar grand-staff example shown when no song is open (or the open song has no sheet
// music): chords and single notes, an accidental, fingering numbers, lyrics, dynamics (mf,
// crescendo hairpin, f, p), pedal marks and sections ("Intro", "Theme", "Ending"), so every
// setting on the Sheet Music page shows its effect at once.
constexpr std::string_view kExampleMusicXml = R"(<?xml version="1.0" encoding="UTF-8"?>
<score-partwise version="3.1">
  <part-list>
    <score-part id="P1"><part-name print-object="no">Piano</part-name></score-part>
  </part-list>
  <part id="P1">
    <measure number="1">
      <attributes>
        <divisions>2</divisions>
        <key><fifths>0</fifths></key>
        <time><beats>4</beats><beat-type>4</beat-type></time>
        <staves>2</staves>
        <clef number="1"><sign>G</sign><line>2</line></clef>
        <clef number="2"><sign>F</sign><line>4</line></clef>
      </attributes>
      <direction><sound tempo="120"/></direction>
      <direction placement="below">
        <direction-type><dynamics><mf/></dynamics></direction-type>
        <staff>1</staff>
      </direction>
      <note>
        <pitch><step>C</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
        <notations><technical><fingering>1</fingering></technical></notations>
        <lyric number="1"><syllabic>single</syllabic><text>Play</text></lyric>
      </note>
      <note>
        <chord/>
        <pitch><step>E</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
        <notations><technical><fingering>3</fingering></technical></notations>
      </note>
      <note>
        <chord/>
        <pitch><step>G</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
        <notations><technical><fingering>5</fingering></technical></notations>
      </note>
      <note>
        <pitch><step>A</step><octave>4</octave></pitch>
        <duration>2</duration><voice>1</voice><type>quarter</type><staff>1</staff>
        <notations><technical><fingering>4</fingering></technical></notations>
        <lyric number="1"><syllabic>begin</syllabic><text>soft</text></lyric>
      </note>
      <note>
        <pitch><step>G</step><octave>4</octave></pitch>
        <duration>2</duration><voice>1</voice><type>quarter</type><staff>1</staff>
        <notations><technical><fingering>3</fingering></technical></notations>
        <lyric number="1"><syllabic>end</syllabic><text>ly</text></lyric>
      </note>
      <backup><duration>8</duration></backup>
      <direction placement="below">
        <direction-type><pedal type="start" line="yes"/></direction-type>
        <staff>2</staff>
      </direction>
      <note>
        <pitch><step>C</step><octave>3</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
        <notations><technical><fingering>5</fingering></technical></notations>
      </note>
      <note>
        <pitch><step>G</step><octave>3</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
        <notations><technical><fingering>1</fingering></technical></notations>
      </note>
    </measure>
    <measure number="2">
      <direction placement="below">
        <direction-type><wedge type="crescendo"/></direction-type>
        <staff>1</staff>
      </direction>
      <note>
        <pitch><step>F</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
        <lyric number="1"><syllabic>single</syllabic><text>now,</text></lyric>
      </note>
      <note>
        <chord/>
        <pitch><step>A</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <chord/>
        <pitch><step>C</step><octave>5</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <pitch><step>F</step><alter>1</alter><octave>4</octave></pitch>
        <duration>2</duration><voice>1</voice><type>quarter</type><accidental>sharp</accidental><staff>1</staff>
        <notations><technical><fingering>2</fingering></technical></notations>
      </note>
      <note>
        <pitch><step>G</step><octave>4</octave></pitch>
        <duration>2</duration><voice>1</voice><type>quarter</type><staff>1</staff>
        <notations><technical><fingering>3</fingering></technical></notations>
      </note>
      <direction placement="below">
        <direction-type><wedge type="stop"/></direction-type>
        <staff>1</staff>
      </direction>
      <backup><duration>8</duration></backup>
      <note>
        <pitch><step>F</step><octave>3</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
      </note>
      <note>
        <pitch><step>D</step><octave>3</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
      </note>
      <direction placement="below">
        <direction-type><pedal type="stop" line="yes"/></direction-type>
        <staff>2</staff>
      </direction>
    </measure>
    <measure number="3">
      <direction placement="below">
        <direction-type><dynamics><f/></dynamics></direction-type>
        <staff>1</staff>
      </direction>
      <note>
        <pitch><step>G</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
        <notations><technical><fingering>1</fingering></technical></notations>
      </note>
      <note>
        <chord/>
        <pitch><step>B</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <chord/>
        <pitch><step>D</step><octave>5</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <pitch><step>E</step><octave>5</octave></pitch>
        <duration>2</duration><voice>1</voice><type>quarter</type><staff>1</staff>
      </note>
      <note>
        <pitch><step>D</step><octave>5</octave></pitch>
        <duration>2</duration><voice>1</voice><type>quarter</type><staff>1</staff>
      </note>
      <backup><duration>8</duration></backup>
      <direction placement="below">
        <direction-type><pedal type="start" line="yes"/></direction-type>
        <staff>2</staff>
      </direction>
      <note>
        <pitch><step>G</step><octave>2</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
      </note>
      <note>
        <pitch><step>B</step><octave>2</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
      </note>
    </measure>
    <measure number="4">
      <note>
        <pitch><step>C</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <chord/>
        <pitch><step>E</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <chord/>
        <pitch><step>G</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <pitch><step>B</step><octave>4</octave></pitch>
        <duration>2</duration><voice>1</voice><type>quarter</type><staff>1</staff>
      </note>
      <note>
        <pitch><step>A</step><octave>4</octave></pitch>
        <duration>2</duration><voice>1</voice><type>quarter</type><staff>1</staff>
      </note>
      <backup><duration>8</duration></backup>
      <note>
        <pitch><step>C</step><octave>3</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
      </note>
      <note>
        <pitch><step>E</step><octave>3</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
      </note>
      <direction placement="below">
        <direction-type><pedal type="stop" line="yes"/></direction-type>
        <staff>2</staff>
      </direction>
    </measure>
    <measure number="5">
      <direction placement="below">
        <direction-type><dynamics><p/></dynamics></direction-type>
        <staff>1</staff>
      </direction>
      <note>
        <pitch><step>A</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <chord/>
        <pitch><step>C</step><octave>5</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <chord/>
        <pitch><step>E</step><octave>5</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <pitch><step>F</step><octave>4</octave></pitch>
        <duration>2</duration><voice>1</voice><type>quarter</type><staff>1</staff>
      </note>
      <note>
        <pitch><step>E</step><octave>4</octave></pitch>
        <duration>2</duration><voice>1</voice><type>quarter</type><staff>1</staff>
      </note>
      <backup><duration>8</duration></backup>
      <note>
        <pitch><step>A</step><octave>2</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
      </note>
      <note>
        <pitch><step>F</step><octave>3</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
      </note>
    </measure>
    <measure number="6">
      <note>
        <pitch><step>G</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <chord/>
        <pitch><step>B</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <chord/>
        <pitch><step>D</step><octave>5</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <pitch><step>C</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <chord/>
        <pitch><step>E</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <note>
        <chord/>
        <pitch><step>G</step><octave>4</octave></pitch>
        <duration>4</duration><voice>1</voice><type>half</type><staff>1</staff>
      </note>
      <backup><duration>8</duration></backup>
      <note>
        <pitch><step>G</step><octave>2</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
      </note>
      <note>
        <pitch><step>C</step><octave>3</octave></pitch>
        <duration>4</duration><voice>2</voice><type>half</type><staff>2</staff>
      </note>
    </measure>
  </part>
</score-partwise>
)";

void build_example(std::shared_ptr<const LoadedSong>& song_out, SongSections& sections_out) {
    auto loaded = std::make_shared<LoadedSong>();
    loaded->title = "Example";
    loaded->format = SongFileFormat::Xml;
    loaded->sheet_xml = std::string(kExampleMusicXml);
    ScoreLoadResult parsed = load_musicxml(
        reinterpret_cast<const std::uint8_t*>(kExampleMusicXml.data()), kExampleMusicXml.size());
    if (parsed.ok) {
        loaded->song = std::move(parsed.song);
    }
    song_out = std::move(loaded);

    constexpr double kBeatS = 0.5; // 120 BPM
    sections_out = SongSections{};
    const auto add_section = [&](const char* name, int first_bar, int last_bar) {
        Section sec;
        sec.id = sections_out.next_id++;
        sec.name = name;
        sec.custom_name = true;
        sec.start_s = static_cast<double>(first_bar - 1) * 4.0 * kBeatS;
        sec.end_s = static_cast<double>(last_bar) * 4.0 * kBeatS;
        sec.snapped_to_bars = true;
        sec.first_measure = first_bar;
        sec.last_measure = last_bar;
        sections_out.sections.push_back(std::move(sec));
    };
    add_section("Intro", 1, 2);
    add_section("Theme", 3, 4);
    add_section("Ending", 5, 6);
}

} // namespace

SheetSettingsPreview::SheetSettingsPreview(SDL_Renderer* renderer) : renderer_(renderer) {}

SheetSettingsPreview::~SheetSettingsPreview() {
    if (target_ != nullptr) {
        gfx::destroy_texture(target_);
    }
    if (held_ != nullptr) {
        gfx::destroy_texture(held_);
    }
}

void SheetSettingsPreview::drop_renderer() {
    if (target_ != nullptr) {
        gfx::destroy_texture(target_);
        target_ = nullptr;
    }
    if (held_ != nullptr) {
        gfx::destroy_texture(held_);
        held_ = nullptr;
    }
    have_frame_ = false;
    fading_ = false;
    target_w_ = 0;
    target_h_ = 0;
    if (view_) {
        view_->drop_renderer();
    }
}

void SheetSettingsPreview::adopt_renderer(SDL_Renderer* renderer) {
    renderer_ = renderer;
    if (view_) {
        view_->adopt_renderer(renderer);
    }
}

bool SheetSettingsPreview::make_held(int w_px, int h_px) {
    if (held_ != nullptr && (held_w_ != w_px || held_h_ != h_px)) {
        gfx::destroy_texture(held_);
        held_ = nullptr;
    }
    if (held_ == nullptr) {
        held_ = gfx::create_texture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET,
                                    w_px, h_px);
        if (held_ != nullptr) {
            gfx::set_texture_blend(held_, SDL_BLENDMODE_BLEND);
        }
        held_w_ = w_px;
        held_h_ = h_px;
    }
    return held_ != nullptr;
}

void SheetSettingsPreview::ensure_example() {
    if (!example_song_) {
        build_example(example_song_, example_sections_);
    }
}

bool SheetSettingsPreview::behind() const {
    return drawn_ && view_ && view_->preview_pending();
}

void SheetSettingsPreview::draw(ui::Kit& k, const LookSettings& look, float width, float height) {
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy({width, height});
    if (!ImGui::IsItemVisible() || width < 1.0f || height < 1.0f) {
        return;
    }
    ui::audit::live(pos, {pos.x + width, pos.y + height});
    drawn_ = true;

    if (!view_) {
        view_ = std::make_unique<SheetView>(renderer_);
    }
    // If the open song failed to engrave in this preview, fall back to the built-in example.
    bool use_open = k.open_song != nullptr && *k.open_song != nullptr && !k.sheet.refused() &&
                    k.open_song_serial != refused_open_serial_;
    if (use_open && !using_example_ && k.open_song_serial == open_serial_) {
        const SheetOffer off = view_->offer();
        if (off.known && !off.offered) {
            refused_open_serial_ = k.open_song_serial;
            use_open = false;
        }
    }
    std::shared_ptr<const LoadedSong> chosen;
    int transpose = 0;
    if (use_open) {
        chosen = *k.open_song;
        if (k.song != nullptr) {
            transpose = k.song->view().transpose;
        }
        if (using_example_ || open_serial_ != k.open_song_serial || preview_serial_ == 0) {
            using_example_ = false;
            open_serial_ = k.open_song_serial;
            view_->set_song(chosen, ++preview_serial_);
        }
    } else {
        ensure_example();
        chosen = example_song_;
        if (!using_example_ || preview_serial_ == 0) {
            using_example_ = true;
            open_serial_ = 0;
            view_->set_song(chosen, ++preview_serial_);
        }
    }

    if (loop_began_ns_ == 0 || loop_serial_ != preview_serial_) {
        if (use_open) {
            const double at_s = k.song != nullptr ? k.song->view().position_s : 0.0;
            loop_span(chosen->song, at_s, loop_from_s_, loop_to_s_);
        } else {
            loop_from_s_ = 0.0;
            loop_to_s_ = chosen->song.duration_s;
        }
        loop_began_ns_ = k.now_ns;
        loop_serial_ = preview_serial_;
    }
    const double length_s = loop_to_s_ - loop_from_s_;
    const double elapsed_s = static_cast<double>(k.now_ns - loop_began_ns_) * 1e-9;
    // Held just short of the end, so the cursor does not jump to the bar after the loop.
    const double position_s =
        loop_from_s_ + std::min(std::fmod(elapsed_s, length_s + kLoopHoldS), length_s - 0.001);

    const int w_px = std::max(16, static_cast<int>(std::lround(width * k.fb_scale)));
    const int h_px = std::max(16, static_cast<int>(std::lround(height * k.fb_scale)));
    const float ppmm = std::min(k.px_per_mm > 0.0f ? k.px_per_mm : kDefaultPxPerMm,
                                static_cast<float>(h_px) / kFullSizeCardMm);
    const LookSettings settled = with_spelling_for_key(
        look, key_spells_flats(key_at_seconds(chosen->song.keys, position_s), transpose));
    view_->set_helps(settled, ppmm);
    if (use_open && k.sections != nullptr) {
        view_->set_sections(k.sections->view().data, k.sections->view().revision);
    } else {
        view_->set_sections(example_sections_, 1);
    }

    if (target_ == nullptr || w_px != target_w_ || h_px != target_h_) {
        if (target_ != nullptr) {
            gfx::destroy_texture(target_);
        }
        target_ = gfx::create_texture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET,
                                      w_px, h_px);
        target_w_ = w_px;
        target_h_ = h_px;
        have_frame_ = false; // a new size starts from a blank picture: nothing to hold or fade
        fading_ = false;
    }
    if (target_ == nullptr) {
        return;
    }

    const SheetPlan plan = plan_sheet(
        {0.0f, 0.0f, static_cast<float>(w_px), static_cast<float>(h_px)}, ViewMode::Sheet, true,
        view_->two_staves(), ppmm, 0.0f, view_->name_room(ppmm), true, look.sheet_size);
    view_->update_preview(plan, position_s, k.now_ns, look.reduced_effects);

    const bool swapped = view_->engraving_swaps() != swaps_seen_;
    swaps_seen_ = view_->engraving_swaps();
    if (!view_->preview_replacing()) {
        replacing_since_ns_ = 0;
    } else if (replacing_since_ns_ == 0) {
        replacing_since_ns_ = k.now_ns;
    }
    // While a new engraving is made the old picture stays as it was, so a change shows once.
    const bool frozen = have_frame_ && !swapped && replacing_since_ns_ != 0 &&
                        k.now_ns - replacing_since_ns_ < kFreezeMaxNs;
    if (!frozen) {
        SDL_Texture* previous = gfx::target(renderer_);
        if (swapped && have_frame_ && make_held(w_px, h_px)) {
            // The picture on screen now is what fades out.
            gfx::set_target(renderer_, held_);
            gfx::draw_texture(renderer_, target_, nullptr, nullptr);
            fading_ = !look.reduced_effects;
            fade_began_ns_ = k.now_ns;
        }
        gfx::set_target(renderer_, target_);
        const SDL_FColor paper = view_->paper();
        const auto byte = [](float v) {
            return static_cast<std::uint8_t>(std::lround(v * 255.0f));
        };
        gfx::clear(renderer_, byte(paper.r), byte(paper.g), byte(paper.b), 255);
        view_->draw(plan);
        if (fading_) {
            const double t = static_cast<double>(k.now_ns - fade_began_ns_) * 1e-9 / kFadeS;
            if (t >= 1.0 || t < 0.0) {
                fading_ = false;
            } else {
                gfx::set_texture_alpha(held_, static_cast<std::uint8_t>(std::lround((1.0 - t) * 255.0)));
                gfx::draw_texture(renderer_, held_, nullptr, nullptr);
            }
        }
        gfx::set_target(renderer_, previous);
        have_frame_ = true;
    }

    // The paper alone, with no frame round it.
    const ImTextureRef tex(
        static_cast<ImTextureID>(reinterpret_cast<std::intptr_t>(target_)));
    ImGui::GetWindowDrawList()->AddImage(tex, pos, {pos.x + width, pos.y + height});
}

} // namespace etude::app
