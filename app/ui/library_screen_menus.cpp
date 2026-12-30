// SPDX-License-Identifier: GPL-3.0-or-later
#include "library_screen.hpp"

#include "library_screen_shared.hpp"

#include "../sheet/sheet_preview.hpp"
#include "icon_audit.hpp"
#include "icons.hpp"
#include "kit_buttons.hpp"
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_scroll.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "kit_tip.hpp"
#include "preview.hpp"
#include "settings_catalogue.hpp"
#include "tokens.hpp"
#include "tokens_library.hpp"
#include "tokens_popup.hpp"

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
#include <span>
#include <string_view>
#include <unordered_map>

namespace etude::app::ui {

using namespace lib_shared;

namespace {

// A popover of `rows` rows of a hit each, `w` wide, under its anchor where it fits, else as low as
// the area allows; taller than the area, it scrolls. Draws its card and opens a child window for
// the rows (end it with `end_popover`). `x` and `y` are where its first row goes.
struct Popover {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
};

// The width of a row inside a popover `w` wide.
float popover_row_w(const Kit& k, float w) { return w - 2.0f * k.s(tok::kS1); }

Popover begin_popover(Kit& k, const char* id, ImVec2 anchor, bool right_aligned, float w,
                      float content_h, const Box& area) {
    const float pad = k.s(tok::kS1);
    const float h = std::min(content_h + 2.0f * pad, area.h() - 2.0f * pad);
    const float x =
        std::clamp(right_aligned ? anchor.x - w : anchor.x, area.x0 + pad, area.x1 - w - pad);
    const float y =
        std::clamp(anchor.y + pad, area.y0 + pad, std::max(area.y0 + pad, area.y1 - h - pad));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    overlay_card(k, dl, {x, y}, {x + w, y + h}, k.s(tok::kRadiusCard), col::kRaised);
    k.toast_avoid({x, y, w, h});
    ImGui::SetCursorScreenPos({x + pad, y + pad});
    ImGui::BeginChild(id, {w - 2.0f * pad, h - 2.0f * pad}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    return {at.x, at.y, popover_row_w(k, w)};
}

// `lock_axis`: a row inside scrolls sideways.
void end_popover(Kit& k, float content_h, bool lock_axis = false) {
    ImGui::SetCursorPos({0.0f, content_h});
    ImGui::Dummy({1.0f, 0.0f});
    drag_scroll(k, lock_axis);
    ImGui::EndChild();
}

// The confirm's title: one line, or as many as a long name needs (it wraps, it is never cut).
struct ConfirmTitle {
    bool wraps;
    float h;
};

ConfirmTitle measure_confirm_title(const Kit& k, const FitText& title, float size, float w) {
    const std::string_view shown = screen_text(title.view());
    const ImVec2 sz =
        k.bold->CalcTextSizeA(size, FLT_MAX, w, shown.data(), shown.data() + shown.size());
    const bool wraps = sz.y > size * 1.3f;
    return {wraps, wraps ? sz.y : size * 1.3f};
}

// `text` in `font` wrapped to `w` from `at`.
void wrapped_text(ImDrawList* dl, ImFont* font, float size, ImVec2 at, ImU32 colour,
                  const FitText& text, float w) {
    put_text(dl, font, size, at, colour, screen_text(text.view()), w);
}

void draw_confirm_title(Kit& k, ImDrawList* dl, const FitText& title, float size, ImVec2 at,
                        float w, const ConfirmTitle& head) {
    if (head.wraps) {
        wrapped_text(dl, k.bold, size, at, u32(col::kText), title, w);
    } else {
        text_at(k, dl, k.bold, size, at, col::kText, title.c_str());
    }
}

enum class ConfirmTap : std::uint8_t { None, Cancel, Delete };

// The confirm's two buttons side by side from `at`, each `bw` wide and `hit` tall, at the popup
// rule's face and words for `step`.
ConfirmTap confirm_buttons(Kit& k, int step, ImVec2 at, float bw, float hit, float gap,
                           bool can_delete) {
    const float face_h = step > 0 ? tok::kFace * tok::popup_grow(step) : 0.0f;
    const float label_pt =
        step > 0 ? tok::popup_type(tok::kLabel, step, tok::PopupText::Button) : 0.0f;
    if (action_button(k, "##confirm-cancel", icon::kClose, "Cancel", at, {bw, hit}, true, false,
                      false, false, nullptr, face_h, label_pt)) {
        return ConfirmTap::Cancel;
    }
    if (action_button(k, "##confirm-delete", icon::kClear, "Delete", {at.x + bw + gap, at.y},
                      {bw, hit}, can_delete, false, true, false, nullptr, face_h, label_pt)) {
        return ConfirmTap::Delete;
    }
    return ConfirmTap::None;
}

} // namespace

void LibraryScreen::draw_menu(Kit& k, UiModel& model, LibraryPort& port, const Box& area) {
    const float row = k.s(tok::kCell); // a row's pitch: its hit area and the dead gap
    const float w = std::min(k.s(lib_tok::kPopoverW), area.w() - 2.0f * k.s(lib_tok::kSidePad));
    int rows = 0;
    switch (over_) {
    case Over::Sort:
        rows = kBrowseSortCount;
        break;
    case Over::Group:
        rows = kBrowseGroupCount;
        break;
    case Over::View:
        rows = kBrowseViewCount + 1; // the views, then Group versions
        break;
    case Over::Actions:
        rows = 8;
        break;
    case Over::GroupMenu:
        rows = 4;
        break;
    default:
        return;
    }
    const float content_h = static_cast<float>(rows) * row - k.s(tok::kHitGap);
    const Popover pop = begin_popover(k, "##library-menu", anchor_, over_ == Over::View, w,
                                      content_h, area);
    BrowseOrder& order = model.app.library;
    float ry = pop.y;
    const float rx = pop.x;
    const float rw = pop.w;
    const auto next = [&] {
        const float at = ry;
        ry += row;
        return ImVec2{rx, at};
    };
    switch (over_) {
    case Over::Sort:
        for (int i = 0; i < kBrowseSortCount; ++i) {
            const auto so = static_cast<BrowseSort>(i);
            const bool on = order.sort == so;
            char id[24];
            std::snprintf(id, sizeof id, "##sort-%d", i);
            if (menu_row(k, id, sort_icon(so), sort_name(so),
                         on ? sort_hint(so, order.reversed) : nullptr, next(), rw, on)) {
                order = with_sort(order, so);
                over_ = Over::None;
            }
        }
        break;
    case Over::Group:
        for (int i = 0; i < kBrowseGroupCount; ++i) {
            const auto g = static_cast<BrowseGroup>(i);
            char id[24];
            std::snprintf(id, sizeof id, "##group-%d", i);
            if (menu_row(k, id, group_icon(g), group_name(g), nullptr, next(), rw,
                         order.group == g)) {
                order.group = g;
                over_ = Over::None;
            }
        }
        break;
    case Over::View:
        for (int i = 0; i < kBrowseViewCount; ++i) {
            const auto v = static_cast<BrowseView>(i);
            char id[24];
            std::snprintf(id, sizeof id, "##view-%d", i);
            if (menu_row(k, id, view_icon(v), view_name(v), nullptr, next(), rw,
                         model.app.library_view == v)) {
                model.app.library_view = v;
                over_ = Over::None;
            }
        }
        // Versions of one piece as one card; it stays open so the change shows.
        if (menu_row(k, "##view-versions", icon::kLayers, "Group versions",
                     model.app.group_versions ? "On" : "Off", next(), rw,
                     model.app.group_versions)) {
            model.app.group_versions = !model.app.group_versions;
        }
        break;
    case Over::Actions: {
        const CatalogueSong& s = port.catalogue().song(over_song_);
        const bool known = s.hash != 0;
        // Not while a move or a delete is under way.
        const bool movable = port.why_not_movable(over_song_).empty() && !port.files_busy();
        // Rename, Composer, Move and Delete act on the version the card shows: its name on the row.
        const std::string_view said = port.catalogue().version_name(over_song_);
        const char* version = said.empty() ? nullptr : said.data();
        if (menu_row(k, "##act-play", icon::kPlay, "Play", nullptr, next(), rw, false)) {
            port.open(over_song_);
            over_ = Over::None;
        }
        if (menu_row(k, "##act-heart", lib_icon::kHeart,
                     s.piece_favourite ? "Remove from favourites" : "Add to favourites", nullptr,
                     next(), rw, false, known)) {
            toggle_favourite(k, port, over_song_);
            over_ = Over::None;
        }
        if (menu_row(k, "##act-group", lib_icon::kAddTo, "Add to group", nullptr, next(), rw,
                     false, known)) {
            open_for(Over::AddToGroup, false, anchor_);
        }
        if (menu_row(k, "##act-rename", icon::kRename, "Rename", version, next(), rw, false,
                     known)) {
            start_name(port, over_song_, Edit::Rename);
        }
        if (menu_row(k, "##act-composer", lib_icon::kUser, "Set the composer", version, next(), rw,
                     false, known)) {
            start_name(port, over_song_, Edit::Composer);
        }
        if (menu_row(k, "##act-move", lib_icon::kMoveTo, "Move to a folder", version, next(), rw,
                     false, movable)) {
            folders_ = port.folders();
            open_for(Over::MoveTo, false, anchor_);
        }
        if (menu_row(k, "##act-delete", icon::kClear, "Delete", version, next(), rw, false,
                     movable)) {
            confirm_group_ = false;
            open_for(Over::Confirm, false, anchor_);
        }
        if (menu_row(k, "##act-details", lib_icon::kInfo, "Details", nullptr, next(), rw, false)) {
            open_details(port, over_song_);
        }
        break;
    }
    case Over::GroupMenu: {
        const SongGroup* g = port.groups().find(menu_group_);
        if (g == nullptr) {
            over_ = Over::None;
            break;
        }
        const auto& all = port.groups().groups();
        const bool first = !all.empty() && all.front().id == menu_group_;
        const bool last = !all.empty() && all.back().id == menu_group_;
        if (menu_row(k, "##gm-rename", icon::kRename, "Rename", nullptr, next(), rw, false)) {
            start_text(Edit::GroupName, g->name, Over::None);
        }
        if (menu_row(k, "##gm-up", lib_icon::kUp, "Move earlier", nullptr, next(), rw, false,
                     !first)) {
            port.move_group(menu_group_, -1);
            refresh_next_ = true;
        }
        if (menu_row(k, "##gm-down", lib_icon::kDown, "Move later", nullptr, next(), rw, false,
                     !last)) {
            port.move_group(menu_group_, 1);
            refresh_next_ = true;
        }
        if (menu_row(k, "##gm-delete", icon::kClear, "Delete the group", nullptr, next(), rw,
                     false)) {
            confirm_group_ = true;
            open_for(Over::Confirm, false, anchor_);
        }
        break;
    }
    default:
        break;
    }
    end_popover(k, content_h);
}

// One row of filter chips: its name, then a chip for each value the shown songs have, or that is
// on.
struct FacetRow {
    struct Chip {
        std::string_view text;
        int value = 0; // the category_bit it toggles, or the BrowseHands it picks
        bool on = false;
        const char* tip = nullptr;
        int level = 0; // 1 to 5 on a level chip, which has a star
    };
    const char* name = "";
    std::array<Chip, kSongStyleCount> chips{};
    std::size_t count = 0;
    void add(const Chip& chip) { chips[count++] = chip; }
};

namespace {

// A level chip's icon: a star in the level's colour (its word is beside it). The chip draws it in
// the place of the font glyph kStarSlot would name.
template <int Level>
void draw_level_star(const Kit& k, ImDrawList* dl, const char*, ImVec2 c, float, ImVec4, bool) {
    std::array<ImVec2, 10> pts;
    star_points(c, k.s(lib_tok::kLevelStar), pts);
    dl->AddConcavePolyFilled(pts.data(), 10,
                             u32(to_vec(level_star_colour(Level, k.high_contrast))));
}
constexpr ChipIconFn kLevelStarIcons[] = {draw_level_star<1>, draw_level_star<2>,
                                          draw_level_star<3>, draw_level_star<4>,
                                          draw_level_star<5>};
constexpr const char* kStarSlot = "star";

const char* star_slot(const FacetRow::Chip& c) { return c.level > 0 ? kStarSlot : nullptr; }

// The rows Style, Era, Level and Length, in that order (a CategoryFilter's own fields).
void category_rows(const CategoryFilter& chosen, const CategoryFilter& offered,
                   std::span<FacetRow, 4> rows) {
    rows[0].name = "Style";
    for (int i = 0; i < kSongStyleCount; ++i) {
        const auto style = static_cast<SongStyle>(i);
        const int bit = category_bit(style);
        if (((offered.styles | chosen.styles) & bit) != 0) {
            rows[0].add({song_style_name(style), bit, (chosen.styles & bit) != 0});
        }
    }
    rows[1].name = "Era";
    for (int i = 1; i < kSongEraCount; ++i) {
        const auto era = static_cast<SongEra>(i);
        const int bit = category_bit(era);
        if (((offered.eras | chosen.eras) & bit) != 0) {
            rows[1].add({song_era_name(era), bit, (chosen.eras & bit) != 0});
        }
    }
    rows[2].name = "Level";
    for (int lv = 1; lv <= kLevelStars; ++lv) {
        const int bit = level_category_bit(lv);
        if (((offered.levels | chosen.levels) & bit) != 0) {
            rows[2].add({level_word(lv), bit, (chosen.levels & bit) != 0, nullptr, lv});
        }
    }
    rows[3].name = "Length";
    static constexpr const char* kLengthTips[] = {"Under 2 minutes", "2 to 6 minutes",
                                                  "Over 6 minutes"};
    for (int i = 1; i <= 3; ++i) {
        const auto length = static_cast<SongLength>(i);
        const int bit = category_bit(length);
        if (((offered.lengths | chosen.lengths) & bit) != 0) {
            rows[3].add(
                {song_length_name(length), bit, (chosen.lengths & bit) != 0, kLengthTips[i - 1]});
        }
    }
}

// A tap on a chip of one of category_rows' rows.
void toggle_category(CategoryFilter& f, int row, int bit) {
    switch (row) {
    case 0:
        f.styles = static_cast<std::uint16_t>(f.styles ^ bit);
        break;
    case 1:
        f.eras = static_cast<std::uint8_t>(f.eras ^ bit);
        break;
    case 2:
        f.levels = static_cast<std::uint8_t>(f.levels ^ bit);
        break;
    case 3:
        f.lengths = static_cast<std::uint8_t>(f.lengths ^ bit);
        break;
    default:
        break;
    }
}

// The Filters popover's measures: the column of row names, each row's chips side by side, the
// width it wants and the height of what is in it.
struct FilterSize {
    float name_w = 0.0f;
    std::array<float, 5> row_w{};
    float w = 0.0f;
    float content_h = 0.0f;
    bool nothing = false; // no row, no quick filter and nothing to clear
};

FilterSize measure_filters(const Kit& k, std::span<const FacetRow> rows, int folded_rows,
                           bool any) {
    const float hit = k.s(tok::kHit);
    const float gap = k.s(tok::kHitGap);
    const float cs = k.s(tok::kCaption);
    FilterSize size;
    float chips_w = 0.0f;
    float shown = 0.0f;
    for (std::size_t r = 0; r < rows.size() && r < size.row_w.size(); ++r) {
        const FacetRow& row = rows[r];
        if (row.count == 0) {
            continue;
        }
        size.name_w = std::max(size.name_w, label_width(k.bold, cs, row.name));
        for (std::size_t n = 0; n < row.count; ++n) {
            const FacetRow::Chip& c = row.chips[n];
            size.row_w[r] += chip_width(k, star_slot(c), c.text) + (n > 0 ? gap : 0.0f);
        }
        chips_w = std::max(chips_w, size.row_w[r]);
        shown += 1.0f;
    }
    size.name_w += k.s(tok::kS2) + k.s(tok::kS3);
    // The longest row keeps a margin after its last chip, as the names have before them.
    size.w = std::max(k.s(lib_tok::kFiltersW),
                      size.name_w + chips_w + k.s(tok::kS2) + 2.0f * k.s(tok::kS1));
    size.nothing = shown == 0.0f && folded_rows == 0 && !any;
    float h = shown * (hit + gap);
    h += folded_rows > 0 ? cs * 1.8f + static_cast<float>(folded_rows) * (hit + gap) : 0.0f;
    h += any ? hit + gap : 0.0f;
    size.content_h = size.nothing ? hit : h - gap;
    return size;
}

} // namespace

FacetTap LibraryScreen::filter_popover(Kit& k, const Box& area, std::span<const FacetRow> rows,
                                       BrowseOrder* quick, bool any) {
    const float hit = k.s(tok::kHit);
    const float gap = k.s(tok::kHitGap);
    const float cs = k.s(tok::kCaption);
    const float head = cs * 1.8f;
    int folded_rows = 0;
    for (const FilterChip& c : kFilters) {
        folded_rows +=
            quick != nullptr && (folded_ & (1u << static_cast<unsigned>(c.filter))) != 0 ? 1 : 0;
    }
    // The names in a column of their own, then the chips; as wide as the longest row, within the
    // window. A row wider than that scrolls sideways.
    const FilterSize size = measure_filters(k, rows, folded_rows, any);
    const float w = std::min(size.w, area.w() - 2.0f * k.s(lib_tok::kSidePad));
    const float name_w = size.name_w;
    const float content_h = size.content_h;
    const Popover pop =
        begin_popover(k, "##library-filter-list", anchor_, true, w, content_h, area);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    FacetTap tap;
    float y = pop.y;
    if (size.nothing) {
        label_at(k, dl, k.regular, k.s(tok::kLabel), {pop.x, y, pop.x + pop.w, y + hit},
                 LabelAlign::Centre, col::kText3, "Nothing to filter yet");
    }
    const bool quiet = audit::quiet();
    for (std::size_t r = 0; r < rows.size() && r < filter_x_.size(); ++r) {
        const FacetRow& row = rows[r];
        if (row.count == 0) {
            continue;
        }
        label_at(k, dl, k.bold, cs, {pop.x + k.s(tok::kS2), y, pop.x + name_w, y + hit},
                 LabelAlign::Left, col::kText3, row.name);
        const Box view{pop.x + name_w, y, pop.x + pop.w, y + hit};
        sideways(k, kFilterRow - static_cast<int>(r), view, filter_x_[r], size.row_w[r] - view.w());
        ImGui::PushClipRect({view.x0, view.y0}, {view.x1, view.y1}, true);
        float x = view.x0 - filter_x_[r];
        for (std::size_t n = 0; n < row.count; ++n) {
            const FacetRow::Chip& c = row.chips[n];
            const float cw = chip_width(k, star_slot(c), c.text);
            if (x < view.x1 && x + cw > view.x0) {
                // A chip the edge cuts is shown but is not the audit's.
                audit::set_quiet(quiet || x < view.x0 - 0.5f || x + cw > view.x1 + 0.5f);
                char id[48];
                std::snprintf(id, sizeof id, "##facet-%zu-%d", r, c.value);
                ChipOpts o;
                o.on = c.on;
                o.icon = star_slot(c);
                o.draw_icon = c.level > 0 ? kLevelStarIcons[c.level - 1] : nullptr;
                if (chip(k, id, c.text, {x, y}, o)) {
                    tap.row = static_cast<int>(r);
                    tap.value = c.value;
                }
                if (c.tip != nullptr) {
                    long_press_tip(k, c.tip);
                }
            }
            x += cw + gap;
        }
        audit::set_quiet(quiet);
        ImGui::PopClipRect();
        y += hit + gap;
    }
    // The quick filters the chips row had no room for.
    if (folded_rows > 0) {
        label_at(k, dl, k.bold, cs, {pop.x + k.s(tok::kS2), y, pop.x + pop.w, y + head},
                 LabelAlign::Left, col::kText3, "Show");
        y += head;
        for (const FilterChip& c : kFilters) {
            if ((folded_ & (1u << static_cast<unsigned>(c.filter))) == 0) {
                continue;
            }
            if (menu_row(k, c.id, c.glyph_text, c.label, nullptr, {pop.x, y}, pop.w,
                         quick->filter == c.filter)) {
                quick->filter = c.filter;
            }
            y += hit + gap;
        }
    }
    if (any) {
        tap.clear = menu_row(k, "##filters-clear", lib_icon::kFunnelX, "Clear filters", nullptr,
                             {pop.x, y}, pop.w, false);
    }
    end_popover(k, content_h, true);
    return tap;
}

void LibraryScreen::draw_filters(Kit& k, UiModel& model, LibraryCatalogue& cat, const Box& area) {
    BrowseOrder& order = model.app.library;
    CategoryFilter chosen = category_filter(order);
    std::array<FacetRow, 5> rows{};
    category_rows(chosen, cat.offered().categories, std::span(rows).first<4>());
    // Hands: any, both, the left only, the right only.
    struct HandChip {
        BrowseHands hands;
        const char* text;
        const char* tip;
    };
    static constexpr HandChip kHands[] = {{BrowseHands::Both, "Both", "Both hands"},
                                          {BrowseHands::LeftOnly, "Left", "Left hand only"},
                                          {BrowseHands::RightOnly, "Right", "Right hand only"}};
    rows[4].name = "Hands";
    for (const HandChip& h : kHands) {
        const bool on = order.hands == h.hands;
        if (on || (cat.offered().hands & (1u << static_cast<unsigned>(h.hands))) != 0) {
            if (rows[4].count == 0) {
                rows[4].add(
                    {"Any", static_cast<int>(BrowseHands::Any), order.hands == BrowseHands::Any});
            }
            rows[4].add({h.text, static_cast<int>(h.hands), on, h.tip});
        }
    }
    const FacetTap tap = filter_popover(k, area, rows, &order, facet_count(order) > 0);
    if (tap.row == 4) {
        order.hands = static_cast<BrowseHands>(tap.value);
    } else if (tap.row >= 0) {
        toggle_category(chosen, tap.row, tap.value);
        order.styles = chosen.styles;
        order.eras = chosen.eras;
        order.levels = chosen.levels;
        order.lengths = chosen.lengths;
    }
    if (tap.clear) {
        clear_facets(order);
    }
}

// The same for the Get songs matches: what a catalogue's listing says, so no length or hands.
void LibraryScreen::draw_get_filters(Kit& k, LibraryPort& port, const Box& area) {
    CategoryFilter chosen = port.catalogue_filter();
    std::array<FacetRow, 4> rows{};
    category_rows(chosen, port.catalogue_offered(), rows);
    const FacetTap tap = filter_popover(k, area, rows, nullptr, !chosen.empty());
    if (tap.row < 0 && !tap.clear) {
        return;
    }
    if (tap.clear) {
        chosen = {};
    } else {
        toggle_category(chosen, tap.row, tap.value);
    }
    port.set_catalogue_filter(chosen);
    // A version chosen before may not pass: each piece shows the one the search finds.
    get_choice_.clear();
    ++get_choices_;
}

void LibraryScreen::draw_list_popover(Kit& k, LibraryPort& port, const Box& area) {
    const std::vector<std::size_t>& songs = targets(port);
    if (songs.empty()) {
        over_ = Over::None;
        return;
    }
    const float row = k.s(tok::kCell); // a row's pitch: its hit area and the dead gap
    const float w = std::min(k.s(lib_tok::kPopoverW), area.w() - 2.0f * k.s(lib_tok::kSidePad));
    const bool groups = over_ == Over::AddToGroup;
    const LibraryGroups& all = port.groups();
    const std::size_t count = groups ? all.groups().size() : folders_.size();
    // A long name wraps and its row grows; a group's row keeps room for its mark.
    const float mark_w = groups ? k.s(tok::kIconSm) + k.s(tok::kS2) : 0.0f;
    const auto name_of = [&](std::size_t r) {
        return groups                ? all.groups()[r].name.c_str()
               : folders_[r].empty() ? "My songs (the top)"
                                     : folders_[r].c_str();
    };
    const LibraryCatalogue& cat = port.catalogue();
    // How many of the cards asked about are in group `r`: a card is in when any of its versions
    // is.
    const auto cards_in = [&](std::size_t r) {
        std::size_t in = 0;
        std::vector<std::size_t> own;
        for (const std::size_t i : songs) {
            cat.piece_songs(i, own);
            bool any = false;
            for (const std::size_t v : own) {
                any = any || all.contains(all.groups()[r].id, cat.song(v).hash);
            }
            in += any ? 1 : 0;
        }
        return in;
    };
    // Each row's height as it will be drawn. A group every card is in is drawn bold, which is
    // asked only where bold would take more room.
    const float row_w = popover_row_w(k, w);
    const auto height_of = [&](std::size_t r) {
        const char* name = name_of(r);
        const float plain =
            menu_row_height(k, lib_icon::kFolder, name, nullptr, row_w, false, mark_w);
        if (!groups) {
            return plain;
        }
        const float bold =
            menu_row_height(k, lib_icon::kFolder, name, nullptr, row_w, true, mark_w);
        return bold != plain && cards_in(r) == songs.size() ? bold : plain;
    };
    list_tops_.resize(count + 1);
    float tops = 0.0f;
    for (std::size_t r = 0; r < count; ++r) {
        list_tops_[r] = tops;
        tops += height_of(r) + k.s(tok::kHitGap);
    }
    list_tops_[count] = tops;
    const float content_h = tops + row - k.s(tok::kHitGap);
    const Popover pop = begin_popover(k, "##library-list", anchor_, true, w, content_h, area);
    // Only the rows in view are drawn.
    const float scroll = ImGui::GetScrollY();
    const float view_h = ImGui::GetWindowHeight();
    const auto first = static_cast<std::size_t>(
        std::max<std::ptrdiff_t>(0, std::upper_bound(list_tops_.begin(), list_tops_.end(), scroll) -
                                        list_tops_.begin() - 1));
    // Add to group is about the piece: every version of each card goes in or out together (#215).
    const std::vector<std::size_t>& versions = groups ? piece_of(port, songs) : songs;
    for (std::size_t r = first; r < count && list_tops_[r] < scroll + view_h; ++r) {
        ImGui::PushID(static_cast<int>(r));
        const ImVec2 at{pop.x, pop.y + list_tops_[r]};
        if (groups) {
            const SongGroup& g = all.groups()[r];
            // In it: every card asked about (a check), some of them (a dash), or none.
            const std::size_t in = cards_in(r);
            const bool every = in == songs.size();
            const char* mark = every ? icon::kCheck : (in > 0 ? lib_icon::kSome : nullptr);
            if (menu_row(k, "##group-row", lib_icon::kGroup, g.name.c_str(), nullptr, at, pop.w,
                         every, true, mark_w)) {
                port.set_in_group(g.id, versions, !every);
                refresh_next_ = true;
                FitText line;
                songs_text(line, songs.size());
                line.append(every ? " out of \xE2\x80\x9C" : " in \xE2\x80\x9C");
                line.append(g.name);
                line.append("\xE2\x80\x9D");
                k.say(line.view());
            }
            if (mark != nullptr) {
                glyph(k, ImGui::GetWindowDrawList(), mark,
                      {at.x + pop.w - k.s(tok::kS3) - k.s(tok::kIconSm) * 0.5f, at.y + k.s(tok::kHit) * 0.5f},
                      k.s(tok::kIconSm), col::kAccent);
            }
        } else {
            const std::string& f = folders_[r];
            if (menu_row(k, "##folder-row", r == 0 ? icon::kHome : lib_icon::kFolder, name_of(r),
                         nullptr, at, pop.w, false)) {
                port.move_songs(songs, f);
                if (many_) {
                    stop_selecting();
                }
                over_ = Over::None;
            }
        }
        ImGui::PopID();
    }
    // A new group or folder, by name.
    const ImVec2 at{pop.x, pop.y + list_tops_[count]};
    if (groups) {
        if (menu_row(k, "##group-new", icon::kPlus, "New group", nullptr, at, pop.w, false)) {
            start_text(Edit::NewGroup, "", many_ ? Over::None : Over::Details);
        }
    } else if (menu_row(k, "##folder-new", lib_icon::kNewFolder, "New folder", nullptr, at, pop.w,
                        false)) {
        start_text(Edit::NewFolder, "", Over::None);
    }
    end_popover(k, content_h);
}

void LibraryScreen::draw_confirm(Kit& k, LibraryPort& port, const Box& area) {
    const float margin = k.s(lib_tok::kSidePad);
    const float pad = k.s(tok::kS4);
    // The popup rule: a wider window gets a larger card, title, words and buttons.
    const int step = tok::wide_step(ImGui::GetIO().DisplaySize.x);
    const float hit = k.s(tok::kHit) * tok::popup_grow(step);
    const float gap = k.s(tok::kS2);
    const float w = std::min(k.s(tok::popup_width(lib_tok::kConfirmW, step, ImGui::GetIO().DisplaySize.x / k.u)),
                             area.w() - 2.0f * margin);
    FitText title;
    FitText body;
    std::size_t n = 0;
    if (confirm_group_) {
        const SongGroup* g = port.groups().find(menu_group_);
        if (g == nullptr) {
            over_ = Over::None;
            return;
        }
        title.format("Delete \xE2\x80\x9C%s\xE2\x80\x9D?", g->name.c_str());
        body.assign("The group goes; its songs stay in the library.");
    } else {
        n = targets(port).size();
        if (n == 0) {
            over_ = Over::None;
            return;
        }
        // One card, picked or held: the confirmation names the version it deletes.
        const std::string_view said = port.catalogue().version_name(targets(port).front());
        if (n == 1 && !said.empty()) {
            title.format("Delete the %.*s version?", static_cast<int>(said.size()), said.data());
        } else {
            FitText count;
            songs_text(count, n);
            title.format("Delete %s?", count.c_str());
        }
        if (port.delete_keeps_songs()) {
            body.assign(n == 1 ? "Test run: a copy goes to a temporary folder, and the song stays."
                               : "Test run: copies go to a temporary folder, and the songs stay.");
        } else {
            body.assign(n == 1 ? "It goes to Removed songs in the settings folder, to be taken back from there."
                               : "They go to Removed songs in the settings folder, to be taken back from there.");
        }
    }
    const float ts = k.s(tok::popup_type(tok::kTitle, step, tok::PopupText::Title));
    const float bs = k.s(tok::popup_type(tok::kLabel, step, tok::PopupText::Text));
    // The title and the body on as many lines as they need: a long name wraps, it is never cut.
    const float text_w = w - 2.0f * pad;
    const ConfirmTitle head = measure_confirm_title(k, title, ts, text_w);
    const std::string_view said = screen_text(body.view());
    const ImVec2 bsz =
        k.regular->CalcTextSizeA(bs, FLT_MAX, text_w, said.data(), said.data() + said.size());
    const float h = pad * 2.0f + head.h + gap + bsz.y + k.s(tok::kS4) + hit;
    // On whole pixels, so the icons on the card (and its rows, which count from its top) sit
    // centred in their buttons.
    const float x = std::floor(area.cx() - w * 0.5f);
    const float y = std::floor(area.y0 + std::max(margin, (area.h() - h) * 0.5f));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    sheet_card(k, dl, {x, y}, {x + w, y + h}, k.s(tok::kRadiusSheet), col::kSurface);
    k.toast_avoid({x, y, w, h});
    float cy = y + pad;
    draw_confirm_title(k, dl, title, ts, {x + pad, cy}, text_w, head);
    cy += head.h + gap;
    wrapped_text(dl, k.regular, bs, {x + pad, cy}, u32(col::kText2), body, text_w);
    cy += bsz.y + k.s(tok::kS4);
    const float bw = (w - 2.0f * pad - gap) * 0.5f;
    const ConfirmTap tap =
        confirm_buttons(k, step, {x + pad, cy}, bw, hit, gap, confirm_group_ || !port.files_busy());
    if (tap == ConfirmTap::Cancel) {
        over_ = confirm_group_ || many_ ? Over::None : Over::Details;
    } else if (tap == ConfirmTap::Delete) {
        if (confirm_group_) {
            port.remove_group(menu_group_);
            refresh_next_ = true;
        } else {
            port.remove_songs(targets(port));
            if (many_) {
                stop_selecting();
            }
        }
        confirm_group_ = false;
        over_ = Over::None;
    }
}

} // namespace etude::app::ui
