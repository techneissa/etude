// SPDX-License-Identifier: GPL-3.0-or-later
#include "transpose.hpp"

#include "icon_audit.hpp"
#include "icons.hpp"
#include "item_probe.hpp"
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_label_stack.hpp"
#include "kit_motion.hpp"
#include "kit_press.hpp"
#include "kit_scroll.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "tap.hpp"
#include "tokens.hpp"
#include "tokens_popup.hpp"
#include "transpose_card.hpp"
#include "transpose_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace etude::app::ui {

namespace {

constexpr int kOctave = 12;

// One row of the strip: the song's range after `shift` semitones, `octaves` from the shift in
// force (the label), `current` for the one in force.
struct StripBar {
    int shift = 0;
    int octaves = 0;
    bool current = false;
};

bool black_key(int pitch) {
    const int pc = ((pitch % kOctave) + kOctave) % kOctave;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

// Where a key lies along a row of keys, in white keys from C0: a white key is one wide, a black key
// a little over half of one, centred on the line between its two white neighbours.
constexpr float kBlackWidth = 0.6f;
float white_keys_below(int pitch) {
    constexpr int kBelow[kOctave] = {0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6};
    const int octave = pitch >= 0 ? pitch / kOctave : -((-pitch + kOctave - 1) / kOctave);
    return static_cast<float>(octave * 7 + kBelow[pitch - octave * kOctave]);
}
float key_left(int pitch) {
    return white_keys_below(pitch) - (black_key(pitch) ? kBlackWidth * 0.5f : 0.0f);
}
float key_right(int pitch) {
    return white_keys_below(pitch) + (black_key(pitch) ? kBlackWidth * 0.5f : 1.0f);
}

// The keyboard and the song's range against it, drawn into `slot` (`strip_height` tall) and nothing
// else. The keys run over the span from the lowest to the highest of the keyboard's range and the
// song's range at every row; where the keyboard has no keys they are dim and hatched. Under them
// one row for each option, its short label at the left and a bar aligned to the keys: the song's
// range at that shift, in the accent where the keyboard has keys for it and in the warning colour
// where it has none. The option in force has its row lit and its label in the accent.
void draw_strip(const Kit& k, ImDrawList* dl, const Box& slot, const ShiftFits& fits,
                const std::span<const StripBar> bars) {
    if (fits.notes <= 0) {
        return;
    }
    const int board_lo = fits.keyboard.lowest;
    const int board_hi = fits.keyboard.highest;
    int lo = board_lo;
    int hi = board_hi;
    for (const StripBar& b : bars) {
        lo = std::min(lo, fits.lowest + b.shift);
        hi = std::max(hi, fits.highest + b.shift);
    }
    lo = std::max(lo, 0);
    hi = std::min(hi, 127);
    const float label_w = k.s(tok::kStripLabel);
    const float x0 = slot.x0 + label_w + k.s(tok::kS1);
    const float x1 = slot.x1;
    const float from_x = key_left(lo);
    const float to_x = key_right(hi);
    const float per = (x1 - x0) / (to_x - from_x);
    const auto x_of = [&](float keys) { return x0 + (keys - from_x) * per; };
    const float keys_h = k.s(tok::kStripKeys);
    const float hairline = k.s(tok::kHairline);
    // The keys: white first, black over them; those the keyboard lacks dim.
    for (int p = lo; p <= hi; ++p) {
        if (!black_key(p)) {
            const float alpha = fits.keyboard.contains(p) ? 0.92f : 0.2f;
            dl->AddRectFilled({x_of(key_left(p)), slot.y0},
                              {x_of(key_right(p)) - hairline, slot.y0 + keys_h},
                              u32({0.80f, 0.83f, 0.90f, alpha}));
        }
    }
    for (int p = lo; p <= hi; ++p) {
        if (black_key(p)) {
            const float alpha = fits.keyboard.contains(p) ? 1.0f : 0.5f;
            dl->AddRectFilled({x_of(key_left(p)), slot.y0},
                              {x_of(key_right(p)), slot.y0 + keys_h * 0.62f},
                              u32({0.12f, 0.14f, 0.19f, alpha}));
        }
    }
    // Hatching over what the keyboard lacks, so it reads as "no keys here" and not as quiet keys.
    const float edge_lo = x_of(key_left(board_lo));
    const float edge_hi = x_of(key_right(board_hi));
    const auto hatch = [&](float a, float z) {
        if (z - a < hairline) {
            return;
        }
        dl->PushClipRect({a, slot.y0}, {z, slot.y0 + keys_h}, true);
        const float step = k.s(tok::kS1) * 1.5f;
        for (float x = a - keys_h; x < z; x += step) {
            dl->AddLine({x, slot.y0 + keys_h}, {x + keys_h, slot.y0},
                        u32({1.0f, 1.0f, 1.0f, 0.35f}), hairline);
        }
        dl->PopClipRect();
    };
    hatch(x_of(from_x), edge_lo);
    hatch(edge_hi, x_of(to_x));
    // The option rows.
    float y = slot.y0 + keys_h + k.s(tok::kS1);
    const float row_h = k.s(tok::kStripRow);
    const float bar_h = k.s(tok::kStripBar);
    const float left_edge = key_left(board_lo);
    const float right_edge = key_right(board_hi);
    for (const StripBar& b : bars) {
        if (b.current) {
            dl->AddRectFilled({slot.x0, y}, {slot.x1, y + row_h}, u32(col::kSelected),
                              row_h * 0.5f);
        }
        char label[text::kShort];
        text::shift(label, sizeof label, b.octaves);
        label_at(k, dl, b.current ? k.bold : k.regular, k.s(tok::kCaption),
                 {slot.x0 + k.s(tok::kS1), y, slot.x0 + label_w, y + row_h}, LabelAlign::Left,
                 b.current ? col::kAccent : col::kText2, label);
        const int from = std::clamp(fits.lowest + b.shift, lo, hi);
        const int to = std::clamp(fits.highest + b.shift, lo, hi);
        const float a = key_left(from);
        const float z = key_right(to);
        const float top = y + (row_h - bar_h) * 0.5f;
        const float round = bar_h * 0.5f;
        // Left of the keys, on them, right of them: each part in its colour.
        if (a < left_edge) {
            dl->AddRectFilled({x_of(a), top}, {x_of(std::min(z, left_edge)), top + bar_h},
                              u32(col::kWarning), round);
        }
        if (std::max(a, left_edge) < std::min(z, right_edge)) {
            dl->AddRectFilled({x_of(std::max(a, left_edge)), top},
                              {x_of(std::min(z, right_edge)), top + bar_h}, u32(col::kAccent),
                              round);
        }
        if (z > right_edge) {
            dl->AddRectFilled({x_of(std::max(a, right_edge)), top}, {x_of(z), top + bar_h},
                              u32(col::kWarning), round);
        }
        y += row_h + k.s(tok::kS1);
    }
}

// A cell of two centred lines (a title over a detail) that can be pressed: the octave moves.
// Returns true on a tap.
bool option_cell(Kit& k, const char* id, const Box& area, const char* title, const char* detail,
                 bool on, bool enabled) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGui::BeginDisabled(!enabled);
    const bool pressed = press_area(k, id, area);
    ImGui::EndDisabled();
    const State st = item_state(k, on, true, !enabled);
    const float fh = k.s(tok::kFace);
    const Box face{area.x0, area.cy() - fh * 0.5f, area.x1, area.cy() + fh * 0.5f};
    draw_state(k, dl, id, face, area, st, Idle::Fill);
    audit::note(id, {face.x0, face.y0}, {face.x1, face.y1}, InkKind::Target);
    const float ts = k.s(tok::kLabel);
    const float ds = k.s(tok::kCaption);
    const bool two = detail != nullptr && detail[0] != '\0';
    const float split = face.y0 + face.h() * 0.5f;
    label_at(k, dl, on ? k.bold : k.regular, ts, {face.x0, face.y0, face.x1, two ? split : face.y1},
             LabelAlign::Centre, state_ink(st, col::kText), title);
    if (two) {
        label_at(k, dl, k.regular, ds, {face.x0, split, face.x1, face.y1}, LabelAlign::Centre,
                 state_ink(st, col::kText2), detail);
    }
    return enabled && tapped(pressed);
}

// The bars of the strip for the shift in force: it, and each whole-octave move within -12..+12.
int strip_bars(int current, std::array<StripBar, kStripMaxBars>& out) {
    int n = 0;
    for (int o = -1; o <= 1; ++o) {
        const int shift = current + o * kOctave;
        if (shift >= -kMaxTransposeSemitones && shift <= kMaxTransposeSemitones) {
            out[static_cast<std::size_t>(n++)] = {shift, o, o == 0};
        }
    }
    return n;
}

// What the offer proposes (a move of `shift.octaves` octaves of the keys, to `shift.target`) over
// what it leaves off the keyboard, in `slot` at the popup rule's steps for `shift.step`. With no
// `fits` the keys follow the player's keyboard and there is nothing left off.
struct OfferShift {
    int from;
    int target;
    int octaves;
    int step;
};

struct OfferWords {
    char title[text::kLong] = {};
    char detail[text::kLong] = {};
    float title_size = 0.0f;
    float detail_size = 0.0f;
};

OfferWords offer_words(const Kit& k, const etude::ShiftFits* fits, const OfferShift& shift) {
    OfferWords w;
    if (fits == nullptr) {
        text::keyboard_shifted(w.title, sizeof w.title, shift.octaves);
        std::snprintf(w.detail, sizeof w.detail, "The keys will follow what it sends");
    } else {
        text::option(w.title, sizeof w.title, shift.octaves, fits->outside_at(shift.target));
        char now[text::kShort];
        text::outside(now, sizeof now, fits->outside_at(shift.from));
        std::snprintf(w.detail, sizeof w.detail, "%s now", now);
    }
    w.title_size = k.s(tok::popup_type(tok::kLabel, shift.step, tok::PopupText::Title));
    w.detail_size = k.s(tok::popup_type(tok::kCaption, shift.step, tok::PopupText::Text));
    return w;
}

float offer_words_extra_h(const Kit& k, const OfferWords& w, float max_w, float hit) {
    const std::size_t n1 = wrapped_count(k.bold, w.title_size, w.title, max_w);
    const std::size_t n2 = wrapped_count(k.regular, w.detail_size, w.detail, max_w);
    if (n1 <= 1 && n2 <= 1) {
        return 0.0f;
    }
    const float need = lines_height(w.title_size, n1) + lines_height(w.detail_size, n2);
    return std::max(0.0f, need - hit);
}

void draw_offer_words(Kit& k, ImDrawList* dl, const OfferWords& w, const Box& slot) {
    const std::vector<std::string>& top_lines =
        wrapped_lines(k.bold, w.title_size, w.title, slot.w());
    const std::vector<std::string>& bot_lines =
        wrapped_lines(k.regular, w.detail_size, w.detail, slot.w());
    if (top_lines.size() <= 1 && bot_lines.size() <= 1) {
        const StackLine top{k.bold, w.title_size, col::kText, w.title};
        const StackLine bottom{k.regular, w.detail_size, col::kText2, w.detail};
        label_stack(k, dl, slot, top, &bottom);
        return;
    }
    const float top_h = lines_height(w.title_size, top_lines.size());
    const float bot_h = lines_height(w.detail_size, bot_lines.size());
    const float all_h = top_h + bot_h;
    const float y = slot.cy() - all_h * 0.5f;
    label_lines(k, dl, k.bold, w.title_size, {slot.x0, y, slot.x1, y + top_h}, LabelAlign::Left,
                col::kText, top_lines);
    label_lines(k, dl, k.regular, w.detail_size, {slot.x0, y + top_h, slot.x1, y + all_h},
                LabelAlign::Left, col::kText2, bot_lines);
}

} // namespace

void TransposeMenu::popover(Kit& k, SongPort& song, const Frame& f, float below_y, float anchor_x) {
    const SongView& v = song.view();
    if (!v.has_song) {
        open_ = false;
    }
    open_p_ = approach(open_p_, open_ ? 1.0f : 0.0f, k.dt, tok::kMove);
    if (open_p_ <= 0.0f) {
        return;
    }
    const etude::ShiftFits* fits = v.shift_fits;
    if (fits == nullptr || fits->notes <= 0) {
        strip_ = false; // nothing to show against the keys
    }
    std::array<StripBar, kStripMaxBars> bars{};
    const int bar_count = strip_bars(v.transpose, bars);
    const TransposeCardPlan plan =
        plan_transpose_card(f.display.x, below_y, f.keyboard_top, k.u, strip_, bar_count);
    const float t = ease_out(open_p_);
    const float w = plan.w;
    // The card's left edge is a whole pixel: every chip's face is placed from it, and a face on a
    // fractional x puts its icon up to half a pixel off the face's centre (the + stepper was 0.56 px
    // off at 1920x1080 x1.0, where anchor_x - w/2 lands on .74).
    const float x = std::round(
        std::clamp(anchor_x - w * 0.5f, k.s(tok::kS3), f.display.x - w - k.s(tok::kS3)));
    const float y = below_y + (1.0f - t) * -k.s(tok::kS2);
    const float shown_h = std::max(0.0f, std::min(plan.max_h, plan.h));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t);
    // The card is its own window: the bar's window would clip it. One that does not fit scrolls.
    if (begin_layer("##transpose-card", {x, y}, {w, shown_h}, true)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);
        const float hit = k.s(tok::kHit);
        const float gap = plan.gap;       // between two rows
        const float side = k.s(tok::kHitGap); // between two cells of a row: the dead gap
        const bool scrolls = plan.h > shown_h + 0.5f;
        const float scroll = scrolls ? ImGui::GetScrollY() : 0.0f;
        const float left = x + plan.pad;
        const float right = x + w - plan.pad;
        float row = y + plan.pad - scroll;

        // The stepper: minus, the shift in force with its name, plus; then Keys (the fit strip) and
        // Reset (only while a shift is in force), each an icon.
        {
            const bool at_low = v.transpose <= -kMaxTransposeSemitones;
            const bool at_high = v.transpose >= kMaxTransposeSemitones;
            const float tools = right - 2.0f * hit - side; // Keys, then Reset at `right - hit`
            const float plus_x = tools - 2.0f * side - hit;
            ChipOpts step;
            step.icon = icon::kMinus;
            step.live = !at_low;
            step.disabled = at_low;
            if (chip(k, "##transpose-minus", "", {left, row}, step) || (!at_low && held_step())) {
                song.set_transpose(v.transpose - 1, k.now_ns);
            }
            step.icon = icon::kPlus;
            step.live = !at_high;
            step.disabled = at_high;
            if (chip(k, "##transpose-plus", "", {plus_x, row}, step) || (!at_high && held_step())) {
                song.set_transpose(v.transpose + 1, k.now_ns);
            }
            char value[text::kShort];
            text::shift(value, sizeof value, song.view().transpose);
            const Box mid{left + hit + side, row, plus_x - side, row + hit};
            const float split = mid.y0 + mid.h() * 0.4f;
            label_at(k, dl, k.regular, k.s(tok::kCaption), {mid.x0, mid.y0, mid.x1, split},
                     LabelAlign::Centre, col::kText3, "Transpose");
            label_at(k, dl, k.bold, k.s(tok::kTitle), {mid.x0, split, mid.x1, mid.y1},
                     LabelAlign::Centre, v.transpose != 0 ? col::kAccent : col::kText, value);
            ChipOpts keys;
            keys.icon = icon::kPiano;
            keys.on = strip_;
            keys.live = fits != nullptr && fits->notes > 0;
            if (chip(k, "##transpose-keys", "", {tools, row}, keys)) {
                strip_ = !strip_;
            }
            if (song.view().transpose != 0) {
                ChipOpts reset;
                reset.icon = icon::kReset;
                if (chip(k, "##transpose-reset", "", {right - hit, row}, reset)) {
                    song.set_transpose(0, k.now_ns);
                }
            }
            row += hit + gap;
        }

        // The whole-octave moves, each with what it leaves off the keyboard.
        {
            constexpr int kMoves[3] = {-1, 0, 1};
            const float cell = (right - left - 2.0f * side) / 3.0f;
            for (int i = 0; i < 3; ++i) {
                const int target = v.transpose + kMoves[i] * kOctave;
                const bool reachable =
                    target >= -kMaxTransposeSemitones && target <= kMaxTransposeSemitones;
                char title[text::kShort];
                char detail[text::kShort] = "";
                text::octaves(title, sizeof title, kMoves[i]);
                if (reachable && fits != nullptr && fits->notes > 0) {
                    text::outside(detail, sizeof detail, fits->outside_at(target));
                }
                char id[32];
                std::snprintf(id, sizeof id, "##transpose-oct%d", i);
                const Box area{left + static_cast<float>(i) * (cell + side), row,
                               left + static_cast<float>(i) * (cell + side) + cell, row + hit};
                if (option_cell(k, id, area, title, detail, kMoves[i] == 0, reachable) &&
                    kMoves[i] != 0) {
                    song.set_transpose(target, k.now_ns);
                    char said_text[text::kLong];
                    text::option(said_text, sizeof said_text, kMoves[i],
                                 fits != nullptr ? fits->outside_at(target) : 0);
                    k.say(said_text);
                }
            }
            row += hit;
        }

        if (strip_ && fits != nullptr) {
            draw_strip(k, dl, {left, row + gap, right, row + gap + strip_height(bar_count, k.u)},
                       *fits,
                       std::span<const StripBar>(bars.data(), static_cast<std::size_t>(bar_count)));
        }

        if (scrolls) {
            ImGui::SetCursorScreenPos({left, y + plan.h - scroll});
            ImGui::Dummy({1.0f, 0.0f});
        }
        drag_scroll(k);
        dl->ChannelsSetCurrent(0);
        const ImVec2 wp = ImGui::GetWindowPos();
        k.toast_avoid({wp.x, wp.y, w, shown_h});
        overlay_card(k, dl, wp, {wp.x + w, wp.y + shown_h}, k.s(tok::kRadiusCard));
        dl->ChannelsMerge();
        probe::add_rect("##transpose-card-rect", wp, {wp.x + w, wp.y + shown_h});
        if (tapped_outside(outside_, open_, f, wp, {wp.x + w, wp.y + shown_h})) {
            open_ = false;
        }
    }
    ImGui::End();
    if (!open_) {
        block_input("##transpose-card"); // sliding closed: it takes no input
    }
    ImGui::PopStyleVar();
}

void ShiftOfferCard::draw(Kit& k, SongPort& song, const Frame& f, float below_y, bool allowed) {
    const SongView& v = song.view();
    const etude::ShiftFits* fits = v.shift_fits;
    // An offer, the song's or the keys', waits while the song plays and shows when it is paused or
    // the run ends: it never sits over the falling notes. The keys' offer is about the keyboard,
    // not the song, so it needs no notes.
    const bool fits_ok = fits != nullptr && fits->notes > 0;
    const bool want = allowed && v.has_song && v.shift_offer &&
                      (v.shift_offer_from_keys || fits_ok) && !v.playing;
    if (want) {
        target_ = v.shift_offer_target;
        from_ = v.shift_offer_from;
        from_keys_ = v.shift_offer_from_keys;
    }
    shown_p_ = approach(shown_p_, want ? 1.0f : 0.0f, k.dt, tok::kMove);
    rect_ = {};
    if (shown_p_ <= 0.0f || (!from_keys_ && !fits_ok)) {
        strip_ = false;
        return;
    }
    if (from_keys_) {
        strip_ = false; // what the song leaves off is not what the offer is about
    }
    const int octave_move = (target_ - from_) / kOctave;
    // The popup rule: a wider window gets a wider card, larger words and taller buttons.
    const int step = tok::wide_step(f.display.x);
    const float hit = k.s(tok::kHit) * tok::popup_grow(step);
    const float u = k.u;
    // The answers share one row when they fit the card, else the last wraps.
    ChipOpts accept_o = popup_button(k, step, icon::kCheck, "Accept");
    accept_o.on = true;
    ChipOpts dismiss_o = popup_button(k, step, icon::kClose, "Dismiss");
    ChipOpts never_o = popup_button(k, step, nullptr, "Don't ask again");
    const float aw = std::max(chip_width(k, accept_o.icon, "Accept"), accept_o.width);
    const float dw = std::max(chip_width(k, dismiss_o.icon, "Dismiss"), dismiss_o.width);
    const float nw = std::max(chip_width(k, nullptr, "Don't ask again"), never_o.width);
    const float side = k.s(tok::kHitGap); // between two answers: the dead gap
    const float card_w = tok::popup_width(tok::kOfferW, step, f.display.x / u);
    const float inner_w = std::min(k.s(card_w), std::max(f.display.x - k.s(tok::kS5), 0.0f)) -
                          2.0f * k.s(tok::kS2);
    const bool one_row = aw + dw + nw + 2.0f * side <= inner_w;
    const OfferWords words =
        offer_words(k, from_keys_ ? nullptr : fits, {from_, target_, octave_move, step});
    const float words_w =
        std::max(1.0f, inner_w - (hit + k.s(tok::kS1)) - (from_keys_ ? 0.0f : hit + k.s(tok::kS1)));
    const float extra_h = offer_words_extra_h(k, words, words_w, hit);
    const float header_h = hit + extra_h;
    const TransposeCardPlan plan = plan_offer_card(
        f.display.x, below_y, f.keyboard_top, u, one_row ? 1 : 2, strip_, step, extra_h);
    const float gap = plan.gap; // between two rows
    const float t = ease_out(shown_p_);
    const float w = plan.w;
    const float x = (f.display.x - w) * 0.5f;
    const float y = below_y + (1.0f - t) * -k.s(tok::kS2);
    const float shown_h = std::max(0.0f, std::min(plan.max_h, plan.h));
    rect_ = {x, below_y, w, y - below_y + shown_h};
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t);
    if (begin_layer("##shift-offer", {x, y}, {w, shown_h}, true)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);
        const bool scrolls = plan.h > shown_h + 0.5f;
        const float scroll = scrolls ? ImGui::GetScrollY() : 0.0f;
        const float left = x + plan.pad;
        const float right = x + w - plan.pad;
        float row = y + plan.pad - scroll;

        // What is proposed, and what it leaves off the keyboard.
        {
            glyph(k, dl, icon::kHeight, {left + hit * 0.5f, row + header_h * 0.5f}, k.s(tok::kIcon),
                  col::kAccent);
            const float text_x = left + hit + k.s(tok::kS1);
            const float text_right = from_keys_ ? right : right - hit - k.s(tok::kS1);
            draw_offer_words(k, dl, words, {text_x, row, text_right, row + header_h});
            if (!from_keys_) {
                ChipOpts keys;
                keys.icon = icon::kPiano;
                keys.on = strip_;
                if (step > 0) {
                    keys.width = hit;
                    keys.hit_h = hit;
                    keys.face_h = k.s(tok::kFace) * tok::popup_grow(step);
                }
                if (chip(k, "##offer-keys", "", {right - hit, row + (header_h - hit) * 0.5f},
                         keys)) {
                    strip_ = !strip_;
                }
            }
            row += header_h + gap;
        }

        // The answers.
        {
            float cx = left;
            const auto place = [&](float cw) {
                if (cx + cw > right + 0.01f) {
                    cx = left;
                    row += hit + gap;
                }
                const ImVec2 at{cx, row};
                cx += cw + side;
                return at;
            };
            if (chip(k, "##offer-accept", "Accept", place(aw), accept_o)) {
                song.accept_shift_offer(k.now_ns);
                k.say(from_keys_ ? "The keys follow your keyboard" : "Shifted");
            }
            if (chip(k, "##offer-dismiss", "Dismiss", place(dw), dismiss_o)) {
                song.dismiss_shift_offer(k.now_ns);
            }
            if (chip(k, "##offer-never", "Don't ask again", place(nw), never_o)) {
                song.never_offer_shift(k.now_ns);
                k.say("Won't ask again for this song");
            }
            row += hit;
        }
        if (strip_) {
            const std::array<StripBar, 2> pair{StripBar{from_, 0, true},
                                               StripBar{target_, octave_move, false}};
            draw_strip(k, dl, {left, row + gap, right, row + gap + strip_height(2, u)}, *fits,
                       pair);
        }

        if (scrolls) {
            ImGui::SetCursorScreenPos({left, y + plan.h - scroll});
            ImGui::Dummy({1.0f, 0.0f});
        }
        drag_scroll(k);
        dl->ChannelsSetCurrent(0);
        const ImVec2 wp = ImGui::GetWindowPos();
        k.toast_avoid({wp.x, wp.y, w, shown_h});
        overlay_card(k, dl, wp, {wp.x + w, wp.y + shown_h}, k.s(tok::kRadiusCard));
        dl->ChannelsMerge();
        probe::add_rect("##shift-offer-rect", wp, {wp.x + w, wp.y + shown_h});
    }
    ImGui::End();
    if (!want) {
        block_input("##shift-offer");
    }
    ImGui::PopStyleVar();
}

} // namespace etude::app::ui
