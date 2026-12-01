// SPDX-License-Identifier: GPL-3.0-or-later
// The practice list popover and a section's menu of the section band
// (section_band.hpp).
#include "section_band.hpp"

#include "bar.hpp"
#include "icons.hpp"
#include "kit_buttons.hpp"
#include "kit_card.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_disclosure.hpp"
#include "kit_hands.hpp"
#include "kit_icon.hpp"
#include "kit_icon_toggle.hpp"
#include "kit_label_stack.hpp"
#include "kit_rows.hpp"
#include "kit_scroll.hpp"
#include "kit_sliders.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "plan_list_layout.hpp"
#include "sections_ui.hpp"
#include "tap.hpp"
#include "tokens.hpp"

#include "etude/editor_layout.hpp"
#include "etude/level_stars.hpp"
#include "etude/roll_view.hpp"
#include "etude/section_overview.hpp"
#include "etude/transport.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>

namespace etude::app::ui {
namespace {

std::size_t index_of(const SectionsView& v, SectionId id) {
    for (std::size_t i = 0; i < v.sections.size(); ++i) {
        if (v.sections[i].id == id) {
            return i;
        }
    }
    return v.sections.size();
}

// A wrapped paragraph in `size`, `colour`, `max_w` wide; returns its height.
float paragraph(Kit& k, ImDrawList* dl, ImVec2 pos, float max_w, float size, ImVec4 colour,
                std::string_view text) {
    text = screen_text(text);
    const char* end = text.data() + text.size();
    const ImVec2 ts = k.regular->CalcTextSizeA(size, FLT_MAX, max_w, text.data(), end);
    put_text(dl, k.regular, size, {std::round(pos.x), std::round(pos.y)}, u32(colour), text, max_w);
    return ts.y;
}

// How tall a two-line row needs to be for `top` and `bottom` wrapped to `max_w` (at least a hit).
// A line whose widest word does not fit `max_w` is left off rather than broken mid-word.
float two_lines_height(const Kit& k, float max_w, std::string_view top, bool bold_top,
                       std::string_view bottom) {
    const float hit = k.s(tok::kHit);
    const float s1 = k.s(tok::kLabel);
    const float s2 = k.s(tok::kCaption);
    ImFont* top_font = bold_top ? k.bold : k.regular;
    const bool top_ok = !top.empty() && widest_word(top_font, s1, top) <= max_w + 0.5f;
    const bool bot_ok = !bottom.empty() && widest_word(k.regular, s2, bottom) <= max_w + 0.5f;
    const std::size_t n1 = top_ok ? wrapped_count(top_font, s1, top, max_w) : 0;
    const std::size_t n2 = bot_ok ? wrapped_count(k.regular, s2, bottom, max_w) : 0;
    if (n1 <= 1 && n2 <= 1) {
        return hit;
    }
    return std::max(hit, lines_height(s1, n1) + lines_height(s2, n2) + 2.0f * k.s(tok::kS2));
}

// Two lines of text in a row `h` tall from `x`: `top` in the label size, `bottom` in the caption
// size under it, wrapped whole when either does not fit one line (left off if a word is wider than
// `max_w`).
void two_lines(Kit& k, ImDrawList* dl, float x, float y, float h, float max_w, std::string_view top,
               bool bold_top, std::string_view bottom) {
    const float s1 = k.s(tok::kLabel);
    const float s2 = k.s(tok::kCaption);
    ImFont* top_font = bold_top ? k.bold : k.regular;
    const bool top_ok = !top.empty() && widest_word(top_font, s1, top) <= max_w + 0.5f;
    const bool bot_ok = !bottom.empty() && widest_word(k.regular, s2, bottom) <= max_w + 0.5f;
    if (!top_ok && !bot_ok) {
        return;
    }
    const std::vector<std::string>* top_lines =
        top_ok ? &wrapped_lines(top_font, s1, top, max_w) : nullptr;
    const std::vector<std::string>* bot_lines =
        bot_ok ? &wrapped_lines(k.regular, s2, bottom, max_w) : nullptr;
    const std::size_t n1 = top_lines != nullptr ? top_lines->size() : 0;
    const std::size_t n2 = bot_lines != nullptr ? bot_lines->size() : 0;
    if (n1 <= 1 && n2 <= 1) {
        const StackLine top_line{top_font, s1, col::kText,
                                 n1 == 1 ? (*top_lines)[0].c_str() : ""};
        const StackLine bottom_line{k.regular, s2, col::kText3,
                                    n2 == 1 ? (*bot_lines)[0].c_str() : ""};
        const Box slot{x, y, x + max_w, y + h};
        if (n1 == 1) {
            label_stack(k, dl, slot, top_line, n2 == 1 ? &bottom_line : nullptr);
        } else if (n2 == 1) {
            label_stack(k, dl, slot, bottom_line, nullptr);
        }
        return;
    }
    const float top_h = n1 > 0 ? lines_height(s1, n1) : 0.0f;
    const float bot_h = n2 > 0 ? lines_height(s2, n2) : 0.0f;
    const float all_h = top_h + bot_h;
    const float ty = y + (h - all_h) * 0.5f;
    if (n1 > 0) {
        label_lines(k, dl, top_font, s1, {x, ty, x + max_w, ty + top_h}, LabelAlign::Left,
                    col::kText, *top_lines);
    }
    if (n2 > 0) {
        label_lines(k, dl, k.regular, s2, {x, ty + top_h, x + max_w, ty + all_h}, LabelAlign::Left,
                    col::kText3, *bot_lines);
    }
}

// A list row: the whole row is its hit and its face; `on` draws it selected. Returns true on a tap.
bool list_row(Kit& k, const char* id, ImVec2 pos, float w, float h, bool on) {
    ImGui::SetCursorScreenPos(pos);
    const bool pressed = ImGui::InvisibleButton(id, {std::max(1.0f, w), h});
    const State st = item_state(k, on);
    const Box row{pos.x, pos.y, pos.x + w, pos.y + h};
    const Box face{pos.x, pos.y + k.s(tok::kInset), pos.x + w, pos.y + h - k.s(tok::kInset)};
    draw_state(k, ImGui::GetWindowDrawList(), id, face, row, st);
    return pressed;
}

// The taps on a row of two buttons side by side.
struct Pair {
    bool a = false;
    bool b = false;
};

// A popover card's window at `pos`, `size`: the card drawn behind its body; the toast keeps off it.
bool begin_card(Kit& k, const char* id, ImVec2 pos, ImVec2 size) {
    k.toast_avoid({pos.x, pos.y, size.x, size.y});
    if (!begin_layer(id, pos, size)) {
        return false;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    overlay_card(k, dl, pos, {pos.x + size.x, pos.y + size.y}, k.s(tok::kRadiusCard),
                 col::kSurface);
    return true;
}

// A tap that began outside the card and outside the band, released without movement: the popover
// closes.
bool tapped_away(ImVec2 min, ImVec2 max, const RectF& band) {
    if (!tapped_away_from(min, max)) {
        return false;
    }
    const ImVec2 m = tap_start();
    return !(m.x >= band.x && m.x <= band.right() && m.y >= band.y && m.y <= band.bottom());
}


} // namespace

namespace {

// The title and how many items there are.
void plan_title(Kit& k, const SectionsView& v, float inner) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float size = k.s(tok::kLabel);
    text_at(k, dl, k.bold, size, {p.x, p.y}, col::kText, "Practice list");
    FitText count;
    count.format(v.plan.size() == 1 ? "%zu section" : "%zu sections", v.plan.size());
    const ImVec2 cs = text_size(k.regular, k.s(tok::kCaption), count.c_str());
    text_at(k, dl, k.regular, k.s(tok::kCaption), {p.x + inner - cs.x, p.y}, col::kText3,
            count.c_str());
    ImGui::Dummy({inner, text_size(k.bold, size, "P").y + k.s(tok::kS2)});
}

// The items, a row each, a hit tall (the item spacing keeps the dead gap). `focus` is the one
// being edited.
void plan_rows(Kit& k, const SectionsView& v, float inner, std::size_t& focus,
               std::string& title_buf) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float hit = k.s(tok::kHit);
    if (v.plan.empty()) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float ph = paragraph(k, dl, p, inner, k.s(tok::kLabel), col::kText2,
                                   "The list is empty. Hold a section on the band and add it, "
                                   "or add them all below.");
        ImGui::Dummy({inner, ph + k.s(tok::kS2)});
    }
    for (std::size_t i = 0; i < v.plan.size(); ++i) {
        const PlanRow& r = v.plan[i];
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImGui::PushID(static_cast<int>(i));
        const bool item_running = v.plan_running && v.plan_item == static_cast<int>(i);
        char prefix[32];
        const int n = std::snprintf(prefix, sizeof prefix, "%zu  ", i + 1);
        title_buf.clear();
        if (n > 0) {
            title_buf.append(prefix, static_cast<std::size_t>(n));
        }
        title_buf.append(r.name);
        const float text_x = pos.x + k.s(tok::kS3);
        const float text_w = std::max(1.0f, inner - k.s(tok::kS3) - (item_running ? hit : 0.0f));
        const float row_h = two_lines_height(k, text_w, title_buf, item_running, r.detail);
        if (list_row(k, "##plan-row", pos, inner, row_h, i == focus)) {
            focus = i;
        }
        two_lines(k, dl, text_x, pos.y, row_h, text_w, title_buf, item_running, r.detail);
        if (item_running) {
            glyph(k, dl, icon::kPlay, {pos.x + inner - hit * 0.5f, pos.y + row_h * 0.5f},
                  k.s(tok::kIconSm), col::kAccent);
        }
        ImGui::PopID();
        ImGui::SetCursorScreenPos({pos.x, pos.y + row_h});
        ImGui::Dummy({inner, 0.0f});
    }
}

// Start or Stop, then skip back and forward: the card's footer, outside the scrolling list.
void plan_footer(Kit& k, SectionsPort& sp, const SectionsView& v, float inner) {
    const float hit = k.s(tok::kHit);
    const float gap = k.s(tok::kS2);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float skip_w = hit;
    const float main_w = inner - 2.0f * skip_w - 2.0f * gap;
    const ImVec2 at{pos.x, pos.y + gap};
    if (v.plan_running) {
        if (action_button(k, "##plan-stop", icon::kStop, v.run_active ? "End" : "Stop", at,
                          {main_w, hit}, true, false, true)) {
            sp.plan_stop(k.now_ns);
        }
    } else if (action_button(k, "##plan-start", icon::kPlay, "Start", at, {main_w, hit},
                             !v.plan.empty(), true)) {
        sp.plan_start(k.now_ns);
        k.say(sp.take_message());
    }
    ImGui::BeginDisabled(!v.plan_running);
    if (icon_toggle(k, "##plan-prev", icon::kPrevious, "Previous section",
                    {at.x + main_w + gap + skip_w * 0.5f, at.y + hit * 0.5f}, {skip_w, hit},
                    k.s(tok::kFace), false, true) &&
        v.plan_running) {
        sp.plan_skip(-1, k.now_ns);
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(!v.plan_running || (v.run_active && !v.run_can_skip));
    if (icon_toggle(k, "##plan-next", icon::kSkipNext, "Next section",
                    {at.x + main_w + 2.0f * gap + skip_w * 1.5f, at.y + hit * 0.5f}, {skip_w, hit},
                    k.s(tok::kFace), false, true) &&
        v.plan_running) {
        sp.plan_skip(1, k.now_ns);
    }
    ImGui::EndDisabled();
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({inner, hit + gap});
}

// Add every section, or clear the list.
void plan_list_buttons(Kit& k, SectionsPort& sp, const SectionsView& v, float inner) {
    const float hit = k.s(tok::kHit);
    const float gap = k.s(tok::kS2);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float half = (inner - gap) * 0.5f;
    const ImVec2 at{pos.x, pos.y + gap};
    if (action_button(k, "##plan-all", icon::kListPlus, "Add all", at, {half, hit},
                      !v.sections.empty())) {
        sp.plan_add_all();
    }
    if (action_button(k, "##plan-clear", icon::kTrash, "Clear", {at.x + half + gap, at.y},
                      {half, hit}, !v.plan.empty(), false, true, true, "Tap to clear")) {
        sp.plan_clear();
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({inner, hit + gap});
}

// The item being edited: its passes and speed-up, and its place in the list.
void plan_item_editor(Kit& k, SectionsPort& sp, const SectionsView& v, float inner,
                      std::size_t& focus) {
    const float hit = k.s(tok::kHit);
    const float gap = k.s(tok::kS2);
    const PlanRow& row = v.plan[focus];
    PlanItem item = row.item;
    bool stepped = false;
    bool toggled = false;
    FitText item_title;
    item_title.format("Item %zu \xC2\xB7 %s", focus + 1, row.name.c_str());
    section(k, item_title.c_str());
    stepped |= stepper_row(k, icon::kRepeat, "Passes", &item.repeats, 0, kMaxPlanRepeats,
                           Unit::Times);
    toggled |= switch_row(k, icon::kCheck, "Clean passes only", &item.clean_passes_only,
                          "A pass with a wrong or missed note does not count. With 0 "
                          "passes the section stays until you skip it.");
    toggled |= switch_row(k, icon::kGauge, "Speed-up", &item.speed_up.enabled);
    if (item.speed_up.enabled) {
        stepped |= stepper_row(k, nullptr, "Start", &item.speed_up.start_percent, 25,
                               kMaxSpeedPercent, Unit::Percent, 0, std::nullopt,
                               kSpeedStepPercent);
        stepped |= stepper_row(k, nullptr, "Step", &item.speed_up.step_percent, 5, 25,
                               Unit::Percent, 0, std::nullopt, kSpeedStepPercent);
        stepped |= stepper_row(k, nullptr, "Up to", &item.speed_up.max_percent, 25,
                               kMaxSpeedPercent, Unit::Percent, 0, std::nullopt,
                               kSpeedStepPercent);
    }
    if (stepped || toggled) {
        // The grid the transport takes: steps of 5, the top not under the start.
        item.speed_up.start_percent = (item.speed_up.start_percent / 5) * 5;
        item.speed_up.max_percent =
            std::max(item.speed_up.start_percent, (item.speed_up.max_percent / 5) * 5);
        // Steps while one stepper button stays held share its press serial and merge into one
        // undo entry.
        const std::uint64_t group = stepped && !toggled && held_still() ? tap_serial() : 0;
        sp.plan_set(focus, item, group);
    }
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float third = (inner - 2.0f * gap) / 3.0f;
    if (action_button(k, "##item-up", icon::kArrowUp, "Up", pos, {third, hit}, focus > 0)) {
        sp.plan_move(focus, focus - 1);
        --focus;
    }
    if (action_button(k, "##item-down", icon::kArrowDown, "Down", {pos.x + third + gap, pos.y},
                      {third, hit}, focus + 1 < v.plan.size())) {
        sp.plan_move(focus, focus + 1);
        ++focus;
    }
    if (action_button(k, "##item-remove", icon::kTrash, "Remove",
                      {pos.x + 2.0f * (third + gap), pos.y}, {third, hit}, true, false, true)) {
        sp.plan_remove(focus);
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({inner, hit + gap});
}

// The hand path: right hand, then left, then both, for the looped section or the song.
void plan_hand_path(Kit& k, SectionsPort& sp, const SectionsView& v, float inner,
                    std::string& hand_path_buf) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float hit = k.s(tok::kHit);
    const float gap = k.s(tok::kS2);
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float cpad = k.s(tok::kS3);
    const float text_w = inner - 2.0f * cpad;
    const float body_size = k.s(tok::kLabel);
    const float body_h =
        k.regular->CalcTextSizeA(body_size, FLT_MAX, text_w, screen_text(v.hand_hint.c_str())).y;
    const float btn_h = v.hand_can_apply ? hit : 0.0f;
    const float hand = k.s(tok::kIconSm);
    const float pair_w = hand_pair_width(hand);
    const float label_x = pos.x + cpad + pair_w + k.s(tok::kS2);
    const float label_right = disclosure_label_right(k, pos, {inner, hit});
    const float label_w = std::max(1.0f, label_right - label_x);
    hand_path_buf.assign("Hand path \xC2\xB7 ");
    hand_path_buf.append(v.hand_scope);
    const float cap = k.s(tok::kCaption);
    const bool head_ok = widest_word(k.bold, cap, hand_path_buf) <= label_w + 0.5f;
    const std::vector<std::string>* head_lines =
        head_ok ? &wrapped_lines(k.bold, cap, hand_path_buf, label_w) : nullptr;
    const float head_h =
        !head_ok || head_lines->size() <= 1
            ? hit
            : std::max(hit, lines_height(cap, head_lines->size()) + 2.0f * k.s(tok::kS2));
    const Disclosure fold = disclosure_tap(k, "##hand-path-fold", pos, {inner, head_h}, false);
    const float card_h =
        fold.open ? head_h + body_h + (btn_h > 0.0f ? gap + btn_h : 0.0f) + cpad : head_h;
    // A plain face, not `card`: the list scrolls, and a card draws past the window's clip.
    dl->AddRectFilled(pos, {pos.x + inner, pos.y + card_h}, u32(col::kRaised),
                      k.s(tok::kRadiusControl));
    hand_pair(k, dl, {pos.x + cpad + pair_w * 0.5f, pos.y + head_h * 0.5f}, hand, col::kText2);
    if (head_ok) {
        label_lines(k, dl, k.bold, cap, {label_x, pos.y, label_right, pos.y + head_h},
                    LabelAlign::Left, col::kText3, *head_lines);
    }
    disclosure_chevron(k, fold, pos, {inner, head_h});
    if (fold.open) {
        const float ty = pos.y + head_h;
        paragraph(k, dl, {pos.x + cpad, ty}, text_w, body_size, col::kText, v.hand_hint);
        if (v.hand_can_apply) {
            FitText use;
            use.format("Use %s", v.hand_apply.c_str());
            if (action_button(k, "##hand-apply", icon::kCheck, use.c_str(),
                              {pos.x + cpad, ty + body_h + gap}, {text_w, btn_h}, true, true)) {
                sp.apply_hand_path(k.now_ns);
                k.say(sp.take_message());
            }
        }
    }
    ImGui::SetCursorScreenPos(pos);
    ImGui::Dummy({inner, card_h});
}

} // namespace

void SectionBand::list_popover(Kit& k, SectionsPort& sp, const BandPlace& place, float anchor_x) {
    const SectionsView& v = sp.view();
    const float margin = k.s(tok::kS3);
    const float w = std::min(place.display_w - 2.0f * margin, k.s(kBandListW));
    const float x = std::clamp(anchor_x - w * 0.5f, margin, place.display_w - w - margin);
    const float y = place.below + k.s(tok::kS2);
    const float max_h = place.keyboard_top - y - k.s(tok::kS2);
    const float pad = k.s(tok::kS3);
    // Closed where the card could not keep the footer and one whole row.
    if (max_h < plan_list_min_h(pad, k.s(tok::kS2), k.s(tok::kHit))) {
        list_open_ = false;
        return;
    }
    // The title, the list that scrolls, and the footer with Start: the footer is never inside the
    // scrolling part, so it stays whole whatever the list's length.
    const PlanListLayout lay =
        plan_list_layout({max_h, pad, text_size(k.bold, k.s(tok::kLabel), "P").y, k.s(tok::kS2),
                          k.s(tok::kHit), list_h_});
    if (plan_focus_ >= v.plan.size()) {
        plan_focus_ = v.plan.empty() ? 0 : v.plan.size() - 1;
    }
    if (v.plan_running && v.plan_item >= 0) {
        plan_focus_ = static_cast<std::size_t>(v.plan_item); // the editor follows the list
    }
    if (begin_card(k, "##band-list-card", {x, y}, {w, lay.h})) {
        ImGui::SetCursorScreenPos({x + pad, y + pad});
        ImGui::BeginChild("##band-list-body", {w - 2.0f * pad, lay.h - 2.0f * pad},
                          ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        const float inner = ImGui::GetContentRegionAvail().x;
        const float body_top = ImGui::GetCursorScreenPos().y;
        if (lay.title) {
            plan_title(k, v, inner);
        }
        // Placed by the layout's numbers, not by the cursor, which adds the item spacing.
        ImGui::SetCursorScreenPos({x + pad, body_top + lay.title_h});
        ImGui::BeginChild("##band-list-scroll", {inner, std::max(1.0f, lay.scroll_h)},
                          ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        const float top = ImGui::GetCursorScreenPos().y;
        plan_rows(k, v, inner, plan_focus_, row_title_buf_);
        plan_list_buttons(k, sp, v, inner);
        if (!v.plan.empty()) {
            plan_item_editor(k, sp, v, inner, plan_focus_);
        }
        plan_hand_path(k, sp, v, inner, hand_path_buf_);
        list_h_ = ImGui::GetCursorScreenPos().y - top;
        drag_scroll(k);
        ImGui::EndChild();
        ImGui::SetCursorScreenPos({x + pad, body_top + lay.title_h + lay.scroll_h});
        plan_footer(k, sp, v, inner);
        ImGui::EndChild();
    }
    ImGui::End();
    if (opened_frame_ != ImGui::GetFrameCount() &&
        tapped_away({x, y}, {x + w, y + lay.h},
                    {0.0f, place.band.y, place.display_w, place.below - place.band.y})) {
        list_open_ = false;
    }
}

void SectionBand::menu_popover(Kit& k, SectionsPort& sp, const BandPlace& place) {
    const SectionsView& v = sp.view();
    const std::size_t index = index_of(v, menu_section_);
    if (index >= v.sections.size()) {
        menu_open_ = false; // the section went away
        return;
    }
    const SectionRow& r = v.sections[index];
    const float margin = k.s(tok::kS3);
    const float w = std::min(place.display_w - 2.0f * margin, k.s(kBandMenuW));
    const float x = std::clamp(menu_anchor_x_ - w * 0.5f, margin, place.display_w - w - margin);
    const float y = place.below + k.s(tok::kS2);
    const float max_h = place.keyboard_top - y - k.s(tok::kS2);
    const float pad = k.s(tok::kS3);
    const float h = std::min(max_h, menu_h_ > 0.0f ? menu_h_ + 2.0f * pad : max_h);
    const float hit = k.s(tok::kHit);
    const float gap = k.s(tok::kS2);
    bool done = false;
    if (begin_card(k, "##band-menu-card", {x, y}, {w, std::max(h, hit)})) {
        ImGui::SetCursorScreenPos({x + pad, y + pad});
        ImGui::BeginChild("##band-menu-body", {w - 2.0f * pad, std::max(h - 2.0f * pad, hit)},
                          ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float inner = ImGui::GetContentRegionAvail().x;
        const float top = ImGui::GetCursorScreenPos().y;
        // The section: its colour, name and where it is. Delete is the icon at the end of this
        // row, kDestructiveGap from every other action (the rows below start that far down), and
        // takes a second tap; the toast it leaves offers Undo.
        {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float dot = k.s(tok::kS2);
            const float text_w = std::max(1.0f, inner - dot - k.s(tok::kS2) - hit);
            const float row_h = two_lines_height(k, text_w, r.label, true, r.detail);
            dl->AddCircleFilled({p.x + dot * 0.5f, p.y + row_h * 0.5f}, dot * 0.5f,
                                u32(band_tint(index)), 12);
            two_lines(k, dl, p.x + dot + k.s(tok::kS2), p.y, row_h, text_w, r.label, true,
                      r.detail);
            ImGui::SetCursorScreenPos({p.x + inner - hit, p.y + (row_h - hit) * 0.5f});
            const ImGuiID delete_id = ImGui::GetID("##menu-delete");
            const bool delete_armed = armed(k, delete_id);
            if (icon_action(k, "##menu-delete", icon::kTrash,
                            delete_armed ? "Tap again to delete" : "Delete", hit, true, true,
                            delete_armed)) {
                if (delete_armed) {
                    const std::uint32_t before = sp.edit_serial();
                    sp.erase_section(r.id, k.now_ns);
                    k.say_edit(before);
                    k.confirm_id = 0;
                    done = true;
                } else {
                    k.confirm_id = delete_id;
                    k.confirm_until = k.now + 3.0;
                    k.say("Tap again to delete");
                }
            }
            ImGui::SetCursorScreenPos(p);
            ImGui::Dummy({inner, row_h + std::max(k.s(kDestructiveGap) - gap, 0.0f)});
        }
        const float half = (inner - gap) * 0.5f;
        // A row of two actions, or one action across the card when `id_b` is null.
        const auto row = [&](const char* id_a, const char* icon_a, const char* label_a, bool en_a,
                             const char* id_b, const char* icon_b, const char* label_b, bool en_b) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const ImVec2 at{p.x, p.y + gap};
            Pair out;
            const float a_w = id_b != nullptr ? half : inner;
            out.a = action_button(k, id_a, icon_a, label_a, at, {a_w, hit}, en_a);
            if (id_b != nullptr) {
                out.b = action_button(k, id_b, icon_b, label_b, {at.x + half + gap, at.y},
                                      {half, hit}, en_b);
            }
            ImGui::SetCursorScreenPos(p);
            ImGui::Dummy({inner, hit + gap});
            return out;
        };
        const bool has_next = index + 1 < v.sections.size();
        Pair p = row("##menu-rename", icon::kRename, "Rename", true, "##menu-join", icon::kMerge,
                     "Join next", has_next);
        if (p.a) {
            open_section_rename(r.id, r.custom_name ? r.label : "");
            done = true;
        }
        if (p.b) {
            const std::uint32_t before = sp.edit_serial();
            sp.merge_with_next(r.id, k.now_ns);
            k.say_edit(before);
            done = true;
        }
        p = row("##menu-list", icon::kListPlus, "Add to list", true, "##menu-lane", icon::kUnfold,
                "Edit cuts", true);
        if (p.a) {
            sp.plan_add(r.id);
            k.say("Added to the practice list");
            done = true;
        }
        if (p.b) {
            lane_ = true;
            done = true;
        }
        // Undo, with the loop's save beside it when there is a loop to save.
        if (v.loop_can_be_saved) {
            p = row("##menu-undo", icon::kUndo, "Undo", v.can_undo, "##menu-save-loop", icon::kSave,
                    "Save loop", true);
        } else {
            p = row("##menu-undo", icon::kUndo, "Undo", v.can_undo, nullptr, nullptr, nullptr,
                    false);
        }
        if (p.a) {
            sp.undo(k.now_ns);
            k.say(sp.take_message());
            done = true;
        }
        if (p.b) {
            sp.save_loop_as_section(k.now_ns);
            k.say(sp.take_message());
            done = true;
        }
        menu_h_ = ImGui::GetCursorScreenPos().y - top;
        drag_scroll(k);
        ImGui::EndChild();
    }
    ImGui::End();
    if (done || (opened_frame_ != ImGui::GetFrameCount() &&
                 tapped_away({x, y}, {x + w, y + h},
                             {0.0f, place.band.y, place.display_w, place.below - place.band.y}))) {
        menu_open_ = false;
    }
}

} // namespace etude::app::ui
