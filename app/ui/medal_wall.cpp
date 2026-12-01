// SPDX-License-Identifier: GPL-3.0-or-later
#include "medal_wall.hpp"

#include "icon_audit.hpp"
#include "icons.hpp"
#include "kit_buttons.hpp"
#include "kit_card.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_label_stack.hpp"
#include "kit_press.hpp"
#include "kit_scroll.hpp"
#include "kit_segmented.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "medal_draw.hpp"
#include "progress_charts.hpp"
#include "tap.hpp"
#include "tokens.hpp"

#include <algorithm>
#include <cstdio>

namespace etude::app::ui {

namespace {

namespace w = wall_tok;

constexpr const char* kDot = " \xC2\xB7 ";

// The words under a medal: the material held and what the rule counted, or what the first tier asks.
std::string caption_of(const etude::AchievementInfo& info, int tier, std::int64_t value) {
    if (tier <= 0) {
        return etude::threshold_words(info, info.tiers[0]) + " to start";
    }
    return std::string(etude::tier_material_name(tier)) + kDot + etude::threshold_words(info, value);
}

int category_index(etude::MedalCategory c) { return static_cast<int>(c); }

// The name and the caption under a medal, measured at the whole size the kit draws them at, in `room`.
struct Under {
    WallText name;
    WallText caption;
};

Under under_medal(const Kit& k, const etude::AchievementInfo& info, const std::string& caption, float room,
                  WallLines most = {2, 2}) {
    const auto width = [&](ImFont* font) {
        return [font](const std::string& text, float pt) { return label_width(font, pt, text.c_str()); };
    };
    const float least = k.s(tok::kCaption);
    return {wall_name(std::string(info.name), k.s(tok::kBody), k.s(tok::kCaption), room, least, width(k.bold),
                      most.name),
            wall_caption(caption, k.s(tok::kCaption), room, least, width(k.regular), most.caption)};
}

// `text`'s lines, each in its own `line_h` of `slot`, from the top; a line no wrap could fit gets
// smaller type.
void draw_lines(const Kit& k, ImDrawList* dl, const Box& slot, float line_h, ImFont* font, const WallText& text,
                ImVec4 colour) {
    const float inset = k.s(tok::kHitGap) * 0.5f;
    for (int i = 0; i < text.lines; ++i) {
        const float y = slot.y0 + line_h * static_cast<float>(i);
        face_label(k, dl, font, text.pt, {slot.x0 + inset, y, slot.x1 - inset, y + line_h},
                   LabelAlign::Centre, colour, text.line[static_cast<std::size_t>(i)]);
    }
}

} // namespace

void MedalWall::refresh(const etude::MedalSet& set) {
    if (have_cache_ && cached_ == set) {
        return;
    }
    cached_ = set;
    have_cache_ = true;
    for (auto& m : members_) {
        m.clear();
    }
    for (std::size_t i = 0; i < etude::kAchievementCount; ++i) {
        const etude::AchievementInfo& info = etude::achievement_info(static_cast<etude::Achievement>(i));
        words_[i].caption = caption_of(info, set.tier[i], set.value[i]);
        members_[static_cast<std::size_t>(category_index(info.category))].push_back(static_cast<int>(i));
    }
    near_ = etude::closest_to_next(set, 3);
    for (std::size_t i = 0; i < near_.size() && i < near_have_.size(); ++i) {
        const etude::AchievementInfo& info = etude::achievement_info(near_[i].achievement);
        // "12 of 15 in a row": a unit that is a phrase is said once.
        const bool phrase =
            info.unit == etude::MedalUnit::InARow || info.unit == etude::MedalUnit::PerMode;
        near_have_[i] = (phrase ? std::to_string(near_[i].value)
                                : etude::threshold_words(info, near_[i].value)) +
                        " of " + etude::threshold_words(info, near_[i].next);
    }
    ladder_words_ = {};
}

void MedalWall::refresh_ladder(const etude::AchievementInfo& info, int held) {
    if (ladder_words_.achievement == ladder_ && ladder_words_.held == held) {
        return;
    }
    ladder_words_.achievement = ladder_;
    ladder_words_.held = held;
    ladder_words_.rule = etude::rule_words(info, std::min(held + 1, etude::kTierCount));
    for (int t = 1; t <= etude::kTierCount; ++t) {
        ladder_words_.asks[static_cast<std::size_t>(t - 1)] =
            etude::threshold_words(info, info.tiers[static_cast<std::size_t>(t - 1)]);
    }
}

bool MedalWall::press_slot(Kit& k, const WallSlot& slot, int achievement) {
    char id[40];
    std::snprintf(id, sizeof id, "##wall-medal-%d", achievement);
    // The hit area leaves half the dead gap at each side, so neighbours are never closer than `kHitGap`.
    const float half = k.s(tok::kHitGap) * 0.5f;
    const Box hit{slot.cell.x0 + half, slot.cell.y0, slot.cell.x1 - half, slot.cell.y1};
    const bool pressed = press_area(k, id, hit);
    const State st = item_state(k, ladder_ == achievement);
    draw_state(k, ImGui::GetWindowDrawList(), id, hit, hit, st, Idle::None);
    audit::note(id, {hit.x0, hit.y0}, {hit.x1, hit.y1}, InkKind::Target);
    return tapped(pressed);
}

void MedalWall::draw_tabs(Kit& k, ImDrawList* dl, const WallLayout& lay) {
    // The categories share one track with one raised pill on the chosen one (the kit's tabs).
    const int bold = tab_track(k, dl, "##wall-tabs", lay.tab, category_);
    for (int i = 0; i < static_cast<int>(kWallCategories); ++i) {
        const auto category = static_cast<etude::MedalCategory>(i);
        char id[32];
        std::snprintf(id, sizeof id, "##wall-tab-%d", i);
        const bool on = category_ == i;
        const TabHit hit = tab_cell(k, dl, id, lay.tab[static_cast<std::size_t>(i)], on);
        const Box& face = hit.pill;
        const State& st = hit.state;
        const char* name = etude::medal_category_name(category).data();
        const bool named = lay.tab_names || on;
        const float icon = k.s(tok::kIconSm);
        const float pad = k.s(tok::kS2);
        if (named) {
            // One face of the words, bold once the pill's centre has passed the middle to this cell.
            ImFont* const font = i == bold ? k.bold : k.regular;
            const float text_w = label_width(font, k.s(tok::kLabel), name);
            const float group = icon + k.s(tok::kS1) + text_w;
            const float x = face.cx() - group * 0.5f;
            glyph(k, dl, category_glyph(category), {x + icon * 0.5f, face.cy()}, icon, category_colour(category));
            const float words_x = x + icon + k.s(tok::kS1);
            const SteppedLines words = face_lines(font, k.s(tok::kLabel), k.s(tok::kCaption), name,
                                                  face.x1 - pad - words_x, face.h());
            const float line_h = lines_height(words.size, 1);
            float y = face.cy() - lines_height(words.size, words.lines->size()) * 0.5f;
            for (const std::string& line : *words.lines) {
                fade_label(k, dl, words.size, {words_x, y, face.x1 - pad, y + line_h},
                           LabelAlign::Left, line.c_str(), i == bold, hit.weight,
                           state_ink(st, col::kText2), state_ink(st, col::kText));
                y += line_h;
            }
        } else {
            glyph(k, dl, category_glyph(category), {face.cx(), face.cy()}, icon, category_colour(category));
        }
        if (hit.tapped) {
            category_ = i;
        }
    }
}

void MedalWall::draw_category(Kit& k, ImDrawList* dl, const WallLayout& lay, const etude::MedalSet& set) {
    const std::vector<int>& list = members_[static_cast<std::size_t>(category_)];
    for (int i = 0; i < lay.slots && i < static_cast<int>(list.size()); ++i) {
        const WallSlot& slot = lay.slot[static_cast<std::size_t>(i)];
        const int a = list[static_cast<std::size_t>(i)];
        const auto id = static_cast<etude::Achievement>(a);
        const etude::AchievementInfo& info = etude::achievement_info(id);
        const int tier = set.tier[static_cast<std::size_t>(a)];
        draw_medal(k, dl, id, tier, {slot.cx, slot.cy}, slot.d, true);
        const Under under = under_medal(k, info, words_[static_cast<std::size_t>(a)].caption,
                                        wall_text_room(slot.cell.w(), k.u), lay.under);
        draw_lines(k, dl, slot.name, w::kNameH * k.u, k.bold, under.name, tier > 0 ? col::kText : col::kText2);
        draw_lines(k, dl, slot.caption, w::kCaptionH * k.u, k.regular, under.caption, col::kText2);
        if (ladder_ < 0 && press_slot(k, slot, a)) {
            ladder_ = a;
        }
    }
}

void MedalWall::draw_rows(Kit& k, ImDrawList* dl, const WallLayout& lay, const etude::MedalSet& set) {
    for (int r = 0; r < lay.rows; ++r) {
        const WallLayout::Row& row = lay.row[static_cast<std::size_t>(r)];
        const auto category = static_cast<etude::MedalCategory>(r);
        dl->AddRectFilled({row.row.x0, row.row.y0}, {row.row.x1, row.row.y1}, u32(col::kFill),
                          k.s(tok::kRadiusControl));
        const float icon = k.s(tok::kIcon);
        const float pad = k.s(tok::kS2);
        const etude::MedalCategory c = category;
        const float line = k.s(tok::kLabel) * 1.4f;
        const float small = k.s(tok::kCaption) * 1.4f;
        if (lay.row_head_icon) { // a narrow body: the icon alone
            glyph(k, dl, category_glyph(category), {row.head.cx(), row.head.cy()}, icon, category_colour(category));
        } else if (lay.row_stacked) { // the icon, the name, the count: three lines round the row's middle
            const float total = icon + k.s(tok::kS1) + line + small;
            const float top = row.head.cy() - total * 0.5f;
            glyph(k, dl, category_glyph(category), {row.head.x0 + pad + icon * 0.5f, top + icon * 0.5f}, icon,
                  category_colour(category));
            const float y = top + icon + k.s(tok::kS1);
            face_label(k, dl, k.bold, k.s(tok::kLabel),
                       {row.head.x0 + pad, y, row.head.x1, y + line}, LabelAlign::Left, col::kText,
                       etude::medal_category_name(c));
            char points[40];
            std::snprintf(points, sizeof points, "%d of %d medals", etude::category_points(set, c),
                          etude::category_points_possible(c));
            face_label(k, dl, k.regular, k.s(tok::kCaption),
                       {row.head.x0 + pad, y + line, row.head.x1, y + line + small},
                       LabelAlign::Left, col::kText2, points);
        } else { // a short row: the icon and the name on one line
            glyph(k, dl, category_glyph(category), {row.head.x0 + pad + icon * 0.5f, row.head.cy()}, icon,
                  category_colour(category));
            const float x = row.head.x0 + pad + icon + k.s(tok::kS1);
            face_label(k, dl, k.bold, k.s(tok::kLabel), {x, row.head.y0, row.head.x1, row.head.y1},
                       LabelAlign::Left, col::kText, etude::medal_category_name(c));
        }
        const std::vector<int>& list = members_[static_cast<std::size_t>(r)];
        for (int i = 0; i < row.slots && i < static_cast<int>(list.size()); ++i) {
            const WallSlot& slot = row.slot[static_cast<std::size_t>(i)];
            const int a = list[static_cast<std::size_t>(i)];
            const auto id = static_cast<etude::Achievement>(a);
            const etude::AchievementInfo& info = etude::achievement_info(id);
            const int tier = set.tier[static_cast<std::size_t>(a)];
            draw_medal(k, dl, id, tier, {slot.cx, slot.cy}, slot.d, false);
            if (lay.row_names) {
                face_label(k, dl, k.regular, k.s(tok::kCaption), slot.name, LabelAlign::Centre,
                           tier > 0 ? col::kText : col::kText3, info.name);
            }
            if (ladder_ < 0 && press_slot(k, slot, a)) {
                ladder_ = a;
            }
        }
    }
}

void MedalWall::draw_strip(Kit& k, ImDrawList* dl, const WallLayout& lay) {
    if (lay.nears <= 0) {
        return;
    }
    label_at(k, dl, k.bold, k.s(tok::kCaption), lay.strip_title, LabelAlign::Left, col::kText2,
             "Closest to the next tier");
    const float radius = k.s(tok::kRadiusControl);
    const float border = k.s(w::kNearBorder);
    const float pad_x = border + k.s(tok::kS2);
    const float pad_y = border + k.s(tok::kS1);
    for (int i = 0; i < lay.nears && i < static_cast<int>(near_.size()); ++i) {
        const etude::MedalProgress& m = near_[static_cast<std::size_t>(i)];
        const Box card = lay.near[static_cast<std::size_t>(i)];
        const etude::AchievementInfo& info = etude::achievement_info(m.achievement);
        dl->AddRectFilled({card.x0, card.y0}, {card.x1, card.y1}, u32(col::kFill), radius);
        progress_border(dl, {card.x0, card.y0}, {card.x1, card.y1}, radius, border,
                        static_cast<float>(std::clamp(m.share, 0.0, 1.0)),
                        u32(category_colour(info.category)), u32(col::kHairline));
        const float d = std::min(k.s(w::kNearMedal),
                                 (card.h() - 2.0f * (border + k.s(tok::kS1) * 0.5f)) / w::kSmallFrame);
        const ImVec2 c{card.x0 + pad_x + d * 0.5f, card.cy()};
        draw_medal_of(k, dl, etude::tier_material(m.tier + 1), lucide_glyph(info.icon), c, d, false, false, 0.85f);
        const Box text{c.x + d * 0.5f + k.s(tok::kS2), card.y0 + pad_y, card.x1 - pad_x, card.y1 - pad_y};
        const StackLine top{k.bold, k.s(tok::kLabel), col::kText, info.name.data()};
        const StackLine bottom{k.regular, k.s(tok::kCaption), col::kText2,
                               near_have_[static_cast<std::size_t>(i)].c_str()};
        face_stack(k, dl, text, top, &bottom);
    }
}

void MedalWall::draw_ladder(Kit& k, ImDrawList* dl, const Box& body, const etude::MedalSet& set) {
    const auto id = static_cast<etude::Achievement>(ladder_);
    const etude::AchievementInfo& info = etude::achievement_info(id);
    const int held = set.tier[static_cast<std::size_t>(ladder_)];
    LadderLayout lay = plan_ladder(body, k.u);
    // A body too short for the card: the card scrolls in it (a drag, or the wheel).
    const bool scrolls = lay.card.y1 > body.y1 + 0.5f;
    // A tap outside the card closes the ladder, on release (read from the pointer: no hit area
    // behind the card). A swipe that starts on the card scrolls it and never closes it.
    const auto inside = [&](const ImVec2& p) {
        return p.x >= lay.card.x0 && p.x <= lay.card.x1 && p.y >= lay.card.y0 && p.y <= lay.card.y1;
    };
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !inside(io.MousePos) &&
        !inside(io.MouseClickedPos[ImGuiMouseButton_Left])) {
        ladder_ = -1;
        return;
    }
    if (scrolls) {
        const float tall = lay.card.h();
        ImGui::SetCursorScreenPos({body.x0, body.y0});
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 0.0f);
        ImGui::BeginChild("##ladder-scroll", {body.w(), body.h()}, ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
        drag_scroll(k);
        ImGui::Dummy({body.w(), tall});
        const float up = ImGui::GetScrollY();
        lay = plan_ladder({body.x0, body.y0 - up, body.x1, body.y1 - up}, k.u);
        dl = ImGui::GetWindowDrawList();
    }
    dl->AddRectFilled({lay.card.x0, lay.card.y0}, {lay.card.x1, lay.card.y1}, u32(col::kSurface),
                      k.s(tok::kRadiusControl) + k.s(tok::kS1));
    dl->AddRect({lay.card.x0, lay.card.y0}, {lay.card.x1, lay.card.y1}, u32(with_alpha(col::kText, 0.14f)),
                k.s(tok::kRadiusControl) + k.s(tok::kS1), 0, k.s(tok::kHairline));
    refresh_ladder(info, held);
    const std::string& rule = ladder_words_.rule;
    if (lay.one_line) { // the name, then the rule, on one line
        name_and_title(k, dl, lay.title, k.s(tok::kBody), info.name.data(), rule.c_str(), col::kText);
    } else {
        face_label(k, dl, k.bold, k.s(tok::kTitle), lay.title, LabelAlign::Left, col::kText,
                   info.name);
        face_label(k, dl, k.regular, k.s(tok::kBody), lay.rule, LabelAlign::Left, col::kText2,
                   rule);
    }
    ImGui::SetCursorScreenPos({lay.close.x0, lay.close.y0});
    if (icon_action(k, "##wall-ladder-close", icon::kClose, "Close", lay.close.w(), true)) {
        ladder_ = -1;
    }
    for (int t = 1; t <= etude::kTierCount; ++t) {
        const WallSlot& slot = lay.rung[static_cast<std::size_t>(t - 1)];
        const bool reached = t <= held;
        if (t == held) {
            const Box cell = slot.cell;
            dl->AddRect({cell.x0 + k.s(tok::kS1) * 0.5f, cell.y0}, {cell.x1 - k.s(tok::kS1) * 0.5f, cell.y1},
                        u32(category_colour(info.category)), k.s(tok::kRadiusControl), 0, k.s(tok::kFocusRing));
        }
        draw_medal_of(k, dl, etude::tier_material(t), lucide_glyph(info.icon), {slot.cx, slot.cy}, slot.d, false,
                      false, reached ? 1.0f : 0.35f);
        face_label(k, dl, k.bold, k.s(tok::kCaption), slot.name, LabelAlign::Centre,
                   reached ? col::kText : col::kText3, etude::tier_material_name(t));
        face_label(k, dl, k.regular, k.s(tok::kCaption), slot.caption, LabelAlign::Centre,
                   col::kText2, ladder_words_.asks[static_cast<std::size_t>(t - 1)]);
    }
    if (scrolls) {
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }
}

// The lines the chosen category's names and captions need, so its medals stand level.
WallLines MedalWall::lines_under(const Kit& k, const Box& body,
                                 const std::array<int, kWallCategories>& counts) const {
    WallLines out;
    const float room = wall_text_room(wall_cell_w(body, k.u, counts[static_cast<std::size_t>(category_)]), k.u);
    for (const int a : members_[static_cast<std::size_t>(category_)]) {
        const etude::AchievementInfo& info = etude::achievement_info(static_cast<etude::Achievement>(a));
        const Under under = under_medal(k, info, words_[static_cast<std::size_t>(a)].caption, room);
        out.name = std::max(out.name, under.name.lines);
        out.caption = std::max(out.caption, under.caption.lines);
    }
    // The rows view's names, at the floor they are drawn at, in a medal's cell.
    const float cell_w = wall_detail::row_cell_w(body, k.u);
    const float size = label_size(k.s(tok::kCaption));
    std::size_t rows_name = 1;
    for (std::size_t i = 0; i < etude::kAchievementCount; ++i) {
        const std::string_view name =
            etude::achievement_info(static_cast<etude::Achievement>(i)).name;
        rows_name = std::max(rows_name, wrapped_count(k.regular, size, name, cell_w));
        out.row_names_fit = out.row_names_fit && widest_word(k.regular, size, name) <= cell_w;
    }
    if (rows_name > 1) {
        out.row_name_h = lines_height(size, rows_name);
    }
    // The cards' words beside their medal (draw_strip's box).
    const float near_text = wall_near_w(body.w(), k.u) - k.s(w::kNearMedal) -
                            3.0f * k.s(tok::kS2) - 2.0f * k.s(w::kNearBorder);
    for (std::size_t i = 0; i < near_.size() && i < near_have_.size(); ++i) {
        out.near_words_h =
            std::max(out.near_words_h,
                     floor_height(k, k.bold, etude::achievement_info(near_[i].achievement).name,
                                  k.regular, near_have_[i], near_text));
    }
    return out;
}

void MedalWall::draw(Kit& k, ImDrawList* dl, const Box& body, etude::AppSettings& app,
                     const etude::ProgressView& shown) {
    const etude::MedalSet& set = shown.me.medals;
    refresh(set);
    recent_.update(shown, app);
    std::array<int, kWallCategories> counts{};
    for (std::size_t i = 0; i < counts.size(); ++i) {
        counts[i] = static_cast<int>(members_[i].size());
    }
    if (ladder_ >= 0) { // the ladder has the body to itself: no words of the wall under its card
        draw_ladder(k, dl, body, set);
        return;
    }
    // The rows view needs every row a hit tall: a short body shows the category view whatever was
    // chosen.
    const BadgeWallView view = wall_rows_fit(body, k.u) ? app.badge_wall_view : BadgeWallView::Category;
    const WallLines under = lines_under(k, body, counts);
    // The wall takes what the recent medals leave; where that is too little for it, it keeps the
    // whole body's room under them and the page scrolls.
    const float above = recent_.height(k, body.w());
    const Box rest{body.x0, body.y0 + above, body.x1, body.y1};
    const bool shares =
        view == BadgeWallView::Rows ? wall_rows_fit(rest, k.u) : !wall_short(rest, k.u);
    const float room = shares ? rest.h() : body.h();
    const auto plan = [&](float top) {
        return plan_wall({body.x0, top + above, body.x1, top + above + room}, k.u, view, counts,
                         category_, static_cast<int>(near_.size()), under);
    };
    WallLayout lay = plan(body.y0);
    float top = body.y0;
    // A short body: the page scrolls under the header (a drag, or the wheel).
    const float tall = above + std::max(room, lay.height);
    const bool scrolls = tall > body.h() + 0.5f;
    if (scrolls) {
        ImGui::SetCursorScreenPos({body.x0, body.y0});
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 0.0f);
        ImGui::BeginChild("##wall-scroll", {body.w(), body.h()}, ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
        drag_scroll(k, true); // a sideways drag is the recent row's
        ImGui::Dummy({body.w(), tall});
        top = body.y0 - ImGui::GetScrollY();
        lay = plan(top);
        dl = ImGui::GetWindowDrawList();
    }
    recent_.draw(k, {body.x0, top, body.x1, top + above}, body, !scrolls);
    if (view == BadgeWallView::Rows) {
        draw_rows(k, dl, lay, set);
    } else {
        draw_tabs(k, dl, lay);
        draw_category(k, dl, lay, set);
        draw_strip(k, dl, lay);
    }
    if (scrolls) {
        ImGui::EndChild();
        ImGui::PopStyleVar();
    }
}

} // namespace etude::app::ui
