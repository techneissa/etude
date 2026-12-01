// SPDX-License-Identifier: GPL-3.0-or-later
// One medal at a time (the groups are medal_celebration_group.cpp's).
#include "medal_celebration.hpp"

#include "bar.hpp"
#include "kit_colour.hpp"
#include "kit_press.hpp"
#include "kit_text.hpp"
#include "medal_celebration_paint.hpp"
#include "medal_draw.hpp"
#include "medal_wall_layout.hpp"
#include "tap.hpp"
#include "tokens_celebration.hpp"
#include "tokens_popup.hpp"

#include <imgui_internal.h> // BringWindowToDisplayFront

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace etude::app::ui {

namespace {

// Scales the vertices added since `from` about `centre`: the glyph is baked once, at its full size.
void scale_about(ImDrawList* dl, int from, ImVec2 centre, float scale) {
    for (int i = from; i < dl->VtxBuffer.Size; ++i) {
        ImVec2& v = dl->VtxBuffer[i].pos;
        v = {centre.x + (v.x - centre.x) * scale, centre.y + (v.y - centre.y) * scale};
    }
}

// The narrowest wrap that keeps `text` on as few lines as `width` does, so no word is left alone.
float balanced_wrap(ImFont* font, float size, std::string_view text, float width, float step) {
    const std::size_t lines = wrapped_count(font, size, text, width);
    const float floor = widest_word(font, size, text);
    while (width - step >= floor && wrapped_count(font, size, text, width - step) == lines) {
        width -= step;
    }
    return width;
}

} // namespace

void MedalCelebration::show(std::span<const etude::NewMedal> medals,
                            const CelebrationStyle& style) {
    medals_.assign(medals.begin(), medals.end());
    style_ = style;
    at_ = 0;
    see_all_ = false;
    briefs_.clear();
    for (const etude::NewMedal& m : medals_) {
        briefs_.push_back(etude::brief_words(etude::achievement_info(m.achievement), m.tier));
    }
    restart();
    words();
}

void MedalCelebration::restart() {
    t_ = 0.0f;
    stood_s_ = 0.0;
    counted_at_s_ = -1.0;
}

bool MedalCelebration::time_up(double now_s) {
    if (style_.close_after_s <= 0.0f || style_.frozen_s >= 0.0f ||
        (style_.animate && t_ < celebration_seconds(lead().tier))) {
        return false;
    }
    if (counted_at_s_ >= 0.0) {
        stood_s_ += std::min(now_s - counted_at_s_, kCelebrationMaxWait);
    }
    counted_at_s_ = now_s;
    return stood_s_ >= static_cast<double>(style_.close_after_s);
}

void MedalCelebration::words() {
    if (at_ >= medals_.size()) {
        return;
    }
    const etude::NewMedal& m = medals_[at_];
    rule_ = etude::rule_words(etude::achievement_info(m.achievement), m.tier);
    char text[32];
    count_.clear();
    if (medals_.size() > 1 && !grouped()) {
        std::snprintf(text, sizeof text, "%zu of %zu", at_ + 1, medals_.size());
        count_ = text;
    }
    std::snprintf(text, sizeof text, "%zu new medals", medals_.size());
    head_ = text;
}

const etude::NewMedal& MedalCelebration::lead() const {
    return grouped() ? medals_.back() : medals_[at_];
}

CelebrationPose MedalCelebration::pose() const {
    return style_.animate ? celebration_pose(lead().tier, t_) : celebration_still();
}

bool MedalCelebration::moving() const {
    return up() && style_.animate && style_.frozen_s < 0.0f &&
           t_ < celebration_seconds(lead().tier);
}

void MedalCelebration::tap() {
    if (!up()) {
        return;
    }
    const float whole = celebration_seconds(lead().tier);
    if (style_.animate && t_ < whole) {
        t_ = whole;
        style_.frozen_s = -1.0f;
        return;
    }
    if (grouped() || ++at_ >= medals_.size()) {
        medals_.clear();
        return;
    }
    restart();
    words();
}

std::vector<etude::NewMedal> MedalCelebration::close() {
    std::vector<etude::NewMedal> unseen;
    if (up() && !grouped()) {
        unseen.assign(medals_.begin() + static_cast<std::ptrdiff_t>(at_) + 1, medals_.end());
    }
    medals_.clear();
    return unseen;
}

void MedalCelebration::draw_medal(const Kit& k, ImDrawList* dl, const etude::NewMedal& m,
                                  ImVec2 centre, float d, bool large) const {
    const CelebrationPose p = pose();
    // The medal's own fade is `p.fade`; the words' style alpha is not laid on it a second time.
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);
    dl->PushClipRectFullScreen();
    const int from = dl->VtxBuffer.Size;
    const etude::AchievementInfo& info = etude::achievement_info(m.achievement);
    draw_medal_of(k, dl, etude::tier_material(m.tier), lucide_glyph(info.icon), centre, d, large,
                  false, p.fade);
    const CelebrationShine light = celebration_shine(lead().tier);
    for (std::size_t i = 0; i < p.shine.size(); ++i) {
        if (p.shine[i] >= 0.0f) {
            medal_shine(dl, centre, d * 0.49f, m.tier, p.shine[i],
                        light.strength * (i == 0 ? 1.0f : kSecondShineStrength));
        }
    }
    scale_about(dl, from, centre, p.scale);
    dl->PopClipRect();
    ImGui::PopStyleVar();
}

// No box and no dim over the screen: only a soft shadow where the medal and its words are.
void MedalCelebration::shadow(const Kit& k, ImDrawList* dl, const Box& content, float keys_top,
                              bool corner) const {
    dl->PushClipRectFullScreen();
    if (content.y1 <= keys_top) {
        dl->PushClipRect({0.0f, 0.0f}, {ImGui::GetIO().DisplaySize.x, keys_top}, false);
    }
    soft_shadow(dl, content,
                k.s(corner ? celebrate_tok::kCornerRound : celebrate_tok::kMiddleRound),
                k.s(corner ? celebrate_tok::kCornerFeather : celebrate_tok::kMiddleFeather),
                celebrate_tok::kShadow * pose().fade);
    if (content.y1 <= keys_top) {
        dl->PopClipRect();
    }
    dl->PopClipRect();
}

void MedalCelebration::draw_middle(Kit& k, ImDrawList* dl, ImVec2 display, float top,
                                   float names_end, float keys_top) {
    const etude::NewMedal& m = medals_[at_];
    const CelebrationType type = celebration_type(k, display.x);
    const float w =
        std::min(k.s(tok::popup_width(celebrate_tok::kMiddleW, type.step, display.x / k.u)),
                 display.x - 2.0f * type.pad);
    const float inner = w - 2.0f * type.pad;
    const char* name = etude::achievement_info(m.achievement).name.data();
    const std::vector<std::string>& rule = wrapped_lines(k.regular, type.asks, rule_, inner);
    const float heading_h = lines_height(type.small, 1) + type.line;
    const float words_h = heading_h + lines_height(type.big, 1) + lines_height(type.named, 1) +
                          lines_height(type.asks, rule.size()) + lines_height(type.small, 1) +
                          4.0f * type.line;
    // The medal takes what the words leave of the room between the chord names and the keys.
    const float free =
        keys_top - names_end - 2.0f * type.pad - words_h - k.s(tok::kS3) - k.s(tok::kS2);
    const float grow = type.step > 0 ? celebrate_tok::kWideGrow : 1.0f;
    float d = std::clamp(free / wall_tok::kLargeH, k.s(celebrate_tok::kMedalMin),
                         k.s(celebrate_tok::kMedal) * grow);
    const float gaps = k.s(tok::kS2) + k.s(tok::kS3);
    // A short screen has no room for the heading under the chord names: the tier's line says it,
    // and the medal shrinks as far as it must to stay under the bars.
    const bool headed = d * wall_tok::kLargeH + gaps + words_h <= keys_top - names_end;
    const float said_h = gaps + words_h - (headed ? 0.0f : heading_h);
    if (!headed) {
        d = std::clamp((keys_top - top - said_h) / wall_tok::kLargeH,
                       k.s(celebrate_tok::kRowMedal), d);
    }
    const float medal_h = d * wall_tok::kLargeH;
    const float h = medal_h + said_h;
    const float x0 = std::floor((display.x - w) * 0.5f) + type.pad;
    // Where both do not fit, the keys keep clear first.
    const float y0 = std::floor(std::max(
        0.0f, std::min(names_end + std::max(0.0f, keys_top - names_end - h) * 0.5f, keys_top - h)));
    const float widest = std::max({widest_line(k.regular, type.asks, rule),
                                   label_width(k.bold, type.named, name), d * wall_tok::kLargeH});
    shadow(k, dl,
           {(display.x - widest) * 0.5f - type.pad, y0, (display.x + widest) * 0.5f + type.pad,
            y0 + h},
           keys_top, false);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, pose().fade);
    float y = y0;
    const auto row = [&](ImFont* font, float size, ImVec4 ink, const char* text) {
        y = glowing_row(k, dl, font, size, x0, x0 + inner, y, LabelAlign::Centre, ink, text);
    };
    const float medal_top = y + (headed ? heading_h : 0.0f) + k.s(tok::kS2);
    draw_medal(k, dl, m, {display.x * 0.5f, medal_top + d * wall_tok::kLargeAbove}, d, true);
    char tier[32];
    std::snprintf(tier, sizeof tier, headed ? "%s" : "New %s medal",
                  etude::tier_material_name(m.tier).data());
    if (headed) {
        row(k.regular, type.small, col::kText2, "New medal");
    }
    y = medal_top + medal_h + k.s(tok::kS3);
    row(k.bold, type.big, tier_colour(m.tier), tier);
    y += type.line;
    row(k.bold, type.named, col::kText, name);
    y += type.line;
    for (const std::string& said : rule) {
        row(k.regular, type.asks, col::kText2, said.c_str());
    }
    y += type.line;
    const char* foot = style_.animate && t_ < celebration_seconds(m.tier) ? "Tap to skip"
                       : at_ + 1 < medals_.size()                         ? "Tap for the next"
                                                                          : "Tap to close";
    char both[64];
    std::snprintf(both, sizeof both, "%s%s%s", count_.c_str(), count_.empty() ? "" : " \xC2\xB7 ",
                  foot);
    row(k.regular, type.small, col::kText2, both);
    ImGui::PopStyleVar();
}

void MedalCelebration::draw_corner(Kit& k, ImDrawList* dl, ImVec2 display, float top) {
    const etude::NewMedal& m = medals_[at_];
    const CelebrationType type = celebration_type(k, display.x);
    const float pad = type.pad;
    const float d =
        k.s(celebrate_tok::kCornerMedal) * (type.step > 0 ? celebrate_tok::kWideGrow : 1.0f);
    const etude::MedalFrame art = etude::medal_frame(etude::MedalSize::Large);
    const float per_px = d / (2.0f * art.radius);
    const float medal_w = static_cast<float>(art.width) * per_px;
    const float medal_h = static_cast<float>(art.height) * per_px;
    const float most =
        std::min(k.s(tok::popup_width(celebrate_tok::kCornerMaxW, type.step, display.x / k.u)),
                 display.x - 2.0f * pad) -
        medal_w - 3.0f * pad;
    char head[48];
    std::snprintf(head, sizeof head, "New %s medal", etude::tier_material_name(m.tier).data());
    const float count_w =
        count_.empty() ? 0.0f : label_width(k.regular, type.small, count_.c_str());
    // As wide as the title (or the name); what it asks wraps under them, and only a text that would
    // take more than three lines widens it.
    const std::string_view said = etude::achievement_info(m.achievement).name;
    float wide = std::min(most, std::max({label_width(k.bold, type.big, head),
                                          label_width(k.bold, type.named, said.data()), count_w}));
    while (wide < most && wrapped_count(k.regular, type.asks, rule_, wide) >
                              static_cast<std::size_t>(celebrate_tok::kCornerRuleLines)) {
        wide = std::min(most, wide + k.s(tok::kS3));
    }
    const float rule_wrap = balanced_wrap(k.regular, type.asks, rule_, wide, k.s(tok::kS2));
    const std::vector<std::string>& title = wrapped_lines(k.bold, type.big, head, most);
    const std::vector<std::string>& name = wrapped_lines(k.bold, type.named, said, most);
    const std::vector<std::string>& rule = wrapped_lines(k.regular, type.asks, rule_, rule_wrap);
    const float inner = std::ceil(
        std::max({widest_line(k.bold, type.big, title), widest_line(k.bold, type.named, name),
                  widest_line(k.regular, type.asks, rule), count_w}));
    const float count_h = count_.empty() ? 0.0f : lines_height(type.small, 1) + type.line;
    const float words_h = lines_height(type.big, title.size()) +
                          lines_height(type.named, name.size()) +
                          lines_height(type.asks, rule.size()) + 2.0f * type.line + count_h;
    const float w = medal_w + pad + inner;
    const float h = std::max(medal_h, words_h);
    const ImVec2 a{std::floor(display.x - 2.0f * pad - w), std::floor(top + k.s(tok::kS2) + pad)};
    shadow(k, dl, {a.x, a.y, a.x + w, a.y + h}, display.y, true);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, pose().fade);
    const float medal_top = a.y + (h - medal_h) * 0.5f;
    draw_medal(k, dl, m, {a.x + medal_w * 0.5f, medal_top + art.centre_y * per_px}, d, true);
    const float x = a.x + medal_w + pad;
    float y = a.y + (h - words_h) * 0.5f;
    const auto block = [&](ImFont* font, float size, ImVec4 ink,
                           const std::vector<std::string>& lines) {
        for (const std::string& one : lines) {
            y = glowing_row(k, dl, font, size, x, x + inner, y, LabelAlign::Left, ink, one.c_str());
        }
        y += type.line;
    };
    block(k.bold, type.big, tier_colour(m.tier), title);
    block(k.bold, type.named, col::kText, name);
    block(k.regular, type.asks, col::kText2, rule);
    if (!count_.empty()) {
        glowing_row(k, dl, k.regular, type.small, x, x + inner, y, LabelAlign::Left, col::kText2,
                    count_.c_str());
    }
    ImGui::PopStyleVar();
}

void MedalCelebration::draw(Kit& k, ImVec2 display, float top, float names_end, float keys_top) {
    if (!up()) {
        return;
    }
    if (style_.frozen_s >= 0.0f) {
        t_ = style_.frozen_s;
    } else if (style_.animate) {
        t_ = std::min(t_ + std::min(k.dt, kCelebrationMaxStep), celebration_seconds(lead().tier));
    }
    // A medal whose time is over closes as if tapped, so it counts as seen.
    if (time_up(k.now)) {
        tap();
        if (!up()) {
            return;
        }
    }
    // A tap anywhere is the celebration's: nothing under it is pressed.
    see_all_ = false;
    see_all_hit_ = {};
    if (begin_layer("##medal-celebration", {0.0f, 0.0f}, display)) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        ImGui::SetCursorScreenPos({0.0f, 0.0f});
        ImGui::SetNextItemAllowOverlap(); // the pill of a group lies on it
        const bool pressed = ImGui::InvisibleButton("##medal-celebration-tap", display);
        // Over everything, the top row's words too; the window only takes the taps.
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        if (style_.corner) {
            grouped() ? draw_corner_group(k, dl, display, top, keys_top)
                      : draw_corner(k, dl, display, top);
        } else {
            grouped() ? draw_middle_group(k, dl, display, std::max(top, names_end), keys_top)
                      : draw_middle(k, dl, display, top, names_end, keys_top);
        }
        // The gap round the pill is neither's: a near miss closes nothing.
        const float gap = k.s(tok::kHitGap);
        const auto near_pill = [&](ImVec2 p) {
            return see_all_hit_.w() > 0.0f && see_all_hit_.holds({p.x, p.y, p.x, p.y}, -gap);
        };
        if (see_all_) {
            medals_.clear();
        } else if (tapped(pressed) && !near_pill(tap_start()) &&
                   !near_pill(ImGui::GetIO().MousePos)) {
            tap();
        }
    }
    ImGui::End();
}

} // namespace etude::app::ui
