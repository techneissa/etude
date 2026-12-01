// SPDX-License-Identifier: GPL-3.0-or-later
#include "kit_internal.hpp"

#include "info_toggle.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "tokens.hpp"
#include "touch_rules.hpp"

#include <string>

namespace etude::app::ui {

RowTap row_tap(Kit& k, const char* id, const Box& row, const Box* info) {
    RowTap out;
    const auto part = [&](const char* name, const Box& b) {
        if (!(b.w() > 0.0f)) {
            return;
        }
        ImGui::SetCursorScreenPos({b.x0, b.y0});
        out.pressed = ImGui::InvisibleButton(name, {b.w(), b.h()}) || out.pressed;
        const State s = item_state(k, false);
        out.state.hover = out.state.hover || s.hover;
        out.state.pressed = std::max(out.state.pressed, s.pressed);
        out.state.focus = out.state.focus || s.focus;
    };
    const RowTapParts parts = row_tap_parts(row, info, k.s(tok::kHitGap));
    part(id, parts.part[0]);
    if (parts.count > 1) {
        std::string second = id;
        second += "-r";
        part(second.c_str(), parts.part[1]);
    }
    return out;
}

WrappedLabel wrap_label(ImFont* font, float size, std::string_view label, float room) {
    WrappedLabel out;
    out.lines = &wrapped_lines(font, size, label, room);
    out.width = widest_line(font, size, *out.lines);
    out.height = lines_height(size, out.lines->size());
    return out;
}

bool info_button(Kit& k, const char* text, ImVec2 centre, const char* icon_glyph, const ImVec4* ink,
                 float glyph_size, float hit_up, const InfoArt* art) {
    const char* name = art != nullptr && art->id != nullptr ? art->id : "##info";
    // The label's width and the row's height are fractional, so the button's centre is too; the
    // face and the glyph (whose pen is a whole pixel) are placed from a whole-pixel centre, so
    // the face is not half a pixel off the ink.
    centre = {std::round(centre.x), std::round(centre.y)};
    const float hit = k.s(tok::kHit);
    const float hit_cy = centre.y - hit_up;
    ImGui::SetCursorScreenPos({centre.x - hit * 0.5f, hit_cy - hit * 0.5f});
    ImGui::PushID(text);
    const bool pressed = ImGui::InvisibleButton(name, {hit, hit});
    const ImGuiID id = ImGui::GetItemID();
    // A press that lands on an (i) is that (i)'s tap in the making: the frame's close-on-press
    // (`finish_frame`) leaves the bubble to the release, which opens, closes or switches it.
    if (pressed || ImGui::IsItemActive()) {
        k.info_seen = true;
    }
    const bool open = k.info_id == id;
    // An ink given is the button's own colour in every state: open, it lights its face in a faint
    // tint of that colour (the tint's fill, no accent line) and the glyph stays in it.
    const State st = item_state(k, open, true, false, ink);
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float half = k.s(tok::kChip) * 0.5f;
    const Box face{centre.x - half, centre.y - half, centre.x + half, centre.y + half};
    audit::note(name, {face.x0, face.y0}, {face.x1, face.y1});
    draw_state(
        k, dl, name, face,
        {centre.x - hit * 0.5f, hit_cy - hit * 0.5f, centre.x + hit * 0.5f, hit_cy + hit * 0.5f},
        st);
    glyph(k, dl, icon_glyph != nullptr ? icon_glyph : icon::kInfo, centre,
          glyph_size > 0.0f ? glyph_size : k.s(tok::kIconSm), state_ink(st, ink != nullptr ? *ink : col::kText3));
    if (pressed) {
        k.info_id = info_after_tap(k.info_id, id);
        if (k.info_id == id) {
            k.info_text = text;
            k.info_in_settings = k.in_settings;
            k.info_art = art != nullptr ? *art : InfoArt{};
        }
    }
    if (k.info_id == id) {
        k.info_anchor = {centre.x, centre.y + k.s(tok::kS3)};
    }
    return pressed;
}

} // namespace etude::app::ui
