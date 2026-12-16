// SPDX-License-Identifier: GPL-3.0-or-later
// Left-edge back swipe (Ui::draw's stages): which open page takes the swipe, its sideways-control
// exclusions, firing its back or close action, easing a cancelled swipe back to rest, and shifting
// the active page's draw lists horizontally while it follows the finger.
#include "host_impl.hpp"

#include "about_port.hpp"
#include "add_songs_sources.hpp"
#include "etude/touch_gesture.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_motion.hpp"
#include "osk.hpp"
#include "pages.hpp"
#include "tap.hpp"
#include "tokens.hpp"

#include <imgui_internal.h> // ImGuiWindow, ClearActiveID

namespace etude::app {

namespace {

// Translates a drawn ImGui root layer and all of its child windows right by `dx` points in place,
// shifting both vertex positions and clip rects before ImGui::Render(). Optionally draws a crisp
// left-edge hairline along the layer's shifted left border.
void translate_layer(const char* id, float dx, bool left_hairline, const Kit& k) {
    ImGuiWindow* root = ImGui::FindWindowByName(id);
    if (root == nullptr || !root->Active) {
        return;
    }
    for (ImGuiWindow* w : GImGui->Windows) {
        if (w->RootWindow != root || !w->Active || w->DrawList == nullptr) {
            continue;
        }
        ImDrawList* dl = w->DrawList;
        for (ImDrawVert& v : dl->VtxBuffer) {
            v.pos.x += dx;
        }
        for (ImDrawCmd& cmd : dl->CmdBuffer) {
            cmd.ClipRect.x += dx;
            cmd.ClipRect.z += dx;
        }
    }
    if (left_hairline && dx > 0.5f && root->DrawList != nullptr) {
        const float x = root->Pos.x + dx;
        const float y0 = root->Pos.y;
        const float y1 = y0 + root->Size.y;
        ImDrawList* dl = root->DrawList;
        dl->PushClipRect({x - 1.0f, y0}, {x + 2.0f, y1});
        dl->AddLine({x, y0}, {x, y1}, u32(col::kHairline), k.s(tok::kHairline));
        dl->PopClipRect();
    }
}

} // namespace

void Ui::Impl::cancel_swipe_touch() {
    ImGui::ClearActiveID();
    tap_cancel();
    band.cancel_touch();
}

Ui::Impl::EdgeTarget Ui::Impl::active_edge_target() const {
    // Never close a page that holds unsaved typing or a modal naming dialog, nor a page behind the
    // open profile switcher.
    if (osk::dialog_open() || osk::text_field_open() || osk::modal_open() || library.field_open() ||
        profile.sheet_open() || profile.panel_open() || celebration.up() || whats_new.up()) {
        return EdgeTarget::None;
    }
    if (crash.sheet_up()) {
        return EdgeTarget::CrashSheet;
    }
    if (editor->is_open()) {
        return EdgeTarget::Editor;
    }
    if (open) {
        return EdgeTarget::Settings;
    }
    if (library.is_open() && library_port != nullptr) {
        return EdgeTarget::Library;
    }
    if (learn.is_open() && learn_port != nullptr) {
        return EdgeTarget::Learn;
    }
    if (results.summary_open() || results.ordering()) {
        return EdgeTarget::Summary;
    }
    return EdgeTarget::None;
}

bool Ui::Impl::edge_point_blocked(float x, float y) const {
    for (std::size_t i = 0; i < edge_block_count; ++i) {
        const RectF& r = edge_blocks[i];
        if (x >= r.x && x < r.right() && y >= r.y && y < r.bottom()) {
            return true;
        }
    }
    return false;
}

bool Ui::Impl::fire_edge_back(DrawFrame& d, EdgeTarget target) {
    switch (target) {
    case EdgeTarget::CrashSheet:
        crash.back();
        return false;
    case EdgeTarget::Editor:
        editor->close(d.k);
        return false;
    case EdgeTarget::Settings:
        if (sheet.back() ||
            (sheet.page() == Page::About && d.k.about != nullptr &&
             (versions_back(*d.k.about) || song_sources_back(*d.k.about))) ||
            (sheet.page() == Page::AddSongs && d.k.sources != nullptr &&
             find_songs_back(*d.k.sources))) {
            return false;
        }
        open = false;
        d.k.confirm_id = 0;
        return true;
    case EdgeTarget::Library:
        if (library.back()) {
            return false;
        }
        library.close();
        return true;
    case EdgeTarget::Learn:
        if (learn.back()) {
            return false;
        }
        learn.close();
        return true;
    case EdgeTarget::Summary:
        if (results.summary_open()) {
            results.close_summary();
        } else if (results.ordering()) {
            results.order_key(false);
        }
        return false;
    case EdgeTarget::None:
        break;
    }
    return false;
}

void Ui::Impl::handle_edge_swipe(DrawFrame& d, const GestureRecognizer::Event& e, EdgeTarget target,
                                 EdgeSwipeArea& edge_area) {
    Kit& k = d.k;
    edge_area.blocked =
        e.kind == GestureRecognizer::Event::Kind::DragStart && edge_point_blocked(e.x, e.y);
    const EdgeSwipe edge = edge_swipe.on_event(e, edge_area);
    if (edge == EdgeSwipe::Claim) {
        cancel_swipe_touch();
        k.scroll.cancel();
        if (editor->is_open()) {
            editor->cancel_touch();
        }
        edge_target = target;
        edge_closing = false;
        edge_snap_p = 1.0f;
        edge_swipe_dx = k.reduced_motion ? 0.0f : edge_swipe.offset();
    } else if (edge == EdgeSwipe::Move) {
        edge_swipe_dx = k.reduced_motion ? 0.0f : edge_swipe.offset();
    } else if (edge == EdgeSwipe::Fire) {
        const EdgeTarget fire_target = edge_target != EdgeTarget::None ? edge_target : target;
        const bool closing = fire_edge_back(d, fire_target);
        if (closing && !k.reduced_motion && edge_swipe_dx > 0.0f) {
            edge_closing = true;
            edge_snap_p = 1.0f;
        } else {
            edge_swipe_dx = 0.0f;
            edge_closing = false;
            edge_snap_p = 1.0f;
            edge_target = EdgeTarget::None;
        }
    } else if (edge == EdgeSwipe::Cancel) {
        edge_closing = false;
        if (k.reduced_motion || edge_swipe_dx <= 0.0f) {
            edge_swipe_dx = 0.0f;
            edge_snap_p = 1.0f;
            edge_target = EdgeTarget::None;
        } else {
            edge_snap_from = edge_swipe_dx;
            edge_snap_p = 0.0f;
        }
    }
}

void Ui::Impl::ease_edge_swipe(const Kit& k) {
    if (k.reduced_motion) {
        edge_swipe_dx = 0.0f;
        edge_snap_p = 1.0f;
        edge_closing = false;
        if (!edge_swipe.active()) {
            edge_target = EdgeTarget::None;
        }
    } else if (!edge_swipe.active()) {
        if (edge_closing) {
            const bool fading =
                (edge_target == EdgeTarget::Settings && !open && open_p > 0.0f) ||
                (edge_target == EdgeTarget::Library && !library.is_open() && library.showing()) ||
                (edge_target == EdgeTarget::Learn && !learn.is_open() && learn.showing());
            if (!fading) {
                edge_swipe_dx = 0.0f;
                edge_closing = false;
                edge_target = EdgeTarget::None;
            }
        } else if (edge_snap_p < 1.0f) {
            edge_snap_p = approach(edge_snap_p, 1.0f, k.dt, kEdgeSwipeSnapS);
            edge_swipe_dx = edge_snap_from * (1.0f - ease_out(edge_snap_p));
            if (edge_snap_p >= 1.0f) {
                edge_swipe_dx = 0.0f;
                edge_target = EdgeTarget::None;
            }
        }
    }
}

void Ui::Impl::apply_edge_swipe_offset(const Kit& k) const {
    if (edge_swipe_dx <= 0.0f || edge_target == EdgeTarget::None) {
        return;
    }
    switch (edge_target) {
    case EdgeTarget::CrashSheet:
        translate_layer("##crash-sheet", edge_swipe_dx, false, k);
        break;
    case EdgeTarget::Editor:
        translate_layer("##editor", edge_swipe_dx, false, k);
        break;
    case EdgeTarget::Settings:
        translate_layer("##sheet", edge_swipe_dx, false, k);
        break;
    case EdgeTarget::Library:
        translate_layer("##library", edge_swipe_dx, true, k);
        translate_layer("##library-over", edge_swipe_dx, false, k);
        break;
    case EdgeTarget::Learn:
        translate_layer("##learn", edge_swipe_dx, true, k);
        break;
    case EdgeTarget::Summary:
        translate_layer("##review", edge_swipe_dx, false, k);
        translate_layer("##results-order", edge_swipe_dx, false, k);
        break;
    case EdgeTarget::None:
        break;
    }
}

} // namespace etude::app
