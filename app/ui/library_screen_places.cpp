// SPDX-License-Identifier: GPL-3.0-or-later
#include "library_screen.hpp"

#include "library_screen_shared.hpp"

#include "../sheet/sheet_preview.hpp"
#include "../upload_service.hpp"
#include "icon_audit.hpp"
#include "icons.hpp"
#include "kit_chip.hpp"
#include "kit_core.hpp"
#include "kit_tip.hpp"
#include "preview.hpp"
#include "settings_catalogue.hpp"
#include "tokens.hpp"
#include "tokens_library.hpp"

#include "etude/level_stars.hpp"
#include "etude/tap_rule.hpp"
#include "etude/unit_format.hpp"

#include <imgui_internal.h> // BringWindowToDisplayFront, the IME request

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string_view>
#include <unordered_map>

namespace etude::app::ui {

using namespace lib_shared;

// A row that scrolls sideways under a finger (a shelf, the places): the drag and its coasting, and
// a trackpad's sideways scroll. `id` names the row; `offset` is its scroll, `max` its end.
void LibraryScreen::sideways(Kit& k, int id, const Box& row, float& offset, float max) {
    k.block_edge_swipe({row.x0, row.y0, row.w(), row.h()});
    const ImGuiIO& io = ImGui::GetIO();
    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                         row.holds({io.MousePos.x, io.MousePos.y, io.MousePos.x, io.MousePos.y});
    if (ImGui::IsMouseClicked(0) && hovered) {
        side_touch_ = id;
        side_drag_.set_axis(ScrollDrag::Axis::Horizontal, true);
        side_drag_.press(io.MousePos.x / k.u, io.MousePos.y / k.u, k.now,
                         io.MouseSource != ImGuiMouseSource_Mouse);
    }
    if (hovered && io.MouseWheelH != 0.0f) {
        offset -= io.MouseWheelH * k.s(lib_tok::kSideWheel);
    }
    if (side_touch_ == id) {
        side_seen_ = true;
        if (ImGui::IsMouseDown(0)) {
            side_drag_.move(io.MousePos.x / k.u, io.MousePos.y / k.u, k.now);
        } else {
            side_drag_.release(io.MousePos.x / k.u, io.MousePos.y / k.u, k.now);
        }
        const ScrollDrag::Step step =
            side_drag_.update(k.now, false, offset / k.u, std::max(0.0f, max) / k.u);
        if (step.took_touch) {
            ImGui::ClearActiveID(); // the card under the finger lets go
        }
        offset += step.scroll_by * k.u;
        if (!side_drag_.busy()) {
            side_touch_ = -1;
        }
    }
    offset = std::clamp(offset, 0.0f, std::max(0.0f, max));
}

float LibraryScreen::sub_places_height(const Kit& k, const LibraryCatalogue& cat) const {
    const bool show = !cat.searching() && cat.scope().kind == LibraryScope::Kind::Folder &&
                      (!cat.collections().empty() || crumbs_.size() > 1);
    return show ? k.s(tok::kHit) + k.s(tok::kS2) : 0.0f;
}

void LibraryScreen::refresh_places_cache(const LibraryCatalogue& cat) {
    if (places_cache_version_ == cat.view_version() && places_cache_inbox_ == cat.inbox_count() &&
        places_cache_groups_ == cat.group_count()) {
        return;
    }
    places_cache_version_ = cat.view_version();
    places_cache_inbox_ = cat.inbox_count();
    places_cache_groups_ = cat.group_count();
    places_cache_.clear();
    places_cache_.push_back({LibraryPlaceKind::Main, "My songs", {}, 0, 0, 0});
    places_cache_.push_back({LibraryPlaceKind::Inbox,
                             "Inbox",
                             {},
                             0,
                             static_cast<std::uint32_t>(cat.inbox_count()),
                             0});
    for (const Collection& c : cat.root_collections()) {
        places_cache_.push_back({LibraryPlaceKind::Folder, c.name, c.path, 0, c.songs, 0});
    }
    for (std::size_t g = 0; g < cat.group_count(); ++g) {
        places_cache_.push_back({LibraryPlaceKind::Group,
                                 std::string(cat.group_name(g)),
                                 {},
                                 cat.group_id(g),
                                 cat.group_size(g),
                                 static_cast<std::uint32_t>(g)});
    }
    sort_library_places(places_cache_);
}

void LibraryScreen::draw_places(Kit& k, LibraryPort& port, const Box& box) {
    LibraryCatalogue& cat = port.catalogue();
    const LibraryScope& scope = cat.scope(); // changed only after the row, by `go` / `do_back`
    const float hit = k.s(tok::kHit);
    const float gap = k.s(tok::kS2);
    const float pad = k.s(lib_tok::kSidePad);
    const float y = box.y0;
    const float cy = box.cy();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Pinned Back button at the left: always reserves its exact slot so nothing shifts when
    // opening or closing a folder, Inbox or group.
    const bool can_back = !back_stack_.empty() || scope.kind != LibraryScope::Kind::All;
    const ImVec2 back_c{std::round(box.x0 + pad + hit * 0.5f), std::round(cy)};
    bool do_back = false;
    if (can_back) {
        if (round_button(k, "##place-back", icon::kBack, back_c, false, Idle::Fill)) {
            do_back = true;
        }
        long_press_tip(k, "Back");
    } else {
        ImVec4 ink = col::kText2;
        ink.w *= tok::kDisabledAlpha;
        glyph(k, dl, icon::kBack, back_c, k.s(tok::kIconSm), ink);
    }

    // Group menu pinned at the right while viewing a group so it never shifts any place chip.
    float right_edge = box.x1 - pad;
    if (scope.kind == LibraryScope::Kind::Group && cat.group_index(scope.group).has_value()) {
        const float mx = right_edge - hit;
        const ImVec2 menu_c{std::round(mx + hit * 0.5f), std::round(cy)};
        if (round_button(k, "##place-group-menu", lib_icon::kMore, menu_c, over_ == Over::GroupMenu,
                         Idle::Fill)) {
            menu_group_ = scope.group;
            open_for(Over::GroupMenu, false, {mx, y + hit});
        }
        long_press_tip(k, "Group");
        right_edge = mx - gap;
    }

    const float strip_x0 = box.x0 + pad + hit + gap;
    const Box strip{strip_x0, y, std::max(strip_x0, right_edge), y + hit};
    refresh_places_cache(cat);
    float x = strip.x0 - places_x_;
    const bool quiet = audit::quiet();
    ImGui::PushClipRect({strip.x0, strip.y0}, {strip.x1, strip.y1}, true);
    std::optional<LibraryScope> go;
    FitText text;
    bool drew_group_divider = false;
    for (std::size_t i = 0; i < places_cache_.size(); ++i) {
        const LibraryPlace& p = places_cache_[i];
        // A hairline separates folders from custom/catalogue groups.
        if (p.kind == LibraryPlaceKind::Group && !drew_group_divider) {
            drew_group_divider = true;
            if (x > strip.x0 && x < strip.x1) {
                dl->AddLine({x, y + k.s(tok::kS3)}, {x, y + hit - k.s(tok::kS3)},
                            u32(col::kHairline), k.s(tok::kHairline));
            }
            x += gap;
        }
        const char* id = "##place-folder";
        const char* icon_glyph = lib_icon::kFolder;
        bool on = false;
        LibraryScope target;
        switch (p.kind) {
        case LibraryPlaceKind::Main:
            id = "##place-songs";
            icon_glyph = icon::kHome;
            text.assign("My songs");
            on = scope.kind == LibraryScope::Kind::All;
            target.kind = LibraryScope::Kind::All;
            break;
        case LibraryPlaceKind::Inbox:
            id = "##place-inbox";
            icon_glyph = lib_icon::kInbox;
            if (p.songs > 0) {
                text.format("Inbox %u", p.songs);
            } else {
                text.assign("Inbox");
            }
            on = scope.kind == LibraryScope::Kind::Inbox;
            target.kind = LibraryScope::Kind::Inbox;
            break;
        case LibraryPlaceKind::Folder:
            id = "##place-folder";
            icon_glyph = lib_icon::kFolder;
            text.format("%s %u", p.name.c_str(), p.songs);
            on = scope.kind == LibraryScope::Kind::Folder && in_collection(scope.path, p.path);
            target.kind = LibraryScope::Kind::Folder;
            target.path = p.path;
            break;
        case LibraryPlaceKind::Group:
            id = "##place-group";
            icon_glyph = lib_icon::kGroup;
            text.format("%s %u", p.name.c_str(), p.songs);
            on = scope.kind == LibraryScope::Kind::Group && scope.group == p.group;
            target.kind = LibraryScope::Kind::Group;
            target.group = p.group;
            break;
        }
        const float w = chip_width(k, icon_glyph, text.view(), nullptr);
        if (x + w > strip.x0 && x < strip.x1) {
            audit::set_quiet(quiet || x < strip.x0 - 0.5f || x + w > strip.x1 + 0.5f);
            ImGui::PushID(static_cast<int>(i));
            if (text_chip(k, id, icon_glyph, text.view(), nullptr, {x, y}, w, on)) {
                go = target;
            }
            ImGui::PopID();
        }
        x += w + gap;
    }
    audit::set_quiet(quiet);
    ImGui::PopClipRect();
    const float content = x - gap + places_x_ - strip.x0;
    sideways(k, kPlacesRow, strip, places_x_, content - strip.w());
    if (do_back) {
        go_back(cat, k.u);
    } else if (go) {
        navigate_to(cat, *go, k.u);
    }
}

void LibraryScreen::draw_sub_places(Kit& k, LibraryPort& port, ImVec2 at, float width) {
    LibraryCatalogue& cat = port.catalogue();
    const float hit = k.s(tok::kHit);
    const float gap = k.s(tok::kS2);
    const float pad = k.s(lib_tok::kSidePad);
    const float y = at.y;
    const Box strip{at.x + pad, y, std::max(at.x + pad, at.x + width - pad), y + hit};
    float x = strip.x0 - sub_places_x_;
    const bool quiet = audit::quiet();
    ImGui::PushClipRect({strip.x0, strip.y0}, {strip.x1, strip.y1}, true);
    std::optional<LibraryScope> go;
    FitText text;
    // Breadcrumb trail only for nested folders (a top-level folder is already highlighted in the
    // places bar above); then its immediate subfolders.
    const bool show_crumbs = crumbs_.size() > 1;
    for (std::size_t c = 0; show_crumbs && c < crumbs_.size(); ++c) {
        const bool last = c + 1 == crumbs_.size();
        const float w = chip_width(k, nullptr, crumbs_[c].name, nullptr);
        if (x + w > strip.x0 && x < strip.x1) {
            audit::set_quiet(quiet || x < strip.x0 - 0.5f || x + w > strip.x1 + 0.5f);
            ImGui::PushID(static_cast<int>(c));
            if (text_chip(k, "##place-crumb", nullptr, crumbs_[c].name, nullptr, {x, y}, w, last) &&
                !last) {
                LibraryScope to;
                to.kind = LibraryScope::Kind::Folder;
                to.path.assign(crumbs_[c].path);
                go = to;
            }
            ImGui::PopID();
        }
        x += w + gap;
    }
    const std::vector<Collection>& cols = cat.collections();
    if (show_crumbs && !cols.empty()) {
        ImGui::GetWindowDrawList()->AddLine({x, y + k.s(tok::kS3)}, {x, y + hit - k.s(tok::kS3)},
                                            u32(col::kHairline), k.s(tok::kHairline));
        x += gap;
    }
    for (std::size_t c = 0; c < cols.size(); ++c) {
        text.format("%s %u", cols[c].name.c_str(), cols[c].songs);
        const float w = chip_width(k, lib_icon::kFolder, text.view(), nullptr);
        if (x + w > strip.x0 && x < strip.x1) {
            audit::set_quiet(quiet || x < strip.x0 - 0.5f || x + w > strip.x1 + 0.5f);
            ImGui::PushID(static_cast<int>(c));
            if (text_chip(k, "##place-subfolder", lib_icon::kFolder, text.view(), nullptr, {x, y},
                          w, false)) {
                LibraryScope to;
                to.kind = LibraryScope::Kind::Folder;
                to.path = cols[c].path;
                go = to;
            }
            ImGui::PopID();
        }
        x += w + gap;
    }
    audit::set_quiet(quiet);
    ImGui::PopClipRect();
    const float content = x - gap + sub_places_x_ - strip.x0;
    sideways(k, kSubPlacesRow, strip, sub_places_x_, content - strip.w());
    if (go) {
        navigate_to(cat, *go, k.u);
    }
}

} // namespace etude::app::ui
