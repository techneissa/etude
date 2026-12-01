// SPDX-License-Identifier: GPL-3.0-or-later
#include "medal_recent.hpp"

#include "icon_audit.hpp"
#include "kit_colour.hpp"
#include "kit_text.hpp"
#include "medal_draw.hpp"
#include "medal_wall_layout.hpp"
#include "strip_view.hpp"
#include "tokens.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace etude::app::ui {

namespace {

namespace w = wall_tok;

constexpr const char* kDot = " \xC2\xB7 ";
constexpr const char* kEndDot = " \xC2\xB7"; // after the date, before "New"
constexpr const char* kTitle = "Recently earned";
constexpr const char* kNew = "New";

std::string when_words(std::int32_t days_ago) {
    if (days_ago <= 0) {
        return "Today";
    }
    if (days_ago == 1) {
        return "Yesterday";
    }
    char text[24];
    std::snprintf(text, sizeof text, "%d days ago", static_cast<int>(days_ago));
    return text;
}

// A card's width and the room its words have beside the medal.
struct CardSize {
    float w = 0.0f;
    float pad = 0.0f;
    float medal = 0.0f; // the disc
    float frame = 0.0f; // ... and its frame
    float words = 0.0f;
};

CardSize card_size(const Kit& k, float body_w) {
    CardSize s;
    s.w = std::min(k.s(w::kRecentCardW), body_w);
    s.pad = k.s(tok::kS2);
    s.medal = k.s(w::kRecentMedal);
    s.frame = s.medal * w::kSmallFrame;
    s.words = s.w - 3.0f * s.pad - s.frame;
    return s;
}

// Where "New" starts when it stands after the date in `words` room; below 0: it takes its own line.
float new_after(const Kit& k, const std::string& dated, float words) {
    const float small = k.s(tok::kCaption);
    const float at = label_width(k.regular, small, dated.c_str()) + k.s(tok::kS1);
    return at + label_width(k.bold, small, kNew) <= words ? at : -1.0f;
}

} // namespace

void MedalRecent::update(const etude::ProgressView& view, etude::AppSettings& app) {
    const int frame = ImGui::GetFrameCount();
    const bool goes_on = frame - frame_ <= 1 && profile_ == view.profile_id;
    frame_ = frame;
    profile_ = view.profile_id;
    if (!goes_on) {
        cards_.clear();
        started_ = false;
        strip_ = {};
    }
    if (!view.recent_medals) {
        return; // being worked out: what this visit shows stays
    }
    const bool first = !std::exchange(started_, true);
    if (first) {
        seen_ = app.medals_seen;
    }
    if (seen_now_.empty() || !(held_ == view.me.medals)) {
        held_ = view.me.medals;
        seen_now_ = etude::medal_tiers_text(held_);
    }
    if (app.medals_seen != seen_now_) {
        app.medals_seen = seen_now_;
    }
    if (first || today_ != view.today || medals_ != *view.recent_medals) {
        medals_ = *view.recent_medals;
        today_ = view.today;
        refresh();
    }
}

void MedalRecent::refresh() {
    cards_.clear();
    for (const etude::RecentMedal& m : medals_) {
        const etude::AchievementInfo& info = etude::achievement_info(m.achievement);
        Card card;
        card.title = std::string(etude::tier_material_name(m.tier)) + kDot + std::string(info.name);
        card.brief = etude::brief_words(info, m.tier);
        card.fresh = etude::medal_unseen(seen_, m);
        card.when = when_words(today_ - m.day);
        card.dated = card.when + kEndDot;
        card.achievement = m.achievement;
        card.tier = m.tier;
        cards_.push_back(std::move(card));
    }
}

float MedalRecent::height(const Kit& k, float width) const {
    if (cards_.empty()) {
        return 0.0f;
    }
    const CardSize s = card_size(k, width);
    const float name = k.s(tok::kLabel);
    const float small = k.s(tok::kCaption);
    float tall = s.frame;
    for (const Card& card : cards_) {
        const bool own = card.fresh && new_after(k, card.dated, s.words) < 0.0f;
        tall = std::max(
            tall, lines_height(name, wrapped_count(k.bold, name, card.title, s.words)) +
                      lines_height(small, wrapped_count(k.regular, small, card.brief, s.words)) +
                      lines_height(small, own ? 2 : 1));
    }
    return std::ceil(k.s(w::kCaptionH) + k.s(w::kGap) * 0.5f + tall + 2.0f * s.pad + k.s(w::kGap));
}

void MedalRecent::draw(Kit& k, const Box& area, const Box& clip, bool up_down_wheel) {
    if (cards_.empty()) {
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const CardSize s = card_size(k, area.w());
    const float gap = k.s(w::kGap);
    const float title_end = area.y0 + k.s(w::kCaptionH);
    label_at(k, dl, k.bold, k.s(tok::kCaption), {area.x0, area.y0, area.x1, title_end},
             LabelAlign::Left, col::kText2, kTitle);
    const Box row{area.x0, title_end + gap * 0.5f, area.x1, area.y1 - gap};
    const Box view{std::max(row.x0, clip.x0), std::max(row.y0, clip.y0), std::min(row.x1, clip.x1),
                   std::min(row.y1, clip.y1)};
    const float step = s.w + gap;
    const float content = step * static_cast<float>(cards_.size()) - gap;
    if (view.h() <= 0.0f) {
        strip_.cancel(); // scrolled out of view
        return;
    }
    const bool scrolls = content > row.w() + 0.5f;
    const float name = k.s(tok::kLabel);
    const float small = k.s(tok::kCaption);
    const float left =
        row.x0 - strip_begin(k, strip_, view, content, row.w(), scrolls, up_down_wheel);
    const bool was_quiet = audit::quiet();
    for (std::size_t i = 0; i < cards_.size(); ++i) {
        const Card& card = cards_[i];
        const float x0 = std::floor(left + step * static_cast<float>(i));
        const Box box{x0, row.y0, x0 + s.w, row.y1};
        if (box.x1 <= view.x0 || box.x0 >= view.x1) {
            continue;
        }
        audit::set_quiet(was_quiet || box.x0 < view.x0 - 0.5f || box.x1 > view.x1 + 0.5f ||
                         box.y0 < view.y0 - 0.5f || box.y1 > view.y1 + 0.5f);
        dl->AddRectFilled({box.x0, box.y0}, {box.x1, box.y1}, u32(col::kFill),
                          k.s(tok::kRadiusControl));
        draw_medal(k, dl, card.achievement, card.tier, {box.x0 + s.pad + s.frame * 0.5f, box.cy()},
                   s.medal, false);
        const float x = box.x0 + 2.0f * s.pad + s.frame;
        const float x1 = x + s.words;
        const std::vector<std::string>& title = wrapped_lines(k.bold, name, card.title, s.words);
        const std::vector<std::string>& brief =
            wrapped_lines(k.regular, small, card.brief, s.words);
        const float after = new_after(k, card.dated, s.words);
        const bool beside = after >= 0.0f;
        const float words_h = lines_height(name, title.size()) + lines_height(small, brief.size()) +
                              lines_height(small, card.fresh && !beside ? 2 : 1);
        float y = box.cy() - words_h * 0.5f;
        const auto block = [&](ImFont* font, float size, ImVec4 ink,
                               const std::vector<std::string>& lines) {
            const float end = y + lines_height(size, lines.size());
            label_lines(k, dl, font, size, {x, y, x1, end}, LabelAlign::Left, ink, lines);
            y = end;
        };
        block(k.bold, name, col::kText, title);
        block(k.regular, small, col::kText2, brief);
        Box line{x, y, x1, y + lines_height(small, 1)};
        label_at(k, dl, k.regular, small, line, LabelAlign::Left, col::kText2,
                 (card.fresh && beside ? card.dated : card.when).c_str());
        if (card.fresh) {
            if (beside) {
                line.x0 = x + after;
            } else {
                line = {x, line.y1, x1, line.y1 + lines_height(small, 1)};
            }
            label_at(k, dl, k.bold, small, line, LabelAlign::Left, col::kAccent, kNew);
        }
    }
    audit::set_quiet(was_quiet);
    strip_end(k, strip_, view, scrolls);
}

} // namespace etude::app::ui
