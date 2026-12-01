// SPDX-License-Identifier: GPL-3.0-or-later
// A settings page whose two columns do not both fit its body is split into two panes (like
// Effects), switched from the page header, so it fits without scrolling at larger UI scales too.
// Each setting is still on its one page.
#pragma once

#include "kit_core.hpp"
#include "page_ids.hpp"
#include "row_layout.hpp"
#include "settings_catalogue.hpp"

namespace etude::app::ui {

// Whether page `p` is split in a page body of `body` points laid out in `columns`: Notes, Sheet
// Music, View, Practice, Input and About, when two columns are narrower or shorter than the whole
// page needs.
bool page_is_split(const Kit& k, const UiModel& model, Page p, int columns, ImVec2 body);

// The switch between the two panes, in the header of a split page (nothing on a whole one).
void split_pane_header(Kit& k, const UiModel& model, Page p, int columns, ImVec2 body);

// The pane of `p` that shows (0 or 1), and the row scope of one of its panes.
int shown_pane(Page p);
int pane_scope(Page p, int pane);

// The settings sheet was opened: split pages start on their first pane again.
void panes_sheet_opened();

// The body of a split page: `pane(0)` or `pane(1)`, the one that shows. The settings check also
// draws the other off the bottom, where the page clips it, so every setting of the page is seen.
// No id is pushed: a row keeps the id it has on the whole page, which the scripted runs know it by.
template <class Pane> void split_panes(Page p, ImVec2 body, Pane&& pane) {
    const auto draw = [&](int which) {
        catalogue_sweep::in_pane(true);
        pane(which);
        catalogue_sweep::in_pane(false);
    };
    const int shown = shown_pane(p);
    draw(shown);
    if (!catalogue_sweep::recording()) {
        return;
    }
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({origin.x, origin.y + body.y});
    ImGui::BeginChild("##hidden-pane", body, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                          ImGuiWindowFlags_NoScrollWithMouse);
    row_scope(pane_scope(p, 1 - shown));
    draw(1 - shown);
    ImGui::EndChild();
    ImGui::SetCursorScreenPos(origin);
}

} // namespace etude::app::ui
