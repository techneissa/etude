// SPDX-License-Identifier: GPL-3.0-or-later
// A page drawn in a clip rect that scrolls down (the Learn screen's pages).
#pragma once

#include "face_layout.hpp"
#include "kit_core.hpp"
#include "tokens_learn.hpp"

#include "etude/scroll_drag.hpp"

#include <imgui.h>
#include <imgui_internal.h> // ClearActiveID

#include <algorithm>

namespace etude::app::ui {

struct PageScroll {
    PageScroll() { drag.set_axis(ScrollDrag::Axis::Vertical, true); }

    // Once a frame: the pointer on `body`, which scrolls `max_px` at the most. A drag or a wheel
    // moves the page, and a touch that became a scroll is no tap on the control under it.
    void pointer(Kit& k, const Box& body, float max_px) {
        const ImGuiIO& io = ImGui::GetIO();
        const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                             body.holds({io.MousePos.x, io.MousePos.y, io.MousePos.x, io.MousePos.y});
        const float px = io.MousePos.x / k.u;
        const float py = io.MousePos.y / k.u;
        const float max_dp = max_px / k.u;
        if (ImGui::IsMouseClicked(0) && hovered) {
            drag.press(px, py, k.now, io.MouseSource != ImGuiMouseSource_Mouse);
        }
        if (hovered && io.MouseWheel != 0.0f) {
            at = std::clamp(at - io.MouseWheel * learn_tok::kStripWheel, 0.0f, max_dp);
        }
        if (drag.busy()) {
            if (ImGui::IsMouseDown(0)) {
                drag.move(px, py, k.now);
            } else {
                drag.release(px, py, k.now);
            }
        }
        const ScrollDrag::Step step = drag.update(k.now, false, at, max_dp);
        at = std::clamp(at + step.scroll_by, 0.0f, max_dp);
        if (step.took_touch) {
            ImGui::ClearActiveID();
        }
    }
    // Back to the top, any touch or coasting dropped.
    void top() {
        drag.cancel();
        at = 0.0f;
    }

    ScrollDrag drag;
    float at = 0.0f; // how far down the page is, in design points
};

} // namespace etude::app::ui
