// SPDX-License-Identifier: GPL-3.0-or-later
#include "pages_split.hpp"

#include "about_port.hpp"
#include "icon_audit.hpp"
#include "kit_segmented.hpp"
#include "kit_text.hpp"
#include "song_port.hpp"
#include "tokens.hpp"

#include <algorithm>
#include <array>

namespace etude::app::ui {

namespace {

// Below this width the rows of two columns stack their controls, so a whole page is taller than the
// heights here (Key size's six cells need 390 points a column).
constexpr float kWholeMinW = 804.0f;

// A page's two panes: its header switch.
struct Panes {
    const char* child_id;
    const char* seg_id;
    std::array<const char*, 2> labels;
    std::array<const char*, 2> notes; // the audit's names of the two cells
};

const Panes* panes_of(Page p) {
    static constexpr Panes kNotes{"##notes-pane",
                                  "notes-pane",
                                  {"Blocks", "Note names"},
                                  {"##notes-pane-blocks", "##notes-pane-names"}};
    static constexpr Panes kSheet{"##sheet-pane",
                                  "sheet-pane",
                                  {"Display", "Score"},
                                  {"##sheet-pane-display", "##sheet-pane-score"}};
    static constexpr Panes kView{"##view-pane",
                                 "view-pane",
                                 {"Song screen", "App"},
                                 {"##view-pane-screen", "##view-pane-app"}};
    static constexpr Panes kPractice{"##practice-pane",
                                     "practice-pane",
                                     {"Practice", "Metronome"},
                                     {"##practice-pane-run", "##practice-pane-metronome"}};
    static constexpr Panes kInput{"##input-pane",
                                  "input-pane",
                                  {"Keyboard", "Microphone"},
                                  {"##input-pane-keyboard", "##input-pane-mic"}};
    static constexpr Panes kAbout{"##about-pane",
                                  "about-pane",
                                  {"Updates", "Icon and Sources"},
                                  {"##about-pane-updates", "##about-pane-icons"}};
    switch (p) {
    case Page::Notes:
        return &kNotes;
    case Page::SheetMusic:
        return &kSheet;
    case Page::View:
        return &kView;
    case Page::Practice:
        return &kPractice;
    case Page::Input:
        return &kInput;
    case Page::About:
        return &kAbout;
    default:
        return nullptr;
    }
}

// The height (design points) the whole page takes in two columns: a shorter body splits it. Never
// more than the page really takes, or a body just tall enough for it would split.
float whole_height(const Kit& k, const UiModel& model, Page p) {
    switch (p) {
    case Page::Notes:
        return 516.0f;
    case Page::SheetMusic:
        // The rows and a preview as tall as a split page's: with a shorter one the sheet could not
        // be read, so the page splits instead.
        return 610.0f;
    case Page::View:
        // The right column: the bar, the renderer, the medals, the screen size and Learn colours.
        return 695.0f;
    case Page::Practice: {
        // The Hands rows of a song whose file names no hands make the left column the taller one.
        const bool hands =
            k.song != nullptr && k.song->view().has_song && k.song->view().split_available;
        return hands ? 528.0f : 516.0f;
    }
    case Page::Input:
        // A keyboard set by hand adds its key counts.
        return model.session.keyboard == KeyboardChoice::Manual ? 664.0f : 585.0f;
    case Page::About:
        // The Versions row, where this machine has one, adds its height to the page.
        return k.about != nullptr && k.about->update().versions.offered ? 540.0f : 475.0f;
    default:
        return 0.0f;
    }
}

std::array<int, kRailPages> g_shown{};

} // namespace

bool page_is_split(const Kit& k, const UiModel& model, Page p, int columns, ImVec2 body) {
    return panes_of(p) != nullptr && columns > 1 && k.u > 0.0f &&
           (body.x < kWholeMinW * k.u || body.y < whole_height(k, model, p) * k.u);
}

int shown_pane(Page p) { return g_shown[static_cast<std::size_t>(p)]; }

// After the pages' own scopes (1 to `kRailPages`), two for each page.
int pane_scope(Page p, int pane) { return kRailPages + 1 + static_cast<int>(p) * 2 + pane; }

void panes_sheet_opened() { g_shown = {}; }

void split_pane_header(Kit& k, const UiModel& model, Page p, int columns, ImVec2 body) {
    // About's link sheet and Song Sources take the whole page.
    if (p == Page::About && k.about != nullptr &&
        (k.about->sources.open || k.about->versions_page.open || !k.about->link_sheet().empty())) {
        return;
    }
    if (!page_is_split(k, model, p, columns, body)) {
        return;
    }
    const Panes& spec = *panes_of(p);
    const Seg cells[] = {{nullptr, spec.labels[0]}, {nullptr, spec.labels[1]}};
    const float lsize = k.s(tok::kLabel);
    const float cell =
        std::max(k.s(tok::kHit), std::max(label_width(k.bold, lsize, spec.labels[0]),
                                          label_width(k.bold, lsize, spec.labels[1])) +
                                     k.s(tok::kS5) * 2.0f);
    const float w = cell * 2.0f;
    const ImVec2 win = ImGui::GetWindowPos();
    const float h = ImGui::GetWindowSize().y;
    const ImVec2 at{win.x + body.x - w, win.y + (h - k.s(tok::kHit)) * 0.5f};
    ImGui::SetCursorScreenPos(at);
    ImGui::BeginChild(spec.child_id, {w, k.s(tok::kHit)}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                          ImGuiWindowFlags_NoScrollWithMouse);
    audit::note(spec.notes[0], at, {at.x + cell, at.y + k.s(tok::kHit)}, InkKind::Target);
    audit::note(spec.notes[1], {at.x + cell, at.y}, {at.x + w, at.y + k.s(tok::kHit)},
                InkKind::Target);
    segmented(k, spec.seg_id, nullptr, nullptr, cells, &g_shown[static_cast<std::size_t>(p)]);
    ImGui::EndChild();
}

} // namespace etude::app::ui
