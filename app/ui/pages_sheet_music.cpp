// SPDX-License-Identifier: GPL-3.0-or-later
// Settings > Sheet Music: the live score and the rows under it.
#include "pages.hpp"

#include "../sheet/sheet_settings_preview.hpp"
#include "icons.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_rows.hpp"
#include "kit_segmented.hpp"
#include "pages_columns.hpp"
#include "pages_split.hpp"
#include "tokens.hpp"

#include <algorithm>
#include <cmath>

namespace etude::app::ui {

namespace {

// The Sheet Music page's live preview size (design points and aspect). On the whole page it is never
// shorter than `kSheetPreviewMinH`, so its music reads; a body too short for that and the rows is
// split (pages_split.hpp) between Display and Score panes.
constexpr float kSheetPreviewAspect = 0.28f;
constexpr float kSheetPreviewSingleAspect = 0.34f;
constexpr float kSheetPreviewMinH = 232.0f;
constexpr float kSheetPreviewSplitMinH = 100.0f;
constexpr float kSheetPreviewMaxH = 240.0f;
constexpr float kSheetPreviewSingleMinH = 88.0f;
constexpr float kSheetPreviewSingleMaxH = 192.0f;
constexpr float kSheetPreviewSingleShare = 0.64f;
// A split page's preview keeps one height across its panes, the one the taller pane leaves: Score,
// with four switch rows in its right column.
constexpr float kSheetScorePaneRows = 4.0f;

// The sheet music's note names as one row, like the falling notes' own: off, or which names. The
// switch (Note names) and the choice of names (C D E, Do Re Mi) stay two settings.
void sheet_names_row(Kit& k, LookSettings& look) {
    constexpr Seg kSheetNaming[] = {{nullptr, "Off"}, {nullptr, "C D E"}, {nullptr, "Do Re Mi"}};
    int shown = sheet_names_choice(look);
    catalogue_sweep::drawn(Setting::NamesOnSheet);
    catalogue_sweep::drawn(Setting::SheetNaming);
    if (segmented(k, "sheet-naming", icon::kNames, "Names", kSheetNaming, &shown,
                  "Each note's name above the top staff's notes and below the others', using the "
                  "octave number and sharp or flat spelling from Notes.")) {
        set_sheet_names_choice(look, shown);
    }
}

void sheet_display_left_rows(Kit& k, LookSettings& look) {
    sheet_names_row(k, look);
    // A recognised chord as one lead-sheet symbol ("C/E"), as the chord label names it.
    constexpr Seg kSheetChords[] = {{nullptr, "Notes"}, {nullptr, "Symbols"}};
    int sheet_chords = static_cast<int>(look.sheet_chords);
    catalogue_sweep::drawn(Setting::SheetChords);
    if (segmented(
            k, "sheet-chords", icon::kChord, "Chords", kSheetChords, &sheet_chords,
            "A chord on the sheet as its notes' names, or as one chord symbol such as C/E.")) {
        look.sheet_chords = static_cast<SheetChords>(sheet_chords);
    }
    catalogue_sweep::drawn(Setting::SectionsOnSheet);
    switch_row(k, icon::kTag, "Sections on the sheet", &look.sections_on_sheet,
               "Each section's name above its first bar and a light mark at each cut.");
}

// How the sheet's notes and paper look.
void sheet_display_right_rows(Kit& k, LookSettings& look) {
    constexpr Seg kColours[] = {{nullptr, "Off"}, {nullptr, "By note"}, {nullptr, "By hand"}};
    int colours = sheet_colour_choice(look);
    catalogue_sweep::drawn(Setting::SheetNoteColours);
    catalogue_sweep::drawn(Setting::SheetColourBy);
    if (segmented(k, "sheet-colour-by", icon::kPalette, "Note colours", kColours, &colours,
                  "By note: each note head outlined in its note's colour, as Colour by Note gives "
                  "the blocks. By hand: treble staff notes in the right hand's colour, bass staff "
                  "notes in the left's.")) {
        set_sheet_colour_choice(look, colours);
    }
    catalogue_sweep::drawn(Setting::SheetPlayedFade);
    switch_row(k, icon::kReduced, "Played notes fade", &look.sheet_played_fade,
               "A note turns grey once you play it, instead of green.");
    constexpr Seg kPapers[] = {{nullptr, "Light"}, {nullptr, "Dark"}};
    int paper = static_cast<int>(look.sheet_paper);
    catalogue_sweep::drawn(Setting::SheetPaper);
    if (segmented(k, "sheet-paper", icon::kContrast, "Paper", kPapers, &paper)) {
        look.sheet_paper = static_cast<SheetPaper>(paper);
    }
}

// Engraving choices: note size, bar numbers and the song file's own markings.
void sheet_engraving_layout_rows(Kit& k, LookSettings& look) {
    constexpr Seg kSheetSizes[] = {{nullptr, "Small"}, {nullptr, "Medium"}, {nullptr, "Large"}};
    int sheet_size = static_cast<int>(look.sheet_size);
    catalogue_sweep::drawn(Setting::SheetSize);
    if (segmented(k, "sheet-size", icon::kSize, "Sheet size", kSheetSizes, &sheet_size,
                  "How large the staves and notes are drawn on the page.")) {
        look.sheet_size = static_cast<SheetSize>(sheet_size);
    }
    constexpr Seg kBarNumbers[] = {
        {nullptr, "Off"}, {nullptr, "Each line"}, {nullptr, "Every bar"}};
    int bar_numbers = static_cast<int>(look.sheet_bar_numbers);
    catalogue_sweep::drawn(Setting::SheetBarNumbers);
    if (segmented(k, "sheet-bar-numbers", icon::kOctave, "Bar numbers", kBarNumbers, &bar_numbers,
                  "Bar numbers above the top staff: none, at the start of each line, or on every "
                  "bar.")) {
        look.sheet_bar_numbers = static_cast<SheetBarNumbers>(bar_numbers);
    }
}

void sheet_engraving_marking_rows(Kit& k, LookSettings& look, bool show_section) {
    if (show_section) {
        section(k, "Markings");
    }
    catalogue_sweep::drawn(Setting::SheetFingering);
    switch_row(k, icon::kOneByOne, "Fingering", &look.sheet_fingering,
               "Finger numbers written in the song file.");
    catalogue_sweep::drawn(Setting::SheetLyrics);
    switch_row(k, icon::kQuill, "Lyrics", &look.sheet_lyrics,
               "Sung words written in the song file.");
    catalogue_sweep::drawn(Setting::SheetDynamics);
    switch_row(k, icon::kWave, "Dynamics", &look.sheet_dynamics,
               "Loudness marks such as p, f, crescendo and hairpins from the song file.");
    catalogue_sweep::drawn(Setting::SheetPedal);
    switch_row(k, icon::kFitSong, "Pedal marks", &look.sheet_pedal,
               "Sustain pedal marks written in the song file.");
}

// A split Sheet Music page's panes: how the score looks (0), then how it is engraved.
void sheet_pane_body(Kit& k, LookSettings& look, int columns, int pane) {
    Columns cols(k, columns);
    if (pane == 0) {
        sheet_display_left_rows(k, look);
        cols.next();
        sheet_display_right_rows(k, look);
    } else {
        sheet_engraving_layout_rows(k, look);
        cols.next();
        sheet_engraving_marking_rows(k, look, false);
    }
}

} // namespace

// Sheet music: a live score at the top (a few bars of the open song, or a short built-in example)
// that plays on repeat and redraws as each setting below changes. When two columns cannot hold all
// rows without scrolling, the header switches between Display and Score panes. The preview takes
// the height the rows leave: the whole page's as measured on the frame before, a split page's the
// same on both panes.
void page_sheet_music(Kit& k, UiModel& model, int columns, ImVec2 body) {
    LookSettings& look = model.look;
    const bool split = page_is_split(k, model, Page::SheetMusic, columns, body);
    ImGuiStorage* storage = ImGui::GetStateStorage();
    const ImGuiID rows_id = ImGui::GetID("sheet-rows");
    if (k.sheet_preview != nullptr) {
        const float width = ImGui::GetContentRegionAvail().x;
        float preview_h = 0.0f;
        if (columns > 1) {
            const float min_h = (split ? kSheetPreviewSplitMinH : kSheetPreviewMinH) * k.u;
            // The rows, the gap above them and the item spacing round it.
            const float gap_h = ImGui::GetStyle().ItemSpacing.y;
            const float rows_h = split ? kSheetScorePaneRows * (k.s(tok::kHit) + gap_h) +
                                             k.s(tok::kS1)
                                       : storage->GetFloat(rows_id, 0.0f);
            const float below_h = rows_h + k.s(tok::kS2) + gap_h * 2.0f;
            const float room_h = std::max(min_h, body.y - below_h);
            preview_h = std::clamp(std::round(width * kSheetPreviewAspect), min_h,
                                   std::max(min_h, std::min(kSheetPreviewMaxH * k.u, room_h)));
        } else {
            const float cap =
                std::min(kSheetPreviewSingleMaxH * k.u, body.y * kSheetPreviewSingleShare);
            const float floor_h = std::min(kSheetPreviewSingleMinH * k.u, cap);
            preview_h = std::clamp(std::round(width * kSheetPreviewSingleAspect), floor_h, cap);
        }
        k.sheet_preview->draw(k, look, width, preview_h);
        // A hairline between the sheet and the settings.
        const ImVec2 under = ImGui::GetCursorScreenPos();
        const float line_y = std::round(under.y + k.s(tok::kS2) * 0.5f);
        ImGui::GetWindowDrawList()->AddLine({under.x, line_y}, {under.x + width, line_y},
                                            u32(col::kHairline), k.s(tok::kHairline));
        ImGui::Dummy({1.0f, k.s(tok::kS2)});
    }
    const float rows_top = ImGui::GetCursorPosY();
    if (!split) {
        {
            Columns cols(k, columns);
            sheet_display_left_rows(k, look);
            sheet_display_right_rows(k, look);
            cols.next();
            sheet_engraving_layout_rows(k, look);
            sheet_engraving_marking_rows(k, look, true);
        }
        storage->SetFloat(rows_id, ImGui::GetCursorPosY() - rows_top);
        return;
    }
    split_panes(Page::SheetMusic, body, [&](int pane) { sheet_pane_body(k, look, columns, pane); });
}

} // namespace etude::app::ui
