// SPDX-License-Identifier: GPL-3.0-or-later
// The ear card (learn_screen.hpp, ear_layout.hpp, app/ear_session.hpp): the piano plays a note, a
// note and a second, or a chord, and the player finds it on the keys, on screen or on a keyboard of
// their own. One try per question; Hint shows the answer and Next asks the next.
#include "learn_screen.hpp"

#include "icon_audit.hpp"
#include "icons.hpp"
#include "kit_buttons.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_internal.hpp"
#include "kit_press.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "learn_draw.hpp"
#include "learn_types.hpp"
#include "note_name.hpp"
#include "tap.hpp"
#include "tokens.hpp"
#include "tokens_learn.hpp"

#include "etude/pitch.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace etude::app::ui {

namespace {

constexpr std::array<const char*, kEarModes> kModeIds{"##ear-mode-note", "##ear-mode-up",
                                                      "##ear-mode-down", "##ear-mode-chord"};
constexpr std::array<const char*, kEarModes> kModeWords{"Note", "Interval up", "Interval down",
                                                        "Chord"};
constexpr std::array<const char*, kEarModes> kModeIcons{icon::kEarNote, icon::kEarUp,
                                                        icon::kEarDown, icon::kEarChord};
constexpr std::array<const char*, kEarModes> kInfoIds{"##ear-info-note", "##ear-info-up",
                                                      "##ear-info-down", "##ear-info-chord"};
// What each mode's (i) says, over its example.
constexpr std::array<const char*, kEarModes> kModeInfo{
    "A note plays. Find it on the keys.",
    "The purple note plays first, then a higher one. Find the second note.",
    "The purple note plays first, then a lower one. Find the second note.",
    "A chord plays. Find all its notes."};
// The chord sets' words on the second stepper (core `ear_chord_qualities`).
constexpr std::array<const char*, kEarChordSets> kChordSetWords{"Maj, Min", "+ Dim, Aug", "+ 7ths"};

constexpr ImVec4 vec(RGBA c) {
    return {static_cast<float>(c.r) / 255.0f, static_cast<float>(c.g) / 255.0f,
            static_cast<float>(c.b) / 255.0f, 1.0f};
}

namespace ear_col {
// The answers' colours are the tokens of core learn_colours.hpp.
inline constexpr ImVec4 kRight = vec(kEarRightColour);
inline constexpr ImVec4 kWrong = vec(kEarWrongColour);
inline constexpr ImVec4 kMissed = vec(kEarMissedColour);
inline constexpr ImVec4 kStart = vec(kEarStartColour); // the note the question started from
inline constexpr ImVec4 kHint = vec(kEarHintColour);   // the key a hint shows
} // namespace ear_col

RGBA rgba(ImVec4 c) {
    return {static_cast<std::uint8_t>(c.x * 255.0f + 0.5f), static_cast<std::uint8_t>(c.y * 255.0f + 0.5f),
            static_cast<std::uint8_t>(c.z * 255.0f + 0.5f), 255};
}

// "C4-E5": the notes the keys cover, their octaves as the player's Middle C counts them.
void range_words(FitText& out, const EarConfig& c, const LookSettings& look) {
    const std::string low = note_name(c.low_note, false, look.octave_offset());
    const std::string top = note_name(ear_top_note(c), false, look.octave_offset());
    out.format("%s-%s", low.c_str(), top.c_str());
}

// A mode's example in its (i) bubble (defined with the keys' marks below).
void ear_example(Kit& k, ImDrawList* dl, const Box& box, int mode);

// The largest interval's words: "1-12".
void size_words(FitText& out, int max) { out.format("1-%d", max); }

} // namespace

void LearnScreen::draw_ear(Kit& k, UiModel& model, LearnPort& port, const Box& area) {
    AppSettings& app = model.app;
    if (!ear_seeded_) {
        ear_ = EarSession(static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
        ear_seeded_ = true;
    }
    if (const LearnPort::EarRecord record = port.ear_record();
        record.serial != ear_record_serial_) {
        ear_.restart(record.streak, record.best);
        ear_record_serial_ = record.serial;
    }
    EarNeeds needs;
    needs.tabs = learn_measure_tabs(k, 2);
    const float ub = learn_card_unit(area, k.u);
    for (int i = 0; i < kEarModes; ++i) {
        const std::size_t n = static_cast<std::size_t>(i);
        needs.mode[n] = chip_width(k, kModeIcons[n], kModeWords[n]) / ub;
        // With no icon and its words at a caption's size: the least a chip of the row takes.
        needs.mode_bare[n] =
            std::max(tok::kHit * ub, label_width(k.bold, tok::kCaption * ub, kModeWords[n]) +
                                         (2.0f * tok::kS1 + 2.0f * tok::kHairline) * ub) /
            ub;
    }
    // The streak's flame and number: room for two digits at the least, so the pill beside it holds
    // still until a hundred.
    char widest[16];
    std::snprintf(widest, sizeof widest, "%d", std::max(ear_.streak(), 88));
    needs.streak =
        label_width(k.bold, tok::kDisplay * ub, widest) / ub + tok::kIcon * 1.3f + tok::kS2;
    EarLayout e = ear_layout(area, k.u, needs, card_scroll_.at * k.u);
    if (e.stacked && !ear_settings_open_) {
        card_scroll_.pointer(k, e.view, e.max_scroll);
        e = ear_layout(area, k.u, needs, card_scroll_.at * k.u);
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // A press made while a mode's (i) bubble is open is the bubble's: it closes it and nothing
    // else. A key under the bubble (or Hint, Next, a mode) would else take the release, by which
    // time the bubble is gone. The (i)s themselves do not ask the tap rule, so they still switch.
    if (k.info_id != 0 && ImGui::IsMouseClicked(0)) {
        tap_cancel();
    }
    // A stacked card's Settings card covers the header: that is not the audit's.
    audit::set_quiet(e.stacked && ear_settings_open_);
    if (draw_back(k, e.back, "##learn-back")) {
        back();
    }
    label_at(k, dl, k.bold, k.s(tok::kTitle), e.title, LabelAlign::Left, col::kText, "Ear");
    dl->AddLine({area.x0, e.header.y1}, {area.x1, e.header.y1}, u32(col::kHairline),
                k.s(tok::kHairline));
    draw_tabs(k, model.look, e.tabs, e.tab_label, 2);
    audit::set_quiet(false);
    // The body is drawn in its own unit: the card grows with a larger window.
    const float window_unit = k.u;
    k.u = e.ub;
    EarConfig cfg;
    cfg.mode = app.learn_ear_mode;
    cfg.low_note = ear_c_note(app.learn_ear_octave);
    cfg.whites = e.whites;
    cfg.any_octave = app.learn_ear_any_octave;
    cfg.max_interval = app.learn_ear_max;
    cfg.chord_set = app.learn_ear_chords;
    if (ear_.configure(cfg)) {
        ear_failed_ = false;
        port.stop_sound();
        ear_sounding_ = false;
    }
    if (ear_.phase() == EarPhase::Idle && !ear_failed_) {
        if (ear_.next()) {
            ear_hear(k, port, ear_.question());
        } else {
            ear_failed_ = true;
            k.say_free(ear_.message(), true);
        }
    }
    // Presses on a keyboard of the player's own, since the last draw.
    for (int i = 0; i < ear_in_n_; ++i) {
        ear_press(k, port, ear_in_[static_cast<std::size_t>(i)], false);
    }
    ear_in_n_ = 0;
    // With the Settings card open, what it covers takes no taps and is not the audit's.
    const bool covered = e.short_form && ear_settings_open_;
    if (e.stacked) {
        ImGui::PushClipRect({e.view.x0, e.view.y0}, {e.view.x1, e.view.y1}, true);
    }
    audit::set_quiet(covered);
    ImGui::BeginDisabled(covered);
    ear_left(k, model.look, port, e);
    ear_modes(k, app, e);
    const int tapped_key = ear_keys(k, model.look, e);
    if (tapped_key >= 0) {
        ear_press(k, port, tapped_key, true);
    }
    ear_foot(k, port, e);
    if (e.has_session) {
        ear_session_panel(k, e);
    }
    ImGui::EndDisabled();
    audit::set_quiet(false);
    if (e.stacked) {
        ImGui::PopClipRect();
    }
    if (e.short_form) {
        ear_settings_card(k, app, model.look, e);
    } else {
        ear_settings_open_ = false;
        ear_settings_row(k, app, model.look, e);
    }
    k.u = window_unit;
}

void LearnScreen::ear_left(Kit& k, const LookSettings& look, LearnPort& port, const EarLayout& e) {
    ear_streak(k, look, e);
    ear_pill(k, look, e);
    ear_disc(k, port, e);
}

// The flame and the streak's number, the ten dots under it.
void LearnScreen::ear_streak(Kit& k, const LookSettings& look, const EarLayout& e) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    char number[16];
    std::snprintf(number, sizeof number, "%d", ear_.streak());
    const float size = k.s(tok::kDisplay);
    const float icon_size = k.s(tok::kIcon) * 1.3f;
    const float gap = k.s(tok::kS2);
    const float across = label_width(k.bold, size, number);
    const float total = icon_size + gap + across;
    const float x0 = (e.short_form ? e.streak.x0 : e.streak.cx() - total * 0.5f);
    const ImVec4 flame = ear_.streak() > 0 ? vec(learn_section_colour(look, LearnSection::Ear)) : col::kText3;
    glyph(k, dl, icon::kFlame, {x0 + icon_size * 0.5f, e.streak.cy()}, icon_size, flame);
    label_at(k, dl, k.bold, size, {x0 + icon_size + gap, e.streak.y0, x0 + total, e.streak.y1},
             LabelAlign::Left, ear_.streak() > 0 ? col::kText : col::kText2, number);
    if (e.has_session) {
        return;
    }
    // The dots: the last ten answers, filled from the left.
    const float d = e.dot;
    const float dot_gap = k.s(learn_tok::kEarDotGap);
    const float row = static_cast<float>(kEarDots) * d + static_cast<float>(kEarDots - 1) * dot_gap;
    const float dx = e.short_form ? e.dots.x0 : e.dots.cx() - row * 0.5f;
    for (int i = 0; i < kEarDots; ++i) {
        ImVec4 c = with_alpha(col::kText, 0.12f);
        switch (ear_.dots()[static_cast<std::size_t>(i)]) {
        case EarMark::Right:
            c = ear_col::kRight;
            break;
        case EarMark::Wrong:
            c = ear_col::kWrong;
            break;
        case EarMark::Hinted:
            c = col::kText2;
            break;
        case EarMark::None:
            break;
        }
        dl->AddCircleFilled({dx + d * 0.5f + static_cast<float>(i) * (d + dot_gap), e.dots.cy()},
                            d * 0.5f, u32(c), 12);
    }
}

// The interval's or the chord's name in a pill: a question mark until the question is answered (a
// chord's name also once hinted). A note question names the note.
void LearnScreen::ear_pill(Kit& k, const LookSettings& look, const EarLayout& e) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool answered = ear_.phase() == EarPhase::Right || ear_.phase() == EarPhase::Wrong;
    const EarQuestion& q = ear_.question();
    const LearnEarMode mode = ear_.config().mode;
    const bool marked = mode != LearnEarMode::Note; // the mode's icon leads
    const char* mark = mode == LearnEarMode::IntervalDown ? icon::kEarDown
                       : mode == LearnEarMode::Chord      ? icon::kEarChord
                                                          : icon::kEarUp;
    // A chord's name is its root, drawn as a note's name, and its words.
    const bool hinted = !answered && mode == LearnEarMode::Chord && ear_.hint_level() > 0;
    const bool chord = mode == LearnEarMode::Chord && (answered || hinted);
    const bool note = answered && !marked;
    const std::string spelled =
        (chord || note) ? ear_note_spelling(q, q.first, look.names_spelling) : std::string{};
    const char* root = chord ? spelled.c_str() : "";
    const char* words = chord      ? ear_chord_words(q.chord)
                        : note     ? spelled.c_str()
                        : answered ? ear_name_.c_str()
                                   : "?";
    const float gap = k.s(tok::kS1);
    // A long name in a narrow pill is set smaller, to a caption's size at the least, and then on
    // two lines.
    float pt = tok::kBody;
    float size = 0.0f;
    float icon_size = 0.0f;
    float root_w = 0.0f;
    float words_w = 0.0f;
    float lead = 0.0f;
    for (;;) {
        size = k.s(pt);
        icon_size = k.s(tok::kIconSm * pt / tok::kBody);
        root_w = chord ? note_name_width(k.bold, size, root) + gap : 0.0f;
        words_w = note ? note_name_width(k.bold, size, words) : label_width(k.bold, size, words);
        lead = marked ? icon_size + gap : 0.0f;
        if (pt <= tok::kCaption || lead + root_w + words_w + 2.0f * k.s(tok::kS2) <= e.pill.w()) {
            break;
        }
        pt = std::max(tok::kCaption, pt - 1.0f);
    }
    float room = e.pill.w() - lead - 2.0f * k.s(tok::kS1);
    const bool wrap = marked && root_w + words_w > room;
    // On two lines a chord's root stands over its words; an interval's name breaks between words.
    if (wrap && (chord ? words_w : widest_word(k.bold, size, words)) > room) {
        room += lead; // a word as wide as that takes the icon's room too
        lead = 0.0f;
    }
    const std::vector<std::string>* lines =
        wrap && !chord ? &wrapped_lines(k.bold, size, words, room) : nullptr;
    if (lines != nullptr) {
        words_w = widest_line(k.bold, size, *lines);
    }
    const float across = chord && wrap ? std::max(root_w - gap, words_w) : root_w + words_w;
    const float pad = k.s(tok::kS3);
    const float w = std::min(e.pill.w(), std::max(lead + across + 2.0f * pad, e.pill.h() * 2.2f));
    const Box face{e.pill.cx() - w * 0.5f, e.pill.y0, e.pill.cx() + w * 0.5f, e.pill.y1};
    // Two lines would reach past a pill's round ends: its corners are then a control's.
    dl->AddRectFilled({face.x0, face.y0}, {face.x1, face.y1}, u32(col::kFill),
                      wrap ? k.s(tok::kRadiusControl) : face.h() * 0.5f);
    const ImVec4 ink = ear_.phase() == EarPhase::Right ? ear_col::kRight
                       : hinted                        ? ear_col::kHint
                       : answered                      ? col::kText
                                                       : col::kText2;
    const float x = face.cx() - (lead + across) * 0.5f;
    if (lead > 0.0f) {
        glyph(k, dl, mark, {x + icon_size * 0.5f, face.cy()}, icon_size, col::kText2);
    }
    const Box slot{x + lead, face.y0, x + lead + across, face.y1};
    if (chord) {
        const float line = wrap ? size * kWrapLead : 0.0f; // the two lines' middles apart
        const Box first{slot.x0, slot.y0 - line * 0.5f, wrap ? slot.x1 : slot.x0 + root_w - gap,
                        slot.y1 - line * 0.5f};
        const Box second{wrap ? slot.x0 : slot.x0 + root_w, slot.y0 + line * 0.5f, slot.x1,
                         slot.y1 + line * 0.5f};
        note_name_at(k, dl, k.bold, size, first, ink, root);
        label_at(k, dl, k.bold, size, second, LabelAlign::Centre, ink, words);
    } else if (note) {
        note_name_at(k, dl, k.bold, size, slot, ink, words);
    } else if (lines != nullptr) {
        label_lines(k, dl, k.bold, size, slot, LabelAlign::Centre, ink, *lines);
    } else {
        label_at(k, dl, k.bold, size, slot, LabelAlign::Centre, ink, words);
    }
}

// The replay disc: a tap plays the question again. Rings go out from it while it sounds, and an
// answered question rings it in the answer's colour with a check or a cross.
void LearnScreen::ear_disc(Kit& k, LearnPort& port, const EarLayout& e) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const char* id = "##ear-replay";
    const bool can = ear_.phase() != EarPhase::Idle;
    const bool pressed = tapped(press_area(k, id, e.disc)) && can;
    const State st = item_state(k, false, true, !can);
    audit::note(id, {e.disc.x0, e.disc.y0}, {e.disc.x1, e.disc.y1}, InkKind::Target);
    audit::live({e.ring.x0, e.ring.y0}, {e.ring.x1, e.ring.y1}); // the rings breathe while it sounds
    const ImVec2 c{e.ring.cx(), e.ring.cy()};
    const float radius = e.disc.w() * 0.5f;
    const float pulse =
        ear_sounding_ ? 0.5f + 0.5f * std::sin(static_cast<float>(k.now - ear_t0_) * 7.0f) : 0.0f;
    // Two rings round the disc (they breathe while it sounds).
    const float ring_out = e.ring.w() * 0.5f;
    for (int i = 1; i <= 2; ++i) {
        const float r = radius + (ring_out - radius) * static_cast<float>(i) * 0.5f - k.s(tok::kHairline);
        dl->AddCircle(c, r + pulse * k.s(tok::kS1) * static_cast<float>(i),
                      u32(with_alpha(col::kAccent, (0.12f + 0.10f * static_cast<float>(i)) *
                                                       (1.0f + pulse))),
                      48, k.s(tok::kHairline));
    }
    dl->AddCircleFilled(c, radius, u32(col::kAccent), 48);
    draw_state(k, dl, id, e.disc, e.disc, st, Idle::None, radius);
    glyph(k, dl, icon::kSoundBoth, c, radius * 0.9f, col::kAccentInk);
    const bool done = ear_.phase() == EarPhase::Right || ear_.phase() == EarPhase::Wrong;
    if (done) {
        const bool right = ear_.phase() == EarPhase::Right;
        const ImVec4 verdict = right ? ear_col::kRight : ear_col::kWrong;
        dl->AddCircle(c, radius + k.s(tok::kS1), u32(verdict), 48, k.s(tok::kFocusRing) * 1.6f);
        const float badge = std::min(radius * 0.36f, k.s(tok::kHit) * 0.5f);
        const ImVec2 bc{c.x + radius * 0.72f, c.y - radius * 0.72f};
        dl->AddCircleFilled(bc, badge, u32(col::kScreenBg), 24);
        dl->AddCircle(bc, badge, u32(verdict), 24, k.s(tok::kFocusRing) * 1.6f);
        glyph(k, dl, right ? icon::kCheck : icon::kClose, bc, badge * 1.1f, verdict);
    }
    if (pressed) {
        if (const EarQuestion* q = ear_.replay()) {
            ear_hear(k, port, *q);
        }
    }
}

// Sounds `question` and keeps the frame loop drawing while it plays.
void LearnScreen::ear_hear(Kit& k, LearnPort& port, const EarQuestion& question) {
    std::string why;
    const double seconds = port.ask_ear(question, why);
    if (seconds <= 0.0) {
        k.say_free(why.empty() ? "That cannot be played." : why, true);
        return;
    }
    ear_sounding_ = true;
    ear_t0_ = k.now;
    ear_until_ = k.now + seconds;
}

// The range and the any-octave switch, and the largest interval: two rows (in the short form, in the
// card the Settings button opens).
void LearnScreen::ear_settings_row(Kit& k, AppSettings& app, const LookSettings& look,
                                   const EarLayout& e) {
    FitText range;
    FitText size;
    range_words(range, ear_.config(), look);
    // The second stepper: the largest interval, or in Chord mode the set of chords.
    const bool chords = app.learn_ear_mode == LearnEarMode::Chord;
    const bool used = app.learn_ear_mode != LearnEarMode::Note;
    int& value = chords ? app.learn_ear_chords : app.learn_ear_max;
    const int least = chords ? 1 : 2;
    const int most = chords ? kEarChordSets : 12;
    if (chords) {
        size.format("%s", kChordSetWords[static_cast<std::size_t>(value - 1)]);
    } else {
        size_words(size, value);
    }
    ChipOpts o;
    o.fixed = true;
    o.hit_h = e.range.h();
    o.face_h = e.range.h() * (tok::kFace / tok::kHit);
    const int step = draw_stepper(k, e.range, "##ear-range-down", "##ear-range-up",
                                  app.learn_ear_octave > 1, app.learn_ear_octave < 6, icon::kPiano,
                                  range.c_str(), nullptr, tok::kLabel);
    app.learn_ear_octave = std::clamp(app.learn_ear_octave + step, 1, 6);
    o.icon = icon::kAnyOctave;
    o.on = app.learn_ear_any_octave;
    o.width = e.any.w();
    if (chip(k, "##ear-any", "", {e.any.x0, e.any.y0}, o)) {
        app.learn_ear_any_octave = !app.learn_ear_any_octave;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,
                        ImGui::GetStyle().Alpha * (used ? 1.0f : tok::kDisabledAlpha));
    const int grow = draw_stepper(
        k, e.size, "##ear-size-down", "##ear-size-up", used && value > least, used && value < most,
        chords ? icon::kEarChord : icon::kSize, size.c_str(), nullptr, tok::kLabel);
    ImGui::PopStyleVar();
    value = std::clamp(value + grow, least, most);
}

// The short form's one button, and the card it opens (a tap off it closes it).
void LearnScreen::ear_settings_card(Kit& k, AppSettings& app, const LookSettings& look,
                                    const EarLayout& e) {
    ChipOpts o;
    o.icon = icon::kSettings;
    o.on = ear_settings_open_;
    o.width = e.settings.w();
    o.fixed = true;
    o.hit_h = e.settings.h();
    o.face_h = e.settings.h() * (tok::kFace / tok::kHit);
    if (e.stacked) { // the button scrolls with the page; its card does not
        ImGui::PushClipRect({e.view.x0, e.view.y0}, {e.view.x1, e.view.y1}, true);
        audit::set_quiet(ear_settings_open_);
    }
    if (chip(k, "##ear-settings", "Settings", {e.settings.x0, e.settings.y0}, o)) {
        ear_settings_open_ = !ear_settings_open_;
    }
    if (e.stacked) {
        audit::set_quiet(false);
        ImGui::PopClipRect();
    }
    if (!ear_settings_open_) {
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const auto at = [&](const Box& b) {
        return io.MousePos.x >= b.x0 && io.MousePos.x <= b.x1 && io.MousePos.y >= b.y0 &&
               io.MousePos.y <= b.y1;
    };
    if (ImGui::IsMouseClicked(0) && !at(e.popover) && !at(e.settings)) {
        ear_settings_open_ = false;
        return;
    }
    if (begin_card_layer(k, "##ear-settings-layer", e.popover)) {
        ear_settings_row(k, app, look, e);
    }
    ImGui::EndChild();
}

// The four modes, in a row of chips or, when their words do not fit, a strip that scrolls sideways.
void LearnScreen::ear_modes(Kit& k, AppSettings& app, const EarLayout& e) {
    std::array<InfoArt, kEarModes> art{};
    for (int i = 0; i < kEarModes; ++i) {
        const std::size_t n = static_cast<std::size_t>(i);
        art[n] = {kInfoIds[n], ear_example, i, learn_tok::kEarExampleW, learn_tok::kEarExampleH};
    }
    const int current = static_cast<int>(app.learn_ear_mode);
    int tapped_mode = -1;
    if (e.strip) {
        std::array<const char*, kEarModes> ids{};
        std::array<const char*, kEarModes> words{};
        for (std::size_t i = 0; i < ids.size(); ++i) {
            ids[i] = kModeIds[i];
            words[i] = kModeWords[i];
        }
        tapped_mode = draw_strip(k, e.mode_strip, ids.data(), words.data(), kEarModes, current,
                                 true, kModeInfo.data(), art.data());
    } else {
        // Buttons taller than the cards' large ones carry larger words and icons, as Hint and
        // Next do. The words stay on one line: one size for the four, stepped down (to a
        // caption's at the least) until the longest fits its button beside the icon.
        const float grown = e.mode[0].h() / k.s(tok::kHit);
        const bool large = e.mode_icons && grown > learn_tok::kBigScale + 0.01f;
        const auto switch_w = [&](std::size_t n) {
            // The chip's own hit area stops a dead gap short of its (i).
            return e.mode_info[n].x0 - k.s(tok::kHitGap) - e.mode[n].x0;
        };
        const auto icon_at = [&](float words_pt) {
            return large ? tok::kIconSm * words_pt / tok::kLabel : tok::kIconSm;
        };
        float pt = large ? tok::kLabel * grown : tok::kBody;
        for (std::size_t n = 0; n < e.mode.size(); ++n) {
            const float inside = switch_w(n) - 2.0f * k.s(tok::kS1) - k.s(tok::kHairline);
            const auto lead = [&] {
                return e.mode_icons ? k.s(icon_at(pt)) + k.s(tok::kS2) : 0.0f;
            };
            while (pt > tok::kCaption &&
                   label_width(k.bold, k.s(pt), kModeWords[n]) > inside - lead()) {
                pt = std::max(tok::kCaption, pt - 1.0f);
            }
        }
        for (int i = 0; i < kEarModes; ++i) {
            const std::size_t n = static_cast<std::size_t>(i);
            ChipOpts o;
            o.icon = e.mode_icons ? kModeIcons[n] : nullptr;
            o.on = i == current;
            o.width = switch_w(n);
            o.reserve = e.mode[n].w() - o.width;
            o.fixed = true;
            o.large = true;
            o.squared = true;
            o.label_pt = pt;
            o.icon_pt = icon_at(pt);
            o.hit_h = e.mode[n].h();
            o.face_h = e.mode[n].h() * (tok::kFace / tok::kHit);
            if (chip(k, kModeIds[n], kModeWords[n], {e.mode[n].x0, e.mode[n].y0}, o)) {
                tapped_mode = i;
            }
            const Box& info = e.mode_info[n];
            info_button(k, kModeInfo[n], {info.cx(), info.cy()}, nullptr, nullptr, 0.0f, 0.0f,
                        &art[n]);
        }
    }
    if (tapped_mode >= 0 && tapped_mode != current) {
        app.learn_ear_mode = static_cast<LearnEarMode>(tapped_mode);
    }
}

namespace {

// A key's name and octave at its foot, in the ink that reads on its fill: the letter, for a black
// key a small raised sharp or flat right after it, then the octave number as the player's Middle C
// counts it ("C", the sign, "4"), so every name is one line. Shrunk to fit the key, never under a
// caption's size. Returns the top of the room it takes.
float ear_key_name(Kit& k, const LookSettings& look, const EarQuestion& q, const EarLayout& e,
                   const Box& b, int note, ImVec4 fill) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const std::string name = ear_note_spelling(q, note, look.names_spelling);
    if (name.empty()) {
        return b.y1;
    }
    const AccidentalKind sign = name.size() > 1 ? accidental_kind(std::string_view(name).substr(1))
                                                : AccidentalKind::None;
    char plain[16];
    std::snprintf(plain, sizeof plain, "%c%d", name[0], octave_number(note, look));
    const float want = std::min(e.white_w * learn_tok::kEarKeyLabelShare, k.s(tok::kTitle));
    const float room = b.w() - 2.0f * k.s(tok::kInset);
    const auto across_at = [&](float size) {
        return label_width(k.bold, size, plain) + raised_accidental_width(k.bold, size, sign);
    };
    const float full = across_at(want);
    const float size = std::max(full > room && full > 0.0f ? std::floor(want * room / full) : want,
                                std::ceil(k.s(tok::kCaption)));
    const ImVec4 ink = vec(label_color_for(rgba(fill)));
    const float line = std::round(size * 1.6f);
    const float bottom = std::round(b.y1 - k.s(tok::kS2));
    if (sign == AccidentalKind::None) {
        label_at(k, dl, k.bold, size, {b.x0, bottom - line, b.x1, bottom}, LabelAlign::Centre, ink,
                 plain);
    } else {
        const char letter[2] = {plain[0], '\0'};
        const float x = std::round(b.cx() - across_at(size) * 0.5f);
        const float after = x + label_width(k.bold, size, letter); // where the sign goes
        const float number = after + raised_accidental_width(k.bold, size, sign);
        label_at(k, dl, k.bold, size, {x, bottom - line, after, bottom}, LabelAlign::Left, ink,
                 letter);
        raised_accidental_at(dl, k.bold, size, after, bottom - line * 0.5f, ink, sign);
        label_at(k, dl, k.bold, size, {number, bottom - line, x + across_at(size), bottom},
                 LabelAlign::Left, ink, plain + 1);
    }
    return bottom - line;
}

// A mark in a key (a check, a cross or a target), over its name, in the ink that reads on its fill:
// as wide as the key allows (a black key is narrower) and in the room the name leaves.
void ear_key_mark(const Kit& k, ImDrawList* dl, const EarKeyBox& key, float name_top,
                  const char* mark, ImVec4 fill) {
    const Box& b = key.box;
    const float want = std::min(b.w() * (key.black ? 0.7f : 0.42f), k.s(tok::kHit) * 0.7f);
    const float gap = std::min(k.s(tok::kS2), b.h() * 0.05f); // closer on a short key
    const float size = std::max(0.0f, std::min(want, name_top - 2.0f * gap - b.y0));
    glyph(k, dl, mark, {b.cx(), name_top - gap - size * 0.5f}, size,
          vec(label_color_for(rgba(fill))));
}

// A mode's example in its (i) bubble: three keys marked as the card marks them, the note given
// (a speaker) and the note to find (a check).
void ear_example(Kit& k, ImDrawList* dl, const Box& box, int mode) {
    // By mode: how many white keys from C, which are to find (a bit each) and which is given.
    struct Example {
        int keys;
        unsigned find;
        int given;
    };
    constexpr std::array<Example, kEarModes> kExamples{
        {{3, 0b010, -1}, {3, 0b100, 0}, {3, 0b001, 2}, {5, 0b10101, -1}}};
    const Example& example = kExamples[static_cast<std::size_t>(mode)];
    const float white_w = box.w() / static_cast<float>(example.keys);
    const float radius = k.s(tok::kInset);
    for (int i = 0; i < example.keys; ++i) {
        EarKeyBox key;
        key.box = {box.x0 + static_cast<float>(i) * white_w, box.y0,
                   box.x0 + static_cast<float>(i + 1) * white_w, box.y1};
        const bool find = (example.find >> i & 1U) != 0;
        const bool given = i == example.given;
        const ImVec4 fill = find ? ear_col::kRight : given ? ear_col::kStart : learn_col::kWhiteOut;
        dl->AddRectFilled({key.box.x0, key.box.y0}, {key.box.x1 - k.s(tok::kHairline), key.box.y1},
                          u32(fill), radius, ImDrawFlags_RoundCornersBottom);
        if (find || given) {
            ear_key_mark(k, dl, key, key.box.y1, find ? icon::kCheck : icon::kSoundBoth, fill);
        }
    }
    const float black_w = white_w * learn_tok::kBlackShare;
    for (int i = 1; i < example.keys; ++i) {
        if (i == 3) {
            continue; // no black key between E and F
        }
        const float x = box.x0 + static_cast<float>(i) * white_w;
        dl->AddRectFilled({x - black_w * 0.5f, box.y0},
                          {x + black_w * 0.5f, box.y0 + box.h() * learn_tok::kBlackHeightShare},
                          u32(learn_col::kBlackOut), radius, ImDrawFlags_RoundCornersBottom);
    }
}

// What a key is to the question once it is answered: the key the player tapped (right: green; wrong:
// wine red), the right key a wrong tap missed (grey), or the note the question started from. Only
// those keys: with any octave right, the other octaves' keys of the same note stay as they were.
ImVec4 ear_key_fill(const EarSession& ear, const EarKeyBox& key) {
    switch (ear.key_role(key.note)) {
    case EarKeyRole::Tapped:
        return ear.phase() == EarPhase::Right ? ear_col::kRight : ear_col::kWrong;
    case EarKeyRole::Found:
        return ear_col::kRight;
    case EarKeyRole::Missed:
        return ear_col::kMissed;
    case EarKeyRole::Start:
        return ear_col::kStart;
    case EarKeyRole::Hint:
        return ear_col::kHint;
    case EarKeyRole::Plain:
        break;
    }
    return key.black ? learn_col::kBlackOut : learn_col::kWhiteOut;
}

// The keys painted (the one under a finger lit), then their names, the wrong tap's cross and the
// starting key's ring.
void paint_ear_keys(Kit& k, const LookSettings& look, const EarSession& ear, const EarLayout& e,
                    const EarKeys& keys, int pressed_note) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float hair = k.s(tok::kHairline);
    const float radius = k.s(tok::kInset);
    const bool done = ear.phase() == EarPhase::Right || ear.phase() == EarPhase::Wrong;
    for (int pass = 0; pass < 2; ++pass) { // the white keys, then the black over them
        for (std::size_t i = 0; i < keys.count; ++i) {
            const EarKeyBox& key = keys.key[i];
            if (key.black != (pass == 1)) {
                continue;
            }
            const Box& b = key.box;
            dl->AddRectFilled({b.x0, b.y0}, {key.black ? b.x1 : b.x1 - hair, b.y1},
                              u32(ear_key_fill(ear, key)), radius,
                              ImDrawFlags_RoundCornersBottom);
            if (key.black) {
                dl->AddRect({b.x0, b.y0}, {b.x1, b.y1}, u32(learn_col::kBlackLine), radius,
                            ImDrawFlags_RoundCornersBottom, hair);
            }
            if (key.note == pressed_note) {
                dl->AddRectFilled({b.x0, b.y0}, {b.x1, b.y1}, u32(col::kPressed), radius,
                                  ImDrawFlags_RoundCornersBottom);
            }
        }
    }
    for (std::size_t i = 0; i < keys.count; ++i) {
        const EarKeyBox& key = keys.key[i];
        const EarKeyRole role = ear.key_role(key.note);
        const bool tapped_key = role == EarKeyRole::Tapped;
        const bool missed = role == EarKeyRole::Missed;
        const ImVec4 fill = ear_key_fill(ear, key);
        // A key with a role is named, and carries a mark above its name: a check or a cross for the
        // tap, a check for a chord's note found, a target for the key missed, a speaker for the
        // note heard first, the bulb of the hint.
        const char* mark = role == EarKeyRole::Found ? icon::kCheck
                           : tapped_key
                               ? (ear.phase() == EarPhase::Right ? icon::kCheck : icon::kClose)
                           : missed                            ? icon::kPractice
                           : role == EarKeyRole::Start && done ? icon::kSoundBoth
                           : role == EarKeyRole::Hint          ? icon::kHint
                                                               : nullptr;
        if (mark != nullptr) {
            const float name_top = ear_key_name(k, look, ear.question(), e, key.box, key.note, fill);
            ear_key_mark(k, dl, key, name_top, mark, fill);
        }
        if (key.note == ear.start_note() && !done) {
            const float r = std::min(e.white_w * 0.22f, k.s(tok::kHit) * 0.5f);
            dl->AddCircle({key.box.cx(), key.box.y1 - k.s(tok::kS3) - r}, r, u32(ear_col::kStart), 24,
                          k.s(tok::kFocusRing) * 1.6f);
        }
    }
}

} // namespace

// The keyboard: the keys of the window, one pressable surface that gives a tap to the key under it
// (`ear_key_at`: so no two hit areas overlap); the notes asked are on them. A right answer's key is
// dark green with a check in it, a wrong tap's wine red with a cross in it and the key it missed grey
// with a target, the note the interval started from lavender (a hollow ring until the answer);
// a hint tints the answer.
// Returns the note tapped, else -1.
int LearnScreen::ear_keys(Kit& k, const LookSettings& look, const EarLayout& e) {
    k.block_edge_swipe({e.keyboard.x0, e.keyboard.y0, e.keyboard.w(), e.keyboard.h()});
    const EarKeys keys = ear_keys_layout(e.keyboard, e.white_w, ear_.view_low(), ear_.view_top(), k.s(tok::kHit));
    const bool tapped_now = tapped(press_area(k, "##ear-keys-surface", e.keyboard));
    const bool down = ImGui::IsItemActive();
    const ImVec2 at = ImGui::GetIO().MousePos;
    for (std::size_t i = 0; i < keys.count; ++i) {
        const EarKeyBox& key = keys.key[i];
        char id[24];
        std::snprintf(id, sizeof id, "##ear-key-%d", key.note);
        audit::note(id, {key.hit.x0, key.hit.y0}, {key.hit.x1, key.hit.y1}, InkKind::Target);
        // The right key under a name of its own, for the audit's right answer: which note it is
        // depends on how many keys the window shows.
        if (key.note == ear_.expected()) {
            audit::note("##ear-answer", {key.hit.x0, key.hit.y0}, {key.hit.x1, key.hit.y1}, InkKind::Target);
        }
    }
    const int under = ear_key_at(keys, at.x, at.y);
    paint_ear_keys(k, look, ear_, e, keys, down && !tap_cancelled() ? under : -1);
    return tapped_now ? under : -1;
}

// The session's counts and its last ten answers, each a mark of its own shape as well as its
// colour.
void LearnScreen::ear_session_panel(Kit& k, const EarLayout& e) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Box& b = e.session;
    dl->AddRectFilled({b.x0, b.y0}, {b.x1, b.y1}, u32(col::kSurface), k.s(tok::kRadiusCard));
    const float pad = k.s(tok::kS4);
    const float name_size = k.s(tok::kBody);
    const float number_size = k.s(tok::kDisplay);
    const float row_h = k.s(learn_tok::kEarMarkD);
    const float name_y = b.cy() - (name_size + k.s(tok::kS3) + row_h) * 0.5f;
    const float row_y = name_y + name_size + k.s(tok::kS3);
    // A count, its name over its number. Returns where the next one starts.
    const auto count = [&](float x, const char* name, const char* number) {
        const float w = std::max(label_width(k.regular, name_size, name),
                                 label_width(k.bold, number_size, number));
        label_at(k, dl, k.regular, name_size, {x, name_y, x + w, name_y + name_size},
                 LabelAlign::Left, col::kText2, name);
        label_at(k, dl, k.bold, number_size, {x, row_y, x + w, row_y + row_h}, LabelAlign::Left,
                 col::kText, number);
        return x + w + k.s(tok::kS5);
    };
    char right[32];
    std::snprintf(right, sizeof right, "%d of %d", ear_.rights(), ear_.answers());
    char best[16];
    std::snprintf(best, sizeof best, "%d", ear_.best());
    const float left = count(count(b.x0 + pad, "Right", right), "Best Streak", best);
    // The marks end at the panel's right and take what the counts leave, up to their own size.
    const auto n = static_cast<float>(kEarDots);
    const float spaces = (n - 1.0f) * learn_tok::kEarMarkGap;
    const float d = std::clamp((b.x1 - pad - left) / (n + spaces), 0.0f, row_h);
    const float step = d * (1.0f + learn_tok::kEarMarkGap);
    const float x0 = b.x1 - pad - d * (n + spaces);
    label_at(k, dl, k.regular, name_size, {x0, name_y, b.x1 - pad, name_y + name_size},
             LabelAlign::Left, col::kText2, "Last Answers");
    for (int i = 0; i < kEarDots; ++i) {
        const ImVec2 c{x0 + d * 0.5f + static_cast<float>(i) * step, row_y + row_h * 0.5f};
        const char* mark = nullptr;
        ImVec4 fill = with_alpha(col::kText, 0.08f);
        switch (ear_.dots()[static_cast<std::size_t>(i)]) {
        case EarMark::Right:
            mark = icon::kCheck;
            fill = ear_col::kRight;
            break;
        case EarMark::Wrong:
            mark = icon::kClose;
            fill = ear_col::kWrong;
            break;
        case EarMark::Hinted:
            mark = icon::kHint;
            fill = ear_col::kMissed;
            break;
        case EarMark::None:
            break;
        }
        dl->AddCircleFilled(c, d * 0.5f, u32(fill), 24);
        if (mark != nullptr) {
            glyph(k, dl, mark, c, d * 0.6f, vec(label_color_for(rgba(fill))));
        }
    }
}

// Hint (the answer's key tinted) and Next, centred under the keyboard.
void LearnScreen::ear_foot(Kit& k, LearnPort& port, const EarLayout& e) {
    (void)port;
    const bool done = ear_.phase() == EarPhase::Right || ear_.phase() == EarPhase::Wrong;
    const bool can_hint = ear_.hint_left();
    const auto button = [&](const char* id, const char* icon, const char* words, const Box& b,
                            bool enabled, bool primary, const ImVec4* icon_ink = nullptr,
                            bool ink_always = false) {
        const float grown = b.h() / k.s(tok::kHit);
        return action_button(k, id, icon, e.foot_words ? words : "", {b.x0, b.y0}, {b.w(), b.h()},
                             enabled, primary, false, false, nullptr, tok::kFace * grown,
                             tok::kLabel * grown, icon_ink, ink_always);
    };
    // The bulb takes the hint's amber while the button is held, and once the hint is shown.
    if (button("##ear-hint", icon::kHint, "Hint", e.hint, can_hint, false, &ear_col::kHint,
               ear_.phase() == EarPhase::Asked && ear_.hinted())) {
        ear_.hint();
    }
    if (button("##ear-next", icon::kNext, "Next", e.next, done, done)) {
        ear_next(k, port);
    }
}

void LearnScreen::ear_next(Kit& k, LearnPort& port) {
    if (ear_.next()) {
        ear_hear(k, port, ear_.question());
    }
}

// A key was pressed (tapped on screen, or on the player's keyboard): the answer. A tap sounds the
// key, a key of the player's own sounds itself. The pill's words are made when the question ends.
void LearnScreen::ear_press(Kit& k, LearnPort& port, int note, bool sound) {
    (void)k;
    if (sound) {
        port.sound_key(note);
    }
    const EarPhase before = ear_.phase();
    if (ear_.press(note) == before || before != EarPhase::Asked) {
        return;
    }
    port.ear_answered(ear_.config().mode, ear_.phase() == EarPhase::Right, ear_.hinted());
    const EarQuestion& q = ear_.question();
    if (q.kind == EarQuestionKind::Interval) {
        ear_name_.assign(interval_name(q.semitones()));
    }
}

} // namespace etude::app::ui
