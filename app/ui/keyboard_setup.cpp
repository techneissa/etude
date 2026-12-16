// SPDX-License-Identifier: GPL-3.0-or-later
#include "keyboard_setup.hpp"

#include "icon_audit.hpp"
#include "icons.hpp"
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_label_stack.hpp"
#include "kit_motion.hpp"
#include "kit_press.hpp"
#include "kit_rows.hpp"
#include "kit_scroll.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "tokens.hpp"
#include "tokens_popup.hpp"

#include "etude/keyboard.hpp"
#include "etude/pitch.hpp"
#include "etude/session_state.hpp"
#include "etude/shift_offer.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace etude::app::ui {

namespace {

// The key counts Settings > Input's Keys row offers, with the range each stands for.
constexpr std::array<KeyRange, 4> kSizes = {kRange88, kRange76, kRange61, kRange49};
constexpr std::array<const char*, 4> kSizeWords = {"88", "76", "61", "49"};
constexpr float kKeyAspect = 5.0f; // a white key's height over its width, as on a real keyboard

// The keyboard at its range, with its end notes named under it and the key count between them.
float keys_height(const Kit& k, bool short_keys) {
    return k.s(short_keys ? tok::kSetupKeysShortH : tok::kSetupKeysH);
}

// The height of the drawn keyboard with its names under it, and the gap to the rows.
float keys_block(const Kit& k, bool short_keys) {
    return keys_height(k, short_keys) + k.s(tok::kS1) + k.s(tok::kCaption) * 1.3f + k.s(tok::kS3);
}

float draw_keys(Kit& k, ImDrawList* dl, const KeyboardSetupView& v, float x0, float y0, float w,
                bool short_keys) {
    const KeyboardLayout layout(v.range);
    const int whites = std::max(1, layout.white_key_count());
    const float max_h = keys_height(k, short_keys);
    const float key_w = std::min(w / static_cast<float>(whites), max_h / kKeyAspect);
    const float kb_w = key_w * static_cast<float>(whites);
    const float kb_h = key_w * kKeyAspect; // never stretched taller than a real key
    const float left = x0 + (w - kb_w) * 0.5f;
    const KeyRange r = layout.range();
    const ImU32 white = u32(with_alpha(col::kText, 0.88f));
    const ImU32 edge = u32(with_alpha(col::kScreenBg, 0.55f));
    const ImU32 black = u32(col::kScreenBg);
    const float hair = std::max(1.0f, k.s(tok::kHairline));
    for (int note = r.lowest; note <= r.highest; ++note) {
        const KeyRect key = layout.key(note);
        if (key.black) {
            continue;
        }
        const float a = left + key.x * kb_w;
        dl->AddRectFilled({a, y0}, {a + key.width * kb_w, y0 + kb_h}, white);
        dl->AddRect({a, y0}, {a + key.width * kb_w, y0 + kb_h}, edge, 0.0f, 0, hair);
    }
    for (int note = r.lowest; note <= r.highest; ++note) {
        const KeyRect key = layout.key(note);
        if (!key.black) {
            continue;
        }
        const float a = left + key.x * kb_w;
        dl->AddRectFilled({a, y0}, {a + key.width * kb_w, y0 + kb_h * kBlackKeyLengthShare}, black);
    }
    // Names under it: the lowest and the highest note, and how many keys between.
    const float size = k.s(tok::kCaption);
    const float line = size * 1.3f;
    const float ny = y0 + max_h + k.s(tok::kS1);
    const std::string low = note_name(r.lowest, false, v.octave_offset);
    const std::string high = note_name(r.highest, false, v.octave_offset);
    const std::string count = std::to_string(r.key_count()) + " keys";
    label_at(k, dl, k.bold, size, {left, ny, left + kb_w, ny + line}, LabelAlign::Left, col::kText,
             low.c_str());
    label_at(k, dl, k.bold, size, {left, ny, left + kb_w, ny + line}, LabelAlign::Right, col::kText,
             high.c_str());
    label_at(k, dl, k.regular, size, {left, ny, left + kb_w, ny + line}, LabelAlign::Centre,
             col::kText2, count.c_str());
    return ny + line;
}

// One chip of a row, as wide as its words (never under the hit size). Returns where the next one
// goes, a dead gap on.
float row_chip(Kit& k, const char* scope, const char* name, const char* text, float x, float y,
               ChipOpts o, bool* picked) {
    char id[64];
    std::snprintf(id, sizeof id, "##%s-%s", scope, name);
    o.fixed = true;
    o.width = std::max(k.s(tok::kHit), chip_width(k, o.icon, text));
    *picked = chip(k, id, text, {x, y}, o);
    return x + o.width + k.s(tok::kHitGap);
}

// The table's models by maker: each name once, in name order, the maker the name's first word.
struct MakerGroup {
    std::string maker;
    std::vector<const KeyboardProfile*> models;
};

const std::vector<MakerGroup>& maker_groups() {
    static const std::vector<MakerGroup> groups = [] {
        std::vector<const KeyboardProfile*> all;
        for (const KeyboardProfile& p : builtin_keyboard_profiles()) {
            if (std::none_of(all.begin(), all.end(),
                             [&](const KeyboardProfile* q) { return q->name == p.name; })) {
                all.push_back(&p);
            }
        }
        std::sort(all.begin(), all.end(), [](const KeyboardProfile* a, const KeyboardProfile* b) {
            return a->name < b->name;
        });
        std::vector<MakerGroup> out;
        for (const KeyboardProfile* p : all) {
            std::string maker(p->name.substr(0, p->name.find(' ')));
            if (out.empty() || out.back().maker != maker) {
                out.push_back({std::move(maker), {}});
            }
            out.back().models.push_back(p);
        }
        return out;
    }();
    return groups;
}

// The model's name without its maker (the whole name when it is one word).
std::string model_name(const MakerGroup& g, const KeyboardProfile& p) {
    const std::string name(p.name);
    return name.size() > g.maker.size() + 1 ? name.substr(g.maker.size() + 1) : name;
}

float label_column(const Kit& k) {
    float w = 0.0f;
    for (const char* text : {"Keys", "Model", "Octave Shift", "Input"}) {
        w = std::max(w, label_width(k.regular, k.s(tok::kLabel), text));
    }
    w = std::max(w, label_width(k.regular, k.s(tok::kCaption), "This session only"));
    return w + k.s(tok::kS3);
}

} // namespace

const char* octave_shift_words(int octaves, char* out, std::size_t n) {
    if (octaves == 0) {
        std::snprintf(out, n, "Normal");
    } else {
        std::snprintf(out, n, "%s %d", octaves > 0 ? "Up" : "Down", std::abs(octaves));
    }
    return out;
}

float keyboard_setup_height(const Kit& k, const KeyboardSetupPlan& plan) {
    const int n = std::clamp(plan.rows, 1, kSetupRowsMax) + (plan.model_row ? 1 : 0);
    return keys_block(k, plan.short_keys) + static_cast<float>(n) * (k.s(tok::kHit) + k.s(tok::kHitGap)) -
           k.s(tok::kHitGap);
}

KeyboardSetupPlan plan_keyboard_setup(const Kit& k, float room, bool allow_model) {
    for (int rows = kSetupRowsMax; rows >= 1; --rows) {
        for (const bool model : {allow_model, false}) {
            for (const bool short_keys : {false, true}) {
                const KeyboardSetupPlan plan{rows, short_keys, model};
                if (keyboard_setup_height(k, plan) <= room) {
                    return plan;
                }
            }
            if (!allow_model) {
                break;
            }
        }
    }
    return {1, true, false};
}

std::string keyboard_choice_words(const SessionState& session) {
    switch (session.keyboard) {
    case KeyboardChoice::Auto:
        return "Auto";
    case KeyboardChoice::Manual:
        return "Manual";
    case KeyboardChoice::Profile:
        return session.keyboard_name;
    }
    return "Auto";
}

bool keyboard_choice_list(Kit& k, UiModel& model, bool bring_into_view) {
    SessionState& s = model.session;
    bool picked = false;
    ImGui::PushID("##keyboard-choice");
    // The scroll stops where the chosen row is drawn, a little below the window's top.
    const auto show = [&](bool on) {
        if (on && bring_into_view) {
            ImGui::SetScrollHereY(0.3f);
        }
    };
    show(s.keyboard == KeyboardChoice::Auto);
    if (radio_row(k, "Auto", nullptr, s.keyboard == KeyboardChoice::Auto)) {
        s.keyboard = KeyboardChoice::Auto;
        picked = true;
    }
    for (const MakerGroup& g : maker_groups()) {
        section(k, g.maker.c_str());
        for (const KeyboardProfile* p : g.models) {
            ImGui::PushID(p->name.data());
            const std::string label = model_name(g, *p);
            const bool on = s.keyboard == KeyboardChoice::Profile && s.keyboard_name == p->name;
            show(on);
            if (radio_row(k, label.c_str(), nullptr, on)) {
                s.keyboard = KeyboardChoice::Profile;
                s.keyboard_name = std::string(p->name);
                s.keyboard_lowest = p->range.lowest;
                s.keyboard_highest = p->range.highest;
                picked = true;
            }
            ImGui::PopID();
        }
    }
    show(s.keyboard == KeyboardChoice::Manual);
    if (radio_row(k, "Manual", nullptr, s.keyboard == KeyboardChoice::Manual)) {
        s.keyboard = KeyboardChoice::Manual;
        picked = true;
    }
    ImGui::PopID();
    return picked;
}

void keyboard_setup(Kit& k, UiModel& model, const KeyboardSetupView& v, ImVec2 pos, float w,
                    const KeyboardSetupPlan& plan, const char* scope, bool* model_tapped) {
    const int rows = plan.rows;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    draw_keys(k, dl, v, pos.x, pos.y, w, plan.short_keys);
    const float hit = k.s(tok::kHit);
    float y = pos.y + keys_block(k, plan.short_keys);
    const float lw = label_column(k);
    const float cx = pos.x + lw;
    const float label_pt = k.s(tok::kLabel);
    SessionState& s = model.session;
    AppSettings& app = model.app;
    bool picked = false;

    // Keys: Auto follows the keyboard the app recognised; a count is the player's own.
    {
        label_at(k, dl, k.regular, label_pt, {pos.x, y, cx, y + hit}, LabelAlign::Left, col::kText2,
                 "Keys");
        ChipOpts o;
        // Auto: the size follows the recognised model (a model picked from the list is one).
        o.on = s.keyboard != KeyboardChoice::Manual;
        float x = row_chip(k, scope, "keys-auto", "Auto", cx, y, o, &picked);
        if (picked) {
            s.keyboard = KeyboardChoice::Auto;
        }
        for (std::size_t i = 0; i < kSizes.size(); ++i) {
            ChipOpts c;
            c.on = s.keyboard == KeyboardChoice::Manual && s.keyboard_lowest == kSizes[i].lowest &&
                   s.keyboard_highest == kSizes[i].highest;
            char name[16];
            std::snprintf(name, sizeof name, "keys-%s", kSizeWords[i]);
            x = row_chip(k, scope, name, kSizeWords[i], x, y, c, &picked);
            if (picked) {
                s.keyboard = KeyboardChoice::Manual;
                s.keyboard_lowest = kSizes[i].lowest;
                s.keyboard_highest = kSizes[i].highest;
            }
        }
    }
    y += hit + k.s(tok::kHitGap);

    // Model: the keyboard's name, a tap opens the list of models.
    if (plan.model_row) {
        label_at(k, dl, k.regular, label_pt, {pos.x, y, cx, y + hit}, LabelAlign::Left, col::kText2,
                 "Model");
        ChipOpts o;
        o.trail = icon::kChevron;
        const std::string words = keyboard_choice_words(s);
        char id[64];
        std::snprintf(id, sizeof id, "##%s-model", scope);
        o.fixed = true;
        o.width = std::max(k.s(tok::kHit), std::min(chip_width(k, nullptr, words, o.trail),
                                                    pos.x + w - cx));
        if (chip(k, id, words, {cx, y}, o) && model_tapped != nullptr) {
            *model_tapped = true;
        }
        y += hit + k.s(tok::kHitGap);
    }
    if (rows < 2) {
        return;
    }

    // Octave shift: for this session only, the keyboard's own octave button told to the app.
    {
        const StackLine top{k.regular, label_pt, col::kText2, "Octave Shift"};
        const StackLine bottom{k.regular, k.s(tok::kCaption), col::kText3, "This session only"};
        label_stack(k, dl, {pos.x, y, cx, y + hit}, top, &bottom);
        ChipOpts minus;
        minus.icon = icon::kMinus;
        minus.disabled = !v.can_shift_down;
        minus.live = v.can_shift_down;
        float x = row_chip(k, scope, "octave-down", "", cx, y, minus, &picked);
        if (picked) {
            k.keyboard_shift_asked -= 1;
        }
        char words[16];
        octave_shift_words(v.shift_octaves, words, sizeof words);
        const float word_w = std::max(label_width(k.bold, label_pt, "Down 3"),
                                      label_width(k.bold, label_pt, words)) + k.s(tok::kS2);
        label_at(k, dl, k.bold, label_pt, {x, y, x + word_w, y + hit}, LabelAlign::Centre,
                 v.shift_octaves == 0 ? col::kText2 : col::kText, words);
        x += word_w + k.s(tok::kHitGap);
        ChipOpts plus;
        plus.icon = icon::kPlus;
        plus.disabled = !v.can_shift_up;
        plus.live = v.can_shift_up;
        row_chip(k, scope, "octave-up", "", x, y, plus, &picked);
        if (picked) {
            k.keyboard_shift_asked += 1;
        }
    }
    y += hit + k.s(tok::kHitGap);
    if (rows < 3) {
        return;
    }

    // Input: the plugged-in MIDI keyboard (Auto, or the port Settings > Input named) or only the
    // on-screen keys.
    {
        label_at(k, dl, k.regular, label_pt, {pos.x, y, cx, y + hit}, LabelAlign::Left, col::kText2,
                 "Input");
        const bool screen_only = app.midi_in_port == kOnScreenKeysOnly;
        ChipOpts midi;
        midi.on = !screen_only;
        const float x = row_chip(k, scope, "input-midi", "Keyboard", cx, y, midi, &picked);
        if (picked && screen_only) {
            app.midi_in_port.clear();
            k.say("MIDI input: Auto");
        }
        ChipOpts keys;
        keys.on = screen_only;
        row_chip(k, scope, "input-screen", "On-Screen Keys", x, y, keys, &picked);
        if (picked && !screen_only) {
            app.midi_in_port = std::string(kOnScreenKeysOnly);
            k.say("MIDI input: on-screen keys only");
        }
    }
}

float KeyboardControl::pad(const Kit& k) { return k.s(tok::kS2); }

bool KeyboardControl::control(Kit& k, const Frame& f, const Box& label, bool live, bool wrapped) {
    const float pad_w = pad(k);
    const float hit = std::ceil(k.s(tok::kHit));
    const float row_h = f.row_max.y - f.row_min.y;
    const float w = std::ceil(std::max(label.w() + 2.0f * pad_w, hit));
    const float x = std::round(label.x0 - pad_w);
    const float y = std::round(f.row_min.y + std::max(0.0f, (row_h - hit) * 0.5f));
    if (!begin_layer("##keyboard-control-layer", {x, y}, {w, hit})) {
        ImGui::End();
        area_ = {};
        return false;
    }
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    pill_x_ = x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Box area{x, y, x + w, y + hit};
    area_ = area;
    const float face_h = k.s(tok::kFace);
    const bool pressed = press_area(k, "##keyboard-control", area);
    const State st = item_state(k, open_, live);
    const Box face{x, y + (hit - face_h) * 0.5f, x + w, y + (hit + face_h) * 0.5f};
    draw_state(k, dl, "##keyboard-control", face, area, st, wrapped ? Idle::None : Idle::Fill,
               face_h * 0.5f);
    audit::note("##keyboard-control", {face.x0, face.y0}, {face.x1, face.y1}, InkKind::Target);
    ImGui::End();
    if (live && tapped(pressed)) {
        open_ = !open_;
    }
    return true;
}

void KeyboardControl::popover(Kit& k, UiModel& model, const Frame& f,
                              const KeyboardSetupView& view) {
    open_p_ = approach(open_p_, open_ ? 1.0f : 0.0f, k.dt, tok::kMove);
    if (open_p_ <= 0.0f) {
        return;
    }
    const float t = ease_out(open_p_);
    const float pad = k.s(tok::kS3);
    const float w = std::min(k.s(tok::kSetupPopW), f.display.x - 2.0f * k.s(tok::kS2));
    const float x = std::clamp(pill_x_, k.s(tok::kS2), std::max(k.s(tok::kS2), f.display.x - w - k.s(tok::kS2)));
    // Under the section band when it hangs from the row, as the bar's popovers.
    const float top = std::max(f.row_max.y, f.band_bottom) + k.s(tok::kS1);
    const float room = f.keyboard_top - k.s(tok::kS2) - top - 2.0f * pad;
    const KeyboardSetupPlan plan = plan_keyboard_setup(k, room, true);
    // The model list takes the card's whole room and scrolls.
    const float h = (list_open_ ? std::max(room, k.s(tok::kHit)) : keyboard_setup_height(k, plan)) +
                    2.0f * pad;
    const float slide = (1.0f - t) * -k.s(tok::kS2);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {pad, pad});
    if (begin_layer("##keyboard-card", {x, top + slide}, {w, h}, list_open_)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);
        const ImVec2 wp = ImGui::GetWindowPos();
        if (list_open_) {
            if (keyboard_choice_list(k, model, list_fresh_)) {
                list_open_ = false;
            }
            list_fresh_ = false;
            drag_scroll(k);
        } else {
            bool model_tapped = false;
            keyboard_setup(k, model, view, {wp.x + pad, wp.y + pad}, w - 2.0f * pad, plan, "pop",
                           &model_tapped);
            list_open_ = model_tapped;
            list_fresh_ = model_tapped;
        }
        dl->ChannelsSetCurrent(0);
        const ImVec2 lo{wp.x, wp.y};
        const ImVec2 hi{wp.x + w, wp.y + h};
        k.toast_avoid({lo.x, lo.y, w, h});
        overlay_card(k, dl, lo, hi, k.s(tok::kRadiusCard));
        dl->ChannelsMerge();
        if (tapped_outside(outside_, open_, f, lo, hi)) {
            open_ = false;
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    if (!open_) {
        list_open_ = false;
        block_input("##keyboard-card");
    }
    ImGui::PopStyleVar();
}

} // namespace etude::app::ui
