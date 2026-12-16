// SPDX-License-Identifier: GPL-3.0-or-later
#include "close_confirm.hpp"

#include "bar.hpp"
#include "icon_audit.hpp"
#include "icons.hpp"
#include "item_probe.hpp"
#include "kit_buttons.hpp"
#include "kit_card.hpp"
#include "kit_colour.hpp"
#include "kit_text.hpp"
#include "tap.hpp"
#include "tokens.hpp"
#include "tokens_popup.hpp"

#include "etude/editor_layout.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

namespace etude::app::ui {

CloseChoice close_confirm(Kit& k, bool playing) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    CloseChoice choice = CloseChoice::None;
    if (begin_scrim("##close-scrim", {0.0f, 0.0f}, display)) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        ImGui::GetWindowDrawList()->AddRectFilled({0.0f, 0.0f}, display, u32(col::kScrim));
        ImGui::SetCursorPos({0.0f, 0.0f});
        if (tapped(ImGui::InvisibleButton("##close##scrim", display))) {
            choice = CloseChoice::Cancel;
        }
    }
    ImGui::End();

    // The popup rule: a wider window gets a larger card, title, words and buttons.
    const int step = tok::wide_step(display.x);
    const float hit = k.s(tok::kHit) * tok::popup_grow(step);
    const float pad = k.s(tok::kS4);
    const float gap = k.s(kDestructiveGap);
    const float w = std::min(k.s(tok::popup_width(tok::kCloseConfirmW, step, display.x / k.u)),
                             display.x - 2.0f * k.s(tok::kS3));
    const float title_pt = k.s(tok::popup_type(tok::kTitle, step, tok::PopupText::Title));
    const float text_pt = k.s(tok::popup_type(tok::kLabel, step, tok::PopupText::Text));
    const float text_w = w - 2.0f * pad;
    const float title_h = title_pt * 1.25f;
    const char* const line = "Your playing stops.";
    const auto lines = wrapped_lines(k.regular, text_pt, line, text_w);
    const float line_h = text_pt * 1.35f;
    const float body_h = playing ? line_h * static_cast<float>(lines.size()) + k.s(tok::kS2) : 0.0f;
    const float h = pad * 2.0f + title_h + body_h + k.s(tok::kS4) + hit;
    const float x = std::floor((display.x - w) * 0.5f);
    const float y = std::floor(std::max(k.s(tok::kS3), (display.y - h) * 0.5f));
    if (begin_layer("##close-confirm", {x, y}, {w, h})) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        ImDrawList* dl = ImGui::GetWindowDrawList();
        sheet_card(k, dl, {x, y}, {x + w, y + h}, k.s(tok::kRadiusSheet), col::kSurface);
        k.toast_avoid({x, y, w, h});
        probe::add_rect("##close-confirm-rect", {x, y}, {x + w, y + h});
        float cy = y + pad;
        label_at(k, dl, k.bold, title_pt, {x + pad, cy, x + pad + text_w, cy + title_h},
                 LabelAlign::Left, col::kText, "Close Etude?");
        cy += title_h;
        if (playing) {
            cy += k.s(tok::kS2);
            label_lines(k, dl, k.regular, text_pt, {x + pad, cy, x + pad + text_w, cy + body_h},
                        LabelAlign::Left, col::kText2, lines);
            cy += body_h - k.s(tok::kS2);
        }
        cy += k.s(tok::kS4);
        const float bw = (text_w - gap) * 0.5f;
        const float face_h = step > 0 ? tok::kFace * tok::popup_grow(step) : 0.0f;
        const float label_pt =
            step > 0 ? tok::popup_type(tok::kLabel, step, tok::PopupText::Button) : 0.0f;
        if (action_button(k, "##close-cancel", icon::kBack, "Cancel", {x + pad, cy}, {bw, hit}, true,
                          false, false, false, nullptr, face_h, label_pt)) {
            choice = CloseChoice::Cancel;
        }
        if (action_button(k, "##close-close", icon::kClose, "Close Etude",
                          {x + pad + bw + gap, cy}, {bw, hit}, true, false, true, false, nullptr,
                          face_h, label_pt)) {
            choice = CloseChoice::Close;
        }
    }
    ImGui::End();
    return choice;
}

} // namespace etude::app::ui
