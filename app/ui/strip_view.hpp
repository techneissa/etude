// SPDX-License-Identifier: GPL-3.0-or-later
// A strip that scrolls sideways (chip_strip.hpp) on the screen: its pointer, its clip and the fade
// at each edge where there is more.
#pragma once

#include "chip_strip.hpp"
#include "face_layout.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "tokens.hpp"

#include <imgui.h>
#include <imgui_internal.h> // ClearActiveID

namespace etude::app::ui {

// Once a frame: a press on `view` may become a sideways scroll (the control under it then lets go).
// The wheel's sideways turn scrolls it, and with `up_down_wheel` the up and down turn too.
inline void strip_pointer(Kit& k, ChipStrip& strip, const Box& view, bool up_down_wheel) {
    k.block_edge_swipe({view.x0, view.y0, view.w(), view.h()});
    const ImGuiIO& io = ImGui::GetIO();
    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                         view.holds({io.MousePos.x, io.MousePos.y, io.MousePos.x, io.MousePos.y});
    const float px = io.MousePos.x / k.u;
    const float py = io.MousePos.y / k.u;
    if (ImGui::IsMouseClicked(0) && hovered) {
        strip.press(px, py, k.now, io.MouseSource != ImGuiMouseSource_Mouse);
    }
    const float turned = io.MouseWheelH + (up_down_wheel ? io.MouseWheel : 0.0f);
    if (hovered && turned != 0.0f) {
        strip.scroll_by(-turned * tok::kStripWheel);
    }
    if (strip.busy()) {
        if (ImGui::IsMouseDown(0)) {
            strip.move(px, py, k.now);
        } else {
            strip.release(px, py, k.now);
        }
    }
    if (strip.update(k.now)) {
        ImGui::ClearActiveID();
    }
}

// A fade into the screen's colour at each edge of `view` where the strip has more, so it is clear.
inline void strip_fades(const Kit& k, const ChipStrip& strip, const Box& view) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float fade = k.s(tok::kStripFade);
    const ImU32 solid = u32(col::kScreenBg);
    const ImU32 clear = u32(with_alpha(col::kScreenBg, 0.0f));
    if (strip.offset() > 0.5f / k.u) {
        dl->AddRectFilledMultiColor({view.x0, view.y0}, {view.x0 + fade, view.y1}, solid, clear,
                                    clear, solid);
    }
    if (strip.offset() < strip.max_offset() - 0.5f / k.u) {
        dl->AddRectFilledMultiColor({view.x1 - fade, view.y0}, {view.x1, view.y1}, clear, solid,
                                    solid, clear);
    }
}

// Opens a row `row_w` wide holding `content_w`, seen through `view`: with `scrolls` it takes the
// pointer, and what is drawn until `strip_end` is clipped to the view. Returns how far to the left
// the content is drawn, in ImGui points.
inline float strip_begin(Kit& k, ChipStrip& strip, const Box& view, float content_w, float row_w,
                         bool scrolls, bool up_down_wheel) {
    strip.set_extent(content_w / k.u, row_w / k.u);
    if (scrolls) {
        strip_pointer(k, strip, view, up_down_wheel);
    } else {
        strip.cancel();
    }
    ImGui::PushClipRect({view.x0, view.y0}, {view.x1, view.y1}, true);
    return scrolls ? strip.offset() * k.u : 0.0f;
}

inline void strip_end(const Kit& k, const ChipStrip& strip, const Box& view, bool scrolls) {
    if (scrolls) {
        strip_fades(k, strip, view);
    }
    ImGui::PopClipRect();
}

} // namespace etude::app::ui
