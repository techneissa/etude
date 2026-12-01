// SPDX-License-Identifier: GPL-3.0-or-later
// Where the Ear card's parts go (#374), in ImGui points. No ImGui here.
//
// The header is the Learn cards' (back arrow, name, the four tabs). Under it two columns. The left
// has the streak (a flame and its number, the ten dots under it), the interval's name in a pill (a
// question mark until answered), the replay disc, and the settings: in the full form the range and
// the any-octave switch on one row and the largest interval on a row of its own, in the short form
// (a window too low for them) one Settings button that opens them in a card, with the pill beside
// the streak. The right has
// the four modes (Note, Interval up, Interval down, Chord) as chips in a row, each with an (i),
// or a strip that scrolls sideways when they do not fit, the keyboard, and the foot row with Hint
// and Next. The keyboard is as wide as the column, each key at least a hit wide; how many white
// keys it shows (8 to 15) follows from that, and the notes asked are on them. A window with room
// over shows the session's panel (right answers, best streak, the last ten answers, in place of the
// dots) over the modes, and makes the keys (up to `kEarKeyAspect`) and the buttons taller. The
// taller of the two columns makes the block; the right column's stack is centred in it.
//
// A body too short for the left column in its short form (the 7 inch panel at a UI scale above 1)
// is stacked instead, in one column that scrolls: the keyboard, then the replay disc with Hint and
// Next, the streak and the pill, the modes two to a row and the Settings button, whose card opens
// over the header.
#pragma once

#include "ear_session.hpp"
#include "learn_card_layout.hpp"
#include "tokens_learn.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace etude::app::ui {

inline constexpr int kEarModes = 4;

// What the app measures in the font, in design points: the tabs' widths and each mode chip's (icon,
// words, pads). The defaults are only for tests.
struct EarNeeds {
    LearnTabs tabs{{82.0f, 85.0f, 66.0f, 96.0f}, 2};
    std::array<float, kEarModes> mode{learn_tok::kEarModeNeed - 28.0f, learn_tok::kEarModeNeed + 14.0f,
                                      learn_tok::kEarModeNeed + 36.0f, learn_tok::kEarModeNeed + 8.0f};
    std::array<float, kEarModes> mode_bare = mode; // and with no icon, its words small
    float streak = 70.0f;                          // the streak's flame and number
};

struct EarLayout {
    Box header;
    Box back;
    Box title;
    std::array<Box, kLearnTabs> tabs;
    std::array<bool, kLearnTabs> tab_label{};
    bool short_form = false; // one Settings button and its card, the pill beside the streak
    float ub = 1.0f;         // the body's unit
    // The left column.
    Box column;
    Box streak;   // the flame and the number
    Box dots;     // the ten dots, under it
    Box pill;     // the interval's name
    Box ring;     // the replay disc's ring: the square it and its marks are drawn in
    Box disc;     // the disc, a circle in it: the replay button
    Box range;    // the range's stepper
    Box any;      // the any-octave switch
    Box size;     // the largest interval's stepper (its own row)
    Box settings; // short form: the button that opens the three above, in `popover`
    Box popover;
    float dot = 0.0f;
    // The right column.
    std::array<Box, kEarModes> mode; // the chips in a row (empty when the strip holds them)
    // Each chip's (i), a hit square at its right end: the chip's own hit area stops a dead gap
    // short.
    std::array<Box, kEarModes> mode_info;
    bool mode_icons = true;          // false: a row too narrow for them
    bool strip = false;              // they scroll sideways in `mode_strip`
    Box mode_strip;
    Box keyboard;
    int whites = 0;                  // white keys shown
    float white_w = 0.0f;
    Box hint;
    Box next;
    bool foot_words = true;
    bool has_session = false; // the counts and last answers, in `session` (the left's dots then go)
    Box session;
    bool stacked = false; // one column that scrolls, clipped to `view`
    Box view;             // what shows of it: under the header
    float scroll = 0.0f;  // as laid out: how far down, 0..max_scroll
    float max_scroll = 0.0f;
};

// The most white keys a keyboard of width `w` shows with each at least `hit` wide, 8 to 15.
inline int ear_whites_for(float w, float hit, int least, int most) {
    return std::clamp(static_cast<int>(std::floor(w / std::max(hit, 1.0f))), least, most);
}

namespace ear_detail {

// What the two columns are laid out from: the body's room in the card's unit.
struct Room {
    LearnCardRoom r;
    float room = 0.0f;
    float big = 0.0f;      // the modes' and the foot row's height
    float side = 0.0f;     // the left column's width
    float between = 0.0f;  // the gap between the columns
    float ring = 0.0f;     // the disc's ring
    float left_h = 0.0f;   // the left column's height
    float right_h = 0.0f;  // the right column's stack
    float key_h = 0.0f;
    float stack_gap = 0.0f; // between the right column's rows
    float panel = 0.0f;     // the session panel's height, 0 without one
    float block_top = 0.0f;
    float block_h = 0.0f;
};

inline Room plan(EarLayout& e, const Box& area, float u) {
    using namespace learn_tok;
    Room p;
    LearnCardRoom& r = p.r;
    const float ub = learn_card_unit(area, u);
    e.ub = ub;
    r.u = ub;
    r.hit = tok::kHit * ub;
    r.gap = tok::kS2 * ub;
    r.tight = tok::kHitGap * ub; // a dead gap between hit areas
    r.pad = kPad * ub;
    r.top = area.y0 + tok::kHitGap * u + tok::kHit * u + r.gap; // under the header
    r.bottom = area.y1 - r.pad;
    r.left = area.x0 + r.pad;
    r.right = area.x1 - r.pad;
    p.room = r.bottom - r.top;
    // The foot row and the modes are `kBigScale` times a hit tall where the keyboard still has its
    // least height, else a hit.
    p.big = p.room - 2.0f * kBigScale * r.hit - 2.0f * r.gap >= kKeyboardMinH * ub ? kBigScale * r.hit
                                                                                   : r.hit;
    // The left column is at most `kEarSideMax` and a share of the width, but gives way to keys a hit
    // wide (at the least, the octave) as far as its Settings button and the disc allow.
    const float body_w = r.right - r.left;
    const float side_floor = 3.0f * r.hit + 2.0f * r.tight;
    const float octave_w = static_cast<float>(kEarMinWhites) * r.hit;
    p.between = std::clamp(body_w - side_floor - octave_w, r.gap, r.pad);
    p.side = std::min(std::min(kEarSideMax * ub, kEarSideShare * body_w),
                      std::max(side_floor, body_w - p.between - octave_w));
    e.dot = kEarDot * ub;
    const float dots_h = e.dot + 2.0f * r.tight;
    const float streak_h = kEarStreakShare * r.hit;
    const float pill_h = kEarPillShare * r.hit;
    // Full form: streak over its dots, the pill, the disc, the two rows of settings. Short form: the
    // pill beside the streak, one button of settings.
    const float full_fixed = streak_h + dots_h + pill_h + 2.0f * r.tight + r.gap + 2.0f * r.hit +
                             r.tight + r.gap;
    const float short_fixed = streak_h + dots_h + r.gap + r.hit + r.gap;
    e.short_form = std::min(p.room - full_fixed, p.side) < kEarDiscMin * ub;
    const float fixed = e.short_form ? short_fixed : full_fixed;
    p.ring = std::max(std::min(p.room - fixed, p.side), r.hit * 1.2f);
    p.left_h = fixed + p.ring;
    // The right column's stack: the modes, the keyboard, the foot row.
    const float width = std::max(0.0f, r.right - (r.left + p.side + p.between));
    e.whites = ear_whites_for(width, r.hit, kEarMinWhites, kEarMaxWhites);
    e.white_w = width / static_cast<float>(e.whites);
    // Room over, with the keys at a diagram's proportion: the session's panel takes its part, and
    // the rest makes the two rows of buttons, the gaps and the keys taller.
    float spare = p.room - 2.0f * p.big - 2.0f * r.gap - e.white_w * kKeyAspect;
    p.stack_gap = r.gap;
    e.has_session =
        !e.short_form && width >= kEarSessionMinW * ub && spare >= kEarSessionH * ub + r.gap;
    if (e.has_session) {
        p.panel = kEarSessionH * ub;
        spare -= p.panel + r.gap;
    }
    if (spare > 0.0f) {
        p.big += std::clamp(kEarBigMax * r.hit - p.big, 0.0f, spare * kEarBigShare);
        p.stack_gap += std::min(tok::kS5 * ub - r.gap, spare * kEarGapShare);
    }
    const float gaps = (e.has_session ? 3.0f : 2.0f) * p.stack_gap;
    p.key_h =
        std::min(e.white_w * kEarKeyAspect, std::max(0.0f, p.room - 2.0f * p.big - gaps - p.panel));
    p.right_h = 2.0f * p.big + gaps + p.panel + p.key_h;
    p.block_h = std::min(std::max(p.left_h, p.right_h), p.room);
    p.block_top = r.top + (p.room - p.block_h) * 0.5f;
    return p;
}

// The left column from the top of the block.
inline void place_left(EarLayout& e, const Room& p, float streak_w) {
    using namespace learn_tok;
    const LearnCardRoom& r = p.r;
    const float dots_h = e.dot + 2.0f * r.tight;
    const float dots_w = static_cast<float>(kEarDots) * e.dot + (kEarDots - 1) * kEarDotGap * e.ub;
    const float streak_h = kEarStreakShare * r.hit;
    const float pill_h = kEarPillShare * r.hit;
    const float bottom = p.block_top + p.block_h;
    const float cx = r.left + p.side * 0.5f;
    e.column = {r.left, p.block_top, r.left + p.side, bottom};
    float y = p.block_top;
    if (e.short_form) {
        // The streak takes what its number needs, the pill what is left past a gap.
        const float split = r.left + std::min(streak_w, p.side - r.hit);
        const float pill_y = y + (streak_h - pill_h) * 0.5f;
        e.streak = {r.left, y, split, y + streak_h};
        e.pill = {split + r.tight, pill_y, r.left + p.side, pill_y + pill_h};
        y += streak_h;
        e.dots = {r.left, y, r.left + p.side, y + dots_h};
        y += dots_h + r.gap;
    } else {
        e.streak = {r.left, y, r.left + p.side, y + streak_h};
        y += streak_h;
        if (!e.has_session) { // else the panel shows the answers
            e.dots = {cx - dots_w * 0.5f, y, cx + dots_w * 0.5f, y + dots_h};
            y += dots_h + r.tight;
        }
        e.pill = {r.left, y, r.left + p.side, y + pill_h};
        y += pill_h + r.gap;
    }
    // The ring takes the room the settings leave, centred across the column and in what is left
    // over them.
    const float settings_top = bottom - (e.short_form ? r.hit : 2.0f * r.hit + r.tight);
    y += std::max(0.0f, (settings_top - y - p.ring) * 0.5f);
    e.ring = {cx - p.ring * 0.5f, y, cx + p.ring * 0.5f, y + p.ring};
    const float disc = p.ring * kEarDiscShare;
    e.disc = {e.ring.cx() - disc * 0.5f, e.ring.cy() - disc * 0.5f, e.ring.cx() + disc * 0.5f,
              e.ring.cy() + disc * 0.5f};
    // The settings end at the block's bottom: two rows, or the button and, over it, the card.
    float row1 = bottom - 2.0f * r.hit - r.tight; // the top of the range row
    float x0 = r.left;
    float x1 = r.left + p.side;
    if (e.short_form) {
        e.settings = {r.left, bottom - r.hit, r.left + p.side, bottom};
        const float card_w = std::min(kPopoverW * e.ub, r.right - r.left);
        const float card_h = 2.0f * r.hit + r.tight + 2.0f * r.gap;
        e.popover = {r.left, e.settings.y0 - r.tight - card_h, r.left + card_w,
                     e.settings.y0 - r.tight};
        row1 = e.popover.y0 + r.gap;
        x0 = e.popover.x0 + r.gap;
        x1 = e.popover.x1 - r.gap;
    }
    e.any = {x1 - r.hit, row1, x1, row1 + r.hit};
    e.range = {x0, row1, e.any.x0 - r.tight, row1 + r.hit};
    e.size = {x0, row1 + r.hit + r.tight, x1, row1 + 2.0f * r.hit + r.tight};
}

// The (i) at the right end of a mode's chip.
inline Box ear_info_box(const Box& chip, float hit) {
    return {chip.x1 - hit, chip.cy() - hit * 0.5f, chip.x1, chip.cy() + hit * 0.5f};
}

// The right column: the modes, the keyboard and the foot row, a stack centred in the block.
inline void place_right(EarLayout& e, const Room& p, const EarNeeds& needs, const Box& area, float u) {
    using namespace learn_tok;
    const LearnCardRoom& r = p.r;
    const float x0 = r.left + p.side + p.between;
    const float width = std::max(0.0f, r.right - x0);
    float top = p.block_top + (p.block_h - p.right_h) * 0.5f;
    const float bottom = top + p.right_h;
    if (e.has_session) {
        e.session = {x0, top, x0 + width, top + p.panel};
        top += p.panel + p.stack_gap;
    }
    // A row where every chip and its (i) fit with its words on one line: with the icons, else
    // without them and the words smaller. Else a strip.
    const float info_w = r.hit + r.tight;
    const auto row_width = [&](const std::array<float, kEarModes>& chips) {
        float sum = static_cast<float>(kEarModes - 1) * r.tight;
        for (const float n : chips) {
            sum += n * e.ub + info_w;
        }
        return sum;
    };
    e.mode_icons = row_width(needs.mode) <= width;
    const std::array<float, kEarModes>& need = e.mode_icons ? needs.mode : needs.mode_bare;
    if (row_width(need) <= width) {
        const float extra = (width - row_width(need)) / static_cast<float>(kEarModes);
        float x = x0;
        for (std::size_t i = 0; i < e.mode.size(); ++i) {
            const float w = need[i] * e.ub + info_w + extra;
            e.mode[i] = {x, top, x + w, top + p.big};
            e.mode_info[i] = ear_info_box(e.mode[i], r.hit);
            x += w + r.tight;
        }
    } else {
        e.strip = true;
        e.mode_strip = {x0, top, x0 + width, top + p.big};
    }
    const float keys_y = top + p.big + p.stack_gap;
    e.keyboard = {x0, keys_y, x0 + width, keys_y + p.key_h};
    e.foot_words = area.w() / u >= kFootWordsMinW;
    // Taller buttons are wider too.
    const float wide = std::max(1.0f, p.big / (kBigScale * r.hit));
    const float hint_w = e.foot_words ? kEarHintW * e.ub * wide : kFootIconShare * p.big;
    const float next_w = e.foot_words ? kEarNextW * e.ub * wide : kFootIconShare * p.big;
    const float span = hint_w + r.gap + next_w;
    const float fx = x0 + (width - span) * 0.5f;
    e.hint = {fx, bottom - p.big, fx + hint_w, bottom};
    e.next = {fx + hint_w + r.gap, bottom - p.big, fx + span, bottom};
}

// The one scrolling column, `scroll` down.
inline EarLayout stacked(const Box& area, float u, const EarNeeds& needs, float scroll) {
    using namespace learn_tok;
    EarLayout e;
    e.stacked = true;
    e.short_form = true;
    e.ub = u;
    e.dot = kEarDot * u;
    LearnCardRoom r;
    r.u = u;
    r.hit = tok::kHit * u;
    r.gap = tok::kS2 * u;
    r.tight = tok::kHitGap * u;
    r.left = area.x0 + r.gap;
    r.right = area.x1 - r.gap;
    LearnCardLayout head;
    DrillBoxes unused;
    learn_place_header(head, area, r, needs.tabs, LearnColumn::Full, unused);
    e.header = head.header;
    e.back = head.back;
    e.title = head.title;
    e.tabs = head.tabs;
    e.tab_label = head.tab_label;
    e.view = {area.x0, e.header.y1 + r.tight, area.x1, area.y1};

    const float width = std::max(0.0f, r.right - r.left);
    e.whites = ear_whites_for(width, r.hit, kEarMinWhites, kEarMaxWhites);
    e.white_w = width / static_cast<float>(e.whites);
    // The keys fill the view, tall enough to show a hit of each white key under the black ones.
    const float key_h = std::clamp(e.view.h() - r.gap, 2.0f * r.hit,
                                   std::max(2.0f * r.hit, e.white_w * kKeyAspect));
    const float dots_h = e.dot + 2.0f * r.tight;
    const float streak_h = kEarStreakShare * r.hit;
    const float status_h = streak_h + dots_h;
    const float modes_h = 2.0f * r.hit + r.tight;
    const float ring = r.hit + r.tight; // the disc and the rings round it
    const float page_h = key_h + ring + status_h + modes_h + r.hit + 4.0f * r.gap;
    e.max_scroll = std::max(0.0f, page_h - e.view.h());
    e.scroll = std::clamp(scroll, 0.0f, e.max_scroll);

    float y = e.view.y0 - e.scroll;
    e.keyboard = {r.left, y, r.right, y + key_h};
    y += key_h + r.gap;
    e.ring = {r.left, y, r.left + ring, y + ring};
    e.disc = {e.ring.cx() - r.hit * 0.5f, e.ring.cy() - r.hit * 0.5f, e.ring.cx() + r.hit * 0.5f,
              e.ring.cy() + r.hit * 0.5f};
    const float button_w = std::max(0.0f, (width - ring - 2.0f * r.gap) * 0.5f);
    const float by = e.ring.cy() - r.hit * 0.5f;
    e.hint = {e.ring.x1 + r.gap, by, e.ring.x1 + r.gap + button_w, by + r.hit};
    e.next = {r.right - button_w, by, r.right, by + r.hit};
    y += ring + r.gap;
    const float half = width * 0.5f;
    const float pill_h = kEarPillShare * r.hit;
    e.column = {r.left, y, r.right, y + status_h};
    e.streak = {r.left, y, r.left + half, y + streak_h};
    e.dots = {r.left, y + streak_h, r.left + half, y + status_h};
    e.pill = {r.left + half, y + (status_h - pill_h) * 0.5f, r.right, y + (status_h + pill_h) * 0.5f};
    y += status_h + r.gap;
    const float mode_w = (width - r.tight) * 0.5f;
    for (std::size_t i = 0; i < e.mode.size(); ++i) {
        const float x = r.left + static_cast<float>(i % 2) * (mode_w + r.tight);
        const float my = y + static_cast<float>(i / 2) * (r.hit + r.tight);
        e.mode[i] = {x, my, x + mode_w, my + r.hit};
        e.mode_info[i] = ear_info_box(e.mode[i], r.hit);
    }
    y += modes_h + r.gap;
    e.settings = {r.left, y, r.right, y + r.hit};
    // The card is as wide as the header, so no part of a tab is left beside it.
    const float card_h = 2.0f * r.hit + r.tight + 2.0f * r.gap;
    e.popover = {r.left, e.header.y0, r.right, e.header.y0 + card_h};
    const float x0 = e.popover.x0 + r.gap;
    const float x1 = e.popover.x1 - r.gap;
    const float row1 = e.popover.y0 + r.gap;
    e.any = {x1 - r.hit, row1, x1, row1 + r.hit};
    e.range = {x0, row1, e.any.x0 - r.tight, row1 + r.hit};
    e.size = {x0, row1 + r.hit + r.tight, x1, row1 + 2.0f * r.hit + r.tight};
    return e;
}

} // namespace ear_detail

inline EarLayout ear_layout(const Box& area, float u, const EarNeeds& needs = {},
                            float scroll = 0.0f) {
    EarLayout e;
    const ear_detail::Room p = ear_detail::plan(e, area, u);
    // The left column does not fit even with the margin under the body.
    if (e.short_form &&
        p.left_h > p.room + std::max(0.0f, p.r.pad - 0.75f * p.r.gap) + 0.5f) {
        return ear_detail::stacked(area, u, needs, scroll);
    }
    // The header, in the window's unit.
    LearnCardRoom h = p.r;
    h.u = u;
    h.hit = tok::kHit * u;
    h.gap = tok::kS2 * u;
    h.tight = tok::kHitGap * u;
    LearnCardLayout head;
    DrillBoxes unused;
    learn_place_header(head, area, h, needs.tabs, LearnColumn::Full, unused);
    e.header = head.header;
    e.back = head.back;
    e.title = head.title;
    e.tabs = head.tabs;
    e.tab_label = head.tab_label;
    ear_detail::place_left(e, p, needs.streak * e.ub);
    ear_detail::place_right(e, p, needs, area, u);
    return e;
}

// ---- The keys -----------------------------------------------------------------------------------

// A note of a black key (C#, D#, F#, G#, A#).
inline bool ear_is_black(int note) {
    const int pc = ((note % 12) + 12) % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

// One key as drawn (`box`) and its hit area (`hit`). A black key's is the key as drawn; a white key's is
// its full width below the black keys, which are cut short where that would be under a hit tall. So no
// two hit areas overlap or reach over another key. The keyboard is one pressable surface and a press is
// given to the key drawn under it (`ear_key_at`), so a white key takes one on its upper part too.
struct EarKeyBox {
    int note = 60;
    bool black = false;
    Box box;
    Box hit;
};
inline constexpr std::size_t kEarMaxKeys = 32;
struct EarKeys {
    std::array<EarKeyBox, kEarMaxKeys> key;
    std::size_t count = 0;
};

inline EarKeys ear_keys_layout(const Box& keyboard, float white_w, int low_note, int top_note, float hit) {
    using namespace learn_tok;
    EarKeys out;
    const float black_w = white_w * kBlackShare;
    const float black_h = std::min(keyboard.h() * kBlackHeightShare, std::max(keyboard.h() - hit, 0.0f));
    int white = 0;
    for (int n = low_note; n <= top_note && out.count < out.key.size(); ++n) {
        EarKeyBox& k = out.key[out.count++];
        k.note = n;
        k.black = ear_is_black(n);
        const float x = keyboard.x0 + static_cast<float>(white) * white_w;
        if (k.black) {
            k.box = {x - black_w * 0.5f, keyboard.y0, x + black_w * 0.5f, keyboard.y0 + black_h};
            k.hit = k.box;
        } else {
            k.box = {x, keyboard.y0, x + white_w, keyboard.y1};
            k.hit = {k.box.x0, keyboard.y0 + black_h, k.box.x1, k.box.y1};
            ++white;
        }
    }
    return out;
}

// The note of the key drawn under (x, y), or -1: a black key first, as it lies over the white ones.
inline int ear_key_at(const EarKeys& keys, float x, float y) {
    for (int pass = 0; pass < 2; ++pass) {
        for (std::size_t i = 0; i < keys.count; ++i) {
            const EarKeyBox& k = keys.key[i];
            if (k.black != (pass == 0)) {
                continue;
            }
            if (x >= k.box.x0 && x < k.box.x1 && y >= k.box.y0 && y < k.box.y1) {
                return k.note;
            }
        }
    }
    return -1;
}

} // namespace etude::app::ui
