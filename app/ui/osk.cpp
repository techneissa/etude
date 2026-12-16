// SPDX-License-Identifier: GPL-3.0-or-later
#include "osk.hpp"

#include "bar.hpp"
#include "etude/arabic_text.hpp"
#include "icon_audit.hpp"
#include "icons.hpp"
#include "kit_buttons.hpp"
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_motion.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "tap.hpp"
#include "tokens.hpp"
#include "tokens_osk.hpp"

#include <imgui_internal.h> // the IME request, BringWindowToDisplayFront

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <utility>

namespace etude::app::ui::osk {

namespace {
int g_modal_frame = -10;

// The desktop's own on-screen keyboard (Squeekboard on the Pi) shows whenever SDL text input is on,
// so while a finger owns the field, which has this app's keyboard, the backend is told no text is
// wanted. A computer key, or a mouse click, turns text input on again.
using SetImeFn = void (*)(ImGuiContext*, ImGuiViewport*, ImGuiPlatformImeData*);
SetImeFn g_backend_ime = nullptr;
ImGuiPlatformImeData g_ime_asked; // what the open field asked for
ImGuiViewport* g_ime_viewport = nullptr;
bool g_ime_withheld = false;
bool g_computer_key = false; // a computer key was pressed since a finger last landed

bool finger_owns_field() {
    return ImGui::GetIO().MouseSource == ImGuiMouseSource_TouchScreen && !g_computer_key;
}

void forward_ime(ImGuiContext* ctx) {
    ImGuiPlatformImeData sent = g_ime_asked;
    g_ime_withheld = finger_owns_field();
    if (g_ime_withheld) {
        sent.WantVisible = false;
        sent.WantTextInput = false;
    }
    g_backend_ime(ctx, g_ime_viewport, &sent);
}

void guarded_set_ime(ImGuiContext* ctx, ImGuiViewport* viewport, ImGuiPlatformImeData* data) {
    g_ime_asked = *data;
    g_ime_viewport = viewport;
    forward_ime(ctx);
}

// A key that types into a field (the keys ImGui reports while SDL text input is off).
bool typing_key_pressed() {
    for (int k = ImGuiKey_A; k <= ImGuiKey_Z; ++k) {
        if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(k), false)) {
            return true;
        }
    }
    for (int k = ImGuiKey_0; k <= ImGuiKey_9; ++k) {
        if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(k), false)) {
            return true;
        }
    }
    return ImGui::IsKeyPressed(ImGuiKey_Space, false) ||
           ImGui::IsKeyPressed(ImGuiKey_Backspace, false);
}
// Backspace: once as the finger lifts; held past the long-press time it repeats, and the lift after
// a repeat is no tap (the tap rule). `repeat_at` is when the next repeat is due (0: none yet). Call
// right after the key's item is made.
void backspace_key(Kit& k, bool tapped_now, double& repeat_at, std::string& text) {
    if (tapped_now) {
        erase_last(text);
    } else if (held_still() && ImGui::IsItemActive()) {
        if (repeat_at <= 0.0) {
            repeat_at = k.now;
        }
        if (k.now >= repeat_at) {
            erase_last(text);
            repeat_at = k.now + tok::kFast * 0.6;
        }
    } else if (!ImGui::IsItemActive()) {
        repeat_at = 0.0;
    }
}

} // namespace

bool modal_open() { return g_modal_frame + 1 >= ImGui::GetFrameCount(); }
void note_modal() { g_modal_frame = ImGui::GetFrameCount(); }

bool by_touch() { return ImGui::GetIO().MouseSource == ImGuiMouseSource_TouchScreen; }

void guard_text_input() {
    ImGuiPlatformIO& io = ImGui::GetPlatformIO();
    if (io.Platform_SetImeDataFn != guarded_set_ime) {
        g_backend_ime = io.Platform_SetImeDataFn;
        io.Platform_SetImeDataFn = g_backend_ime != nullptr ? guarded_set_ime : nullptr;
    }
}

void note_finger() { g_computer_key = false; }

void want_text() {
    GImGui->PlatformImeData.WantTextInput = true;
    GImGui->PlatformImeData.ViewportId = ImGui::GetMainViewport()->ID;
    if (typing_key_pressed()) {
        g_computer_key = true;
    }
    // The player's hand changed (a click, a key): ImGui's data did not, so it asks nothing again.
    if (g_backend_ime != nullptr && finger_owns_field() != g_ime_withheld) {
        forward_ime(GImGui);
    }
}

Typed feed_keyboard(std::string& text, const FieldRules& rules) {
    Typed t;
    ImGuiIO& io = ImGui::GetIO();
    for (int i = 0; i < io.InputQueueCharacters.Size; ++i) {
        const ImWchar c = io.InputQueueCharacters[i];
        if (c < 32) {
            continue;
        }
        char utf8[5] = {};
        ImTextCharToUtf8(utf8, c);
        type_text(text, utf8, rules);
        t.any = true;
    }
    io.InputQueueCharacters.resize(0);
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace, true)) {
        erase_last(text);
        t.any = true;
    }
    t.done = ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
             ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    t.cancel = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    return t;
}

// ---- The keys ---------------------------------------------------------------------------------

namespace {

// What a key shows on its face: its letter, word or glyph, placed by its ink and sized with the key.
void draw_key_face(Kit& k, ImDrawList* dl, const KeySpec& key, const char* id, const Box& face,
                   const ImVec4& ink, const KeyInk& ink_size, Layer layer, bool capital) {
    const ImVec2 c{face.cx(), face.cy()};
    const ImVec2 lo{face.x0, face.y0};
    const ImVec2 hi{face.x1, face.y1};
    switch (key.kind) {
    case KeyKind::Letter: {
        audit::note(id, lo, hi, InkKind::Target);
        char shown[4] = {};
        std::snprintf(shown, sizeof shown, "%s", key.text);
        if (capital) {
            shown[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(shown[0])));
        }
        label_at(k, dl, k.regular, ink_size.letter, face, LabelAlign::Centre, ink, shown);
        break;
    }
    case KeyKind::Backspace:
        audit::note(id, lo, hi);
        glyph(k, dl, icon::kBackspace, c, ink_size.icon, ink);
        break;
    case KeyKind::Layer:
        audit::note(id, lo, hi, InkKind::Target);
        label_at(k, dl, k.bold, ink_size.word, face, LabelAlign::Centre, ink,
                 layer == Layer::Symbols ? "ABC" : "123");
        break;
    case KeyKind::Space: {
        audit::note(id, lo, hi, InkKind::Target);
        const float bar = std::min(face.w() * 0.22f, ink_size.letter * 2.4f);
        dl->AddRectFilled({c.x - bar, c.y + k.s(tok::kS1)},
                          {c.x + bar, c.y + k.s(tok::kS1) + k.s(tok::kHairline) * 2.0f},
                          u32(with_alpha(ink, 0.4f)), k.s(tok::kHairline));
        break;
    }
    case KeyKind::Done:
        audit::note(id, lo, hi);
        glyph(k, dl, icon::kEnter, c, ink_size.icon, ink);
        break;
    case KeyKind::Shift:
        audit::note(id, lo, hi);
        glyph(k, dl, icon::kShift, c, ink_size.icon, ink);
        break;
    case KeyKind::Hide: {
        // A keyboard with a chevron under it, as one icon centred on the key.
        audit::note(id, lo, hi);
        const float s = ink_size.icon * 0.78f; // smaller than the other glyphs, most on big screens
        glyph(k, dl, icon::kKeyboardPlain, {c.x, c.y - s * 0.2f}, s * 0.9f, ink);
        glyph(k, dl, icon::kChevronDown, {c.x, c.y + s * 0.44f}, s * 0.6f, ink);
        break;
    }
    }
}

} // namespace

bool Keyboard::take_hide() { return std::exchange(hide_, false); }

float Keyboard::step(const Kit& k, bool want) {
    p_ = approach(p_, want ? 1.0f : 0.0f, k.dt, tok::kSheet);
    return ease_out(p_);
}

bool Keyboard::draw(Kit& k, const Box& box, float full, std::string& text, const FieldRules& rules,
                    bool numbers) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Opaque: what lies under it (the piano's keys, the page) must not show through the keys.
    ImVec4 ground = col::kSurface;
    ground.w = 1.0f;
    dl->AddRectFilled({box.x0, box.y0}, {box.x1, box.y1}, u32(ground));
    dl->AddLine({box.x0, box.y0}, {box.x1, box.y0}, u32(col::kHairline), k.s(tok::kHairline));
    k.toast_avoid({box.x0, box.y0, box.w(), box.h()});
    // The keys sit at their full size and slide in with the box.
    const Box keys{box.x0, box.y0, box.x1, box.y0 + full};
    const Layer layer = numbers ? Layer::Numbers : layer_;
    const std::span<const KeyRow> rows = keyboard_rows(layer);
    const float row_pitch =
        (keys.h() - 2.0f * osk_tok::kKeyPad * k.u_min) / static_cast<float>(rows.size());
    const KeyInk ink_size = key_ink(row_pitch, k.u);
    bool done_pressed = false;
    // Capitals on the letters page: Shift was tapped, or a name field is empty.
    const bool capital = layer == Layer::Letters &&
                         (shift_ == Shift::On || (shift_ == Shift::Auto && names_ && text.empty()));
    for (std::size_t r = 0; r < rows.size(); ++r) {
        for (std::size_t i = 0; i < rows[r].count; ++i) {
            const KeySpec& key = rows[r].keys[i];
            // The pad and the gap are real millimetres: a larger UI takes no key's room.
            const Box cell = keyboard_key(keys, k.u_min, layer, r, i);
            char id[48]; // "##key-" and two 20-digit numbers
            std::snprintf(id, sizeof id, "##key-%zu-%zu", r, i);
            // The key's face is its hit area: the cell less half the dead gap on each side.
            const Box face = keyboard_key_hit(cell, osk_tok::kKeyGap * k.u_min);
            ImGui::SetCursorScreenPos({face.x0, face.y0});
            const bool pressed = ImGui::InvisibleButton(id, {face.w(), face.h()});
            // A letter types when the finger lifts on the key it landed on (the tap rule), like
            // every control; backspace also repeats while it is held.
            const bool down = tapped(pressed);
            // A letter or the space the field would not take (it is full) is disabled.
            const bool types = key.kind == KeyKind::Letter || key.kind == KeyKind::Space;
            const bool refused = types && take(text, key.kind == KeyKind::Space ? " " : key.text,
                                               rules) != Take::Yes;
            const State st = item_state(k, key.kind == KeyKind::Shift && capital, true, refused);
            const bool done = key.kind == KeyKind::Done;
            draw_state(k, dl, id, face, face, st, done ? Idle::Accent : Idle::Fill);
            const ImVec4 ink = state_ink(st, done ? col::kAccentInk : col::kText, done);
            draw_key_face(k, dl, key, id, face, ink, ink_size, layer, capital);
            switch (key.kind) {
            case KeyKind::Letter:
                if (down && !refused) {
                    char typed[4] = {};
                    std::snprintf(typed, sizeof typed, "%s", key.text);
                    if (capital) {
                        typed[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(typed[0])));
                    }
                    type_text(text, typed, rules);
                    shift_ = Shift::Auto; // one letter, then Shift is off
                }
                break;
            case KeyKind::Shift:
                if (tapped(pressed)) {
                    shift_ = capital ? Shift::Off : Shift::On;
                }
                break;
            case KeyKind::Backspace:
                backspace_key(k, down, backspace_at_, text);
                break;
            case KeyKind::Layer:
                if (tapped(pressed)) {
                    layer_ = layer_ == Layer::Symbols ? Layer::Letters : Layer::Symbols;
                }
                break;
            case KeyKind::Space:
                if (down && !refused) {
                    type_text(text, " ", rules);
                }
                break;
            case KeyKind::Done:
                done_pressed = tapped(pressed);
                break;
            case KeyKind::Hide:
                if (tapped(pressed)) {
                    hide_ = true;
                }
                break;
            }
        }
    }
    // A drag that began on the keys and went down lowers them, as the Hide key does.
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 from = io.MouseClickedPos[0];
    if (io.MouseDown[0] && from.x >= box.x0 && from.x < box.x1 && from.y >= box.y0 &&
        from.y < box.y1 &&
        slides_down(io.MousePos.x - from.x, io.MousePos.y - from.y, k.s(tok::kHit))) {
        hide_ = true;
    }
    return done_pressed;
}

// ---- The field ---------------------------------------------------------------------------------

void field_text(Kit& k, ImDrawList* dl, const Box& slot, const std::string& text, const char* hint,
                bool caret, float size_pt) {
    const float size = k.s(size_pt > 0.0f ? size_pt : tok::kBody);
    float caret_x = slot.x0;
    if (!text.empty()) {
        const float tw = label_width(k.regular, size, text.c_str());
        // An Arabic name ends at its left: the caret stands there, and that end shows.
        const bool at_left = ends_at_left(text);
        const float shift = at_left ? 0.0f : std::max(0.0f, tw - slot.w());
        // A hairline of room on the left: a letter that starts on the edge (an A) is not cut by it.
        dl->PushClipRect({slot.x0 - k.s(tok::kHairline), slot.y0}, {slot.x1, slot.y1}, true);
        label_at(k, dl, k.regular, size, {slot.x0 - shift, slot.y0, slot.x1, slot.y1},
                 LabelAlign::Left, col::kText, text.c_str());
        dl->PopClipRect();
        caret_x = at_left ? slot.x0 - 2.0f * k.s(tok::kHairline) : slot.x0 + std::min(tw, slot.w());
    } else if (hint != nullptr &&
               widest_word(k.regular, label_size(k.s(tok::kCaption)), hint) <= slot.w()) {
        // A field too narrow for a word of the hint shows none.
        face_label(k, dl, k.regular, size, slot, LabelAlign::Left, col::kText3, hint);
    }
    if (caret) {
        const float x = caret_x + k.s(tok::kHairline);
        const float half = size * 0.55f;
        dl->AddLine({x, slot.cy() - half}, {x, slot.cy() + half}, u32(col::kAccent),
                    k.s(tok::kFocusRing));
    }
}

float clear_room(const Kit& k, bool has_text) {
    return has_text ? k.s(tok::kHit) + k.s(tok::kS1) + k.s(tok::kHitGap) : 0.0f;
}

bool field_clear(Kit& k, const char* id, const Box& field, std::string& text, bool* hovered) {
    if (text.empty()) {
        return false;
    }
    const float hit = k.s(tok::kHit);
    const Box area{field.x1 - k.s(tok::kS1) - hit, field.cy() - hit * 0.5f, field.x1 - k.s(tok::kS1),
                   field.cy() + hit * 0.5f};
    ImGui::SetCursorScreenPos({area.x0, area.y0});
    const bool pressed = ImGui::InvisibleButton(id, {area.w(), area.h()});
    if (hovered != nullptr) {
        *hovered = ImGui::IsItemHovered();
    }
    const State st = item_state(k, false);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float half = k.s(tok::kFace) * 0.35f;
    const Box face{area.cx() - half, area.cy() - half, area.cx() + half, area.cy() + half};
    // A red disc with a dark cross, as phones draw it in a text box.
    dl->AddCircleFilled({area.cx(), area.cy()}, half, u32(with_alpha(col::kDanger, 0.85f)));
    draw_state(k, dl, id, face, area, st, Idle::None, half);
    audit::note(id, {face.x0, face.y0}, {face.x1, face.y1});
    glyph(k, dl, icon::kClose, {area.cx(), area.cy()}, k.s(tok::kIconSm) * 0.8f, col::kAccentInk);
    if (tapped(pressed)) {
        text.clear();
        return true;
    }
    return false;
}

FieldPress field_press(const Kit& k, bool pressed) {
    const Press press = press_of(pressed);
    FieldPress out{press.tap, press.hold};
    // Its own flag, apart from press_of's, in the same window's storage.
    const ImGuiID key = ImGui::GetItemID() ^ 0x9e3779b9U;
    ImGuiStorage* store = ImGui::GetStateStorage();
    const bool fired = store->GetBool(key, false);
    if (ImGui::IsItemActive()) {
        const ImGuiIO& io = ImGui::GetIO();
        const ImVec2 from = io.MouseClickedPos[0];
        const float drift = std::hypot(io.MousePos.x - from.x, io.MousePos.y - from.y);
        if (!fired && io.MouseDownDuration[0] > tok::kLongPress && drift <= k.s(tok::kHit) * 0.5f) {
            out.hold = true;
            store->SetBool(key, true);
        }
    } else if (fired) {
        store->SetBool(key, false);
    }
    return out;
}

// ---- Undo and Redo -----------------------------------------------------------------------------

void FieldEdits::follow(bool open, int which) {
    if (open && open_ && which == which_) {
        return;
    }
    open_ = open;
    which_ = open ? which : -1;
    started_ = false;
    shown_ = false;
}

void FieldEdits::observe(const std::string& text) {
    if (!open_) {
        return;
    }
    if (!started_) {
        history_.start(text);
        started_ = true;
        return;
    }
    if (text != history_.now()) {
        shown_ = false; // typing goes on: the popover is done
    }
    history_.observe(text);
}

void FieldEdits::press(bool hold, const Box& field) {
    if (hold && open_) {
        shown_ = true;
        field_ = field;
        outside_ = OutsideTap{};
    }
}

void FieldEdits::draw(Kit& k, std::string& text, const Box& bounds, bool own_layer) {
    p_ = approach(p_, shown_ ? 1.0f : 0.0f, k.dt, tok::kMove);
    if (p_ <= 0.0f) {
        return;
    }
    const float t = ease_out(p_);
    // The card is a hit area and the dead gap of a control above and below it tall, so the buttons
    // keep their gap to what lies beside the card; the same room goes on each side of the faces
    // and between them.
    const float h = k.s(tok::kHit) + 2.0f * k.s(tok::kHitGap);
    const float pad = (h - k.s(tok::kFace)) * 0.5f;
    const float undo_w = chip_width(k, icon::kUndo, "Undo");
    const float redo_w = chip_width(k, icon::kRedo, "Redo");
    const float w = 2.0f * pad + undo_w + pad + redo_w;
    const Box card = edits_popover_box(field_, bounds, w, h, k.s(tok::kS1));
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, t);
    // A window of its own, so the press goes to the popover and never to a control drawn under it
    // (within one window the first control under the finger takes it). Over a screen whose lists
    // are windows too it is a window of the whole app, brought to the front; in a card it is a
    // child of the card's window.
    if (own_layer) {
        begin_layer("##field-edits", {card.x0, card.y0}, {card.w(), card.h()});
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    } else {
        ImGui::PushID(this);
        ImGui::SetCursorScreenPos({card.x0, card.y0});
        // Fading out, it takes no tap.
        ImGui::BeginChild("##field-edits", {card.w(), card.h()}, ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                              ImGuiWindowFlags_NoScrollWithMouse |
                              (shown_ ? 0 : ImGuiWindowFlags_NoMouseInputs));
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 fill = col::kRaised;
    fill.w = 1.0f; // opaque: what lies under it must not show through
    overlay_card(k, dl, {card.x0, card.y0}, {card.x1, card.y1}, k.s(tok::kRadiusCard), fill);
    k.toast_avoid({card.x0, card.y0, card.w(), card.h()});
    const float top = card.y0 + k.s(tok::kHitGap);
    ChipOpts undo_o;
    undo_o.icon = icon::kUndo;
    undo_o.live = history_.can_undo();
    undo_o.disabled = !undo_o.live;
    undo_o.squared = true;
    ChipOpts redo_o;
    redo_o.icon = icon::kRedo;
    redo_o.live = history_.can_redo();
    redo_o.disabled = !redo_o.live;
    redo_o.squared = true;
    bool picked = false;
    if (chip(k, "##field-undo", "Undo", {card.x0 + pad, top}, undo_o)) {
        history_.undo(text);
        picked = true;
    }
    if (chip(k, "##field-redo", "Redo", {card.x0 + pad + undo_w + pad, top}, redo_o)) {
        history_.redo(text);
        picked = true;
    }
    if (own_layer) {
        ImGui::End();
    } else {
        ImGui::EndChild();
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    // A tap elsewhere closes it (never the release that opened it).
    if (picked || outside_.away(shown_, {card.x0, card.y0}, {card.x1, card.y1})) {
        shown_ = false;
    }
    if (own_layer && !shown_) {
        block_input("##field-edits"); // fading out: it takes no tap
    }
}

// ---- The name card -----------------------------------------------------------------------------

NameDrawn draw_name_card(Kit& k, const Box& area, float keys_top, std::string& text,
                         const NameCard& c) {
    NameDrawn out;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float title_w = label_width(k.bold, k.s(tok::kLabel), c.title);
    NameCardSpec spec;
    spec.quick = static_cast<int>(c.quick.size());
    spec.own = c.own != nullptr;
    spec.width = c.width;
    spec.top = c.top;
    spec.above = c.above;
    const NameCardPlan p = plan_name_card(area, k.u, keys_top, spec, title_w, k.u_min);
    out.card = p.card;
    k.cover_top_row = k.cover_top_row || (p.squeezed && p.card.y0 < k.top_row_bottom);
    sheet_card(k, dl, {p.card.x0, p.card.y0}, {p.card.x1, p.card.y1}, k.s(tok::kRadiusSheet),
               c.fill);
    k.toast_avoid({p.card.x0, p.card.y0, p.card.w(), p.card.h()});
    if (p.compact) {
        label_at(k, dl, k.bold, k.s(tok::kLabel), p.title, LabelAlign::Left, col::kText, c.title);
    } else {
        text_at(k, dl, k.bold, k.s(tok::kTitle), {p.title.x0, p.title.y0}, col::kText, c.title);
    }
    // The field: a tap on it with a finger raises the keyboard.
    {
        ImGui::SetCursorScreenPos({p.field.x0, p.field.y0});
        const float room = clear_room(k, !text.empty());
        const bool pressed = ImGui::InvisibleButton("##name-field", {p.field.w() - room, p.field.h()});
        const FieldPress press = field_press(k, pressed);
        out.field_tapped = press.tap;
        if (c.edits != nullptr) {
            c.edits->press(press.hold, p.field);
        }
        State st = item_state(k, false);
        st.focus = st.focus || c.focused;
        draw_state(k, dl, "##name-field", p.field, p.field, st, Idle::Fill);
        audit::note("##name-field", {p.field.x0, p.field.y0}, {p.field.x1, p.field.y1},
                    InkKind::Target);
        field_text(k, dl,
                   {p.field.x0 + k.s(tok::kS3), p.field.y0,
                    p.field.x1 - std::max(k.s(tok::kS3), room), p.field.y1},
                   text, nullptr, c.focused);
        field_clear(k, "##name-clear", p.field, text);
    }
    // While Undo and Redo are up, the buttons of the card are under them: they take no touch.
    const bool covered = c.edits != nullptr && c.edits->shown();
    const bool was_quiet = audit::quiet();
    ImGui::BeginDisabled(covered);
    audit::set_quiet(was_quiet || covered);
    for (int i = 0; p.quick && i < spec.quick; ++i) {
        const Box cell = quick_name_cell(p.chips, k.u, p.chip_gap, static_cast<std::size_t>(i));
        char id[24];
        std::snprintf(id, sizeof id, "##quick-%d", i);
        ChipOpts o;
        o.width = cell.w();
        if (chip(k, id, c.quick[static_cast<std::size_t>(i)], {cell.x0, cell.y0}, o)) {
            text.assign(c.quick[static_cast<std::size_t>(i)]);
        }
    }
    if (p.compact) {
        // Cancel is a cross beside the field, Save the card's right end.
        const ImVec2 cc{p.cancel.cx(), p.cancel.cy()};
        ImGui::SetCursorScreenPos({p.cancel.x0, p.cancel.y0});
        if (ImGui::InvisibleButton("##name-cancel", {p.cancel.w(), p.cancel.h()})) {
            out.result = NameResult::Cancel;
        }
        const State st = item_state(k, false);
        const float half = std::min(k.s(tok::kFace), p.cancel.h()) * 0.5f;
        const Box face{cc.x - half, cc.y - half, cc.x + half, cc.y + half};
        draw_state(k, dl, "##name-cancel", face, p.cancel, st, Idle::Fill, half);
        audit::note("##name-cancel", {face.x0, face.y0}, {face.x1, face.y1});
        glyph(k, dl, icon::kClose, cc, k.s(tok::kIconSm), state_ink(st, col::kText));
    } else {
        if (c.own != nullptr &&
            action_button(k, "##name-own", icon::kReset, c.own, {p.own.x0, p.own.y0},
                          {p.own.w(), p.own.h()}, c.own_enabled)) {
            out.result = NameResult::Own;
        }
        if (action_button(k, "##name-cancel", icon::kClose, "Cancel", {p.cancel.x0, p.cancel.y0},
                          {p.cancel.w(), p.cancel.h()}, true)) {
            out.result = NameResult::Cancel;
        }
    }
    if (action_button(k, "##name-save", icon::kCheck, "Save", {p.save.x0, p.save.y0},
                      {p.save.w(), p.save.h()}, c.can_save, true)) {
        out.result = NameResult::Save;
    }
    ImGui::EndDisabled();
    audit::set_quiet(was_quiet);
    if (c.edits != nullptr) {
        c.edits->draw(k, text, {area.x0, area.y0, area.x1, keys_top});
    }
    return out;
}

// ---- The dialog --------------------------------------------------------------------------------

void NameDialog::open(std::string_view text, bool by_touch_now, bool has_quick) {
    requested_ = true;
    closing_ = false;
    set_field_open(owner_, true); // before the next event: the dialog keeps typing and touches
    text_ = cut_utf8(text, rules_.max_bytes);
    // A finger raises the keyboard at once; with one-tap names to pick from, the field waits for
    // a tap, so the names stay in view until the player chooses to type.
    focused_ = !(by_touch_now && has_quick);
    keys_ = by_touch_now && focused_;
    keyboard_.reset(true);
    ++generation_;
}

NameResult NameDialog::draw(Kit& k, const char* popup_id, const NameCard& card_in) {
    if (requested_) {
        ImGui::OpenPopup(popup_id);
        requested_ = false;
        open_ = true;
    }
    if (!open_) {
        closing_ = false;
        return NameResult::None;
    }
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({0.0f, 0.0f});
    ImGui::SetNextWindowSize(display);
    constexpr ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoScrollbar;
    if (!ImGui::BeginPopupModal(popup_id, nullptr, kFlags)) {
        open_ = false;
        closing_ = false;
        set_field_open(owner_, false);
        return NameResult::Cancel;
    }
    if (closing_) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        open_ = false;
        closing_ = false;
        set_field_open(owner_, false);
        return NameResult::None;
    }
    g_modal_frame = ImGui::GetFrameCount();
    const bool was_quiet = audit::quiet();
    audit::set_quiet(false);
    // Under the top row, whose status text is drawn over every window.
    const Box area{0.0f, k.top_row_bottom, display.x, display.y};
    NameCard card = card_in;
    card.above = k.top_row_bottom;
    card.edits = &edits_;
    want_text();
    const Typed typed = feed_keyboard(text_, rules_);
    edits_.follow(true, generation_);
    edits_.observe(text_);
    if (typed.any) {
        // A computer keyboard is in use: the on-screen one steps aside.
        focused_ = true;
        keys_ = false;
    }
    card.focused = focused_;
    // The keyboard leaves room for the card's one-row form at least, which may reach over the top
    // row where the window is short.
    const float full = name_keyboard_height(display.x, display.y, k.u, k.u_min);
    const float up = keyboard_.step(k, keys_);
    const float shown = full * up;
    const float keys_top = keys_ ? area.y1 - full : area.y1 - shown;
    NameDrawn drawn = draw_name_card(k, area, keys_top, text_, card);
    if (drawn.field_tapped) {
        focused_ = true;
        keys_ = by_touch();
        keyboard_.reset(true);
    }
    bool kb_done = false;
    if (shown > 0.0f) {
        kb_done =
            keyboard_.draw(k, {area.x0, area.y1 - shown, area.x1, area.y1}, full, text_, rules_);
        if (keyboard_.take_hide()) {
            keys_ = false;
        }
    }
    NameResult r = drawn.result;
    if (r == NameResult::None && (typed.done || kb_done) && card.can_save) {
        r = NameResult::Save;
    }
    if (r == NameResult::None && typed.cancel) {
        r = NameResult::Cancel;
    }
    if (r == NameResult::Save || r == NameResult::Cancel) {
        ImGui::CloseCurrentPopup();
        open_ = false;
        set_field_open(owner_, false);
    }
    audit::set_quiet(was_quiet);
    ImGui::EndPopup();
    return r;
}

} // namespace etude::app::ui::osk
