// SPDX-License-Identifier: GPL-3.0-or-later
#include "source_list.hpp"

#include "about_layout.hpp"
#include "clef_icon.hpp"
#include "fit_text.hpp"
#include "icon_audit.hpp"
#include "icons.hpp"
#include "library_port.hpp"
#include "library_screen_shared.hpp"
#include "music_glyph.hpp"
#include "qr_draw.hpp"
#include "tap.hpp"

#include "../update_status.hpp"
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_press.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "tokens.hpp"
#include "tokens_phone.hpp"

#include "etude/progress_text.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace etude::app::ui {

namespace {

ImVec2 min_of(const Box& b) { return {b.x0, b.y0}; }
ImVec2 max_of(const Box& b) { return {b.x1, b.y1}; }

float line_of(float size) { return std::round(size * phone_tok::kLineRatio); }

// The audit's own taps go to a card only while the page shows all of it, so "scroll:" reaches one
// further down.
void note_if_whole(const char* id, const Box& b) {
    const ImDrawList* dl = ImGui::GetWindowDrawList();
    // A point of slack: a page scrolled to its end leaves the last card on the clip's edge.
    if (b.y0 >= dl->GetClipRectMin().y - 1.0f && b.y1 <= dl->GetClipRectMax().y + 1.0f) {
        audit::note(id, min_of(b), max_of(b), InkKind::Target);
    }
}

} // namespace

SourceLink source_link(std::string url) {
    SourceLink link;
    link.name = link_address(url);
    if (const std::size_t scheme = link.name.find("://"); scheme != std::string::npos) {
        link.name.erase(0, scheme + 3);
    }
    link.name.erase(std::min(link.name.find('/'), link.name.size()));
    if (link.name.rfind("www.", 0) == 0) {
        link.name.erase(0, 4);
    }
    link.url = std::move(url);
    return link;
}

void source_plate(const Kit& k, ImDrawList* dl, const Box& b, const Source& s, LogoSlot slot) {
    const float round = k.s(tok::kRadiusInner);
    if (s.logo) {
        if (!s.bare) {
            dl->AddRectFilled(min_of(b), max_of(b), u32({1, 1, 1, 1}), round);
        }
        const float in = std::round(b.h() * 0.06f);
        if (draw_source_logo(k, dl, *s.logo, {b.x0 + in, b.y0 + in, b.x1 - in, b.y1 - in}, slot)) {
            return;
        }
    }
    dl->AddRectFilled(min_of(b), max_of(b), u32(mix(s.colour, col::kScreenBg, 0.68f)), round);
    for (int i = 0; i < 5; ++i) {
        const float y = std::round(b.y0 + b.h() * (0.26f + 0.12f * static_cast<float>(i)));
        dl->AddLine({b.x0 + k.s(tok::kS1), y}, {b.x1 - k.s(tok::kS1), y},
                    u32(with_alpha(s.colour, 0.22f)), k.s(tok::kHairline));
    }
    const ImVec4 ink = mix(s.colour, {1, 1, 1, 1}, 0.45f);
    if (s.letters[0] == '\0') {
        glyph(k, dl, lib_shared::lib_icon::kGlobe, {b.cx(), b.cy()}, b.h() * 0.64f, ink);
    } else {
        label_at(k, dl, k.bold, b.h() * 0.4f, b, LabelAlign::Centre, ink, s.letters);
    }
}

bool source_tile(Kit& k, ImDrawList* dl, const char* id, const Box& b, bool selected) {
    card(k, dl, min_of(b), max_of(b), k.s(tok::kRadiusCard), col::kFill,
         ImDrawFlags_RoundCornersAll, 0.0f);
    const bool pressed = press_area(k, id, b);
    const State st = item_state(k, selected);
    draw_state(k, dl, id, b, b, st, Idle::None, k.s(tok::kRadiusCard));
    note_if_whole(id, b);
    return tapped(pressed);
}

namespace {

constexpr ImVec4 kWine{0.36f, 0.075f, 0.13f, 1.0f}; // the banner: the app icon spread wide
constexpr ImVec4 kBannerInk{0.93f, 0.84f, 0.82f, 1.0f};

// A source's second fact: its own words, or how many Get songs has of a catalogue's (empty until a
// whole listing has been read).
FitText more_of(const Source& s, const LibraryPort* library) {
    FitText text;
    if (!s.catalogue) {
        text.assign(s.more);
    } else if (library != nullptr) {
        const CatalogueIndexState& state = library->catalogue_state(*s.catalogue);
        if (state.fetched_utc_s > 0 && state.songs > 0) {
            text.format("%s %s in Get songs",
                        etude::thousands(static_cast<int>(state.songs)).c_str(),
                        state.songs == 1 ? "song" : "songs");
        }
    }
    return text;
}

// The banner's picture: staff lines, a clef and as many quarter notes as `art` holds.
void staff_art(const Kit& k, ImDrawList* dl, const Box& art) {
    const float gap = std::round(art.h() / 8.0f);
    const float top = std::round(art.cy() - gap * 2.0f);
    for (int i = 0; i < 5; ++i) {
        const float y = top + gap * static_cast<float>(i);
        dl->AddLine({art.x0, y}, {art.x1, y}, u32(with_alpha(kSourceGold, 0.45f)), k.s(tok::kHairline));
    }
    draw_clef(k, dl, {art.x0 + gap * 2.0f, top + gap * 2.0f}, gap * 6.4f, kSourceGold);
    constexpr std::array<int, 8> kSteps{6, 5, 3, 4, 2, 3, 5, 6}; // half lines down from the top
    const float room = art.w() - gap * 6.0f;
    const int notes = std::clamp(static_cast<int>(room / (gap * 3.0f)), 0, 8);
    for (int i = 0; i < notes; ++i) {
        const float x =
            art.x0 + gap * 5.5f + room * (static_cast<float>(i) + 0.5f) / static_cast<float>(notes);
        const float head =
            top + gap * 0.5f * static_cast<float>(kSteps[static_cast<std::size_t>(i)]);
        // The glyph's note head is at the bottom of its ink.
        draw_music_glyph(k, dl, {x, head - gap * 1.1f}, 0x2669, gap * 3.0f, u32(kSourceGold));
    }
}

// Back, the title and its line, and the staff in the room to their right. True on Back.
bool banner(Kit& k, ImDrawList* dl, const Box& b, const SourceList& list, bool wide) {
    dl->AddRectFilled(min_of(b), max_of(b), u32(kWine), k.s(tok::kRadiusCard));
    const float pad = k.s(tok::kS2);
    ChipOpts o;
    o.icon = icon::kBack;
    const float back_w = chip_width(k, icon::kBack, "Back");
    const bool back = chip(k, "##sources_back", "Back",
                           {b.x0 + pad, std::round(b.cy() - k.s(tok::kHit) * 0.5f)}, o);
    const float title = k.s(wide ? tok::kDisplay : tok::kTitle);
    const float small = k.s(wide ? tok::kBody : tok::kLabel);
    const char* heading = list.title;
    const char* under = list.under;
    const float words_w = std::ceil(std::max(label_width(k.bold, title, heading),
                                             label_width(k.regular, small, under))) +
                          k.s(tok::kS1);
    const float x = b.x0 + pad + back_w + k.s(tok::kS3);
    const float title_h = line_of(title);
    const float y = std::round(b.cy() - (title_h + line_of(small)) * 0.5f);
    label_at(k, dl, k.bold, title, {x, y, x + words_w, y + title_h}, LabelAlign::Left, col::kText,
             heading);
    label_at(k, dl, k.regular, small, {x, y + title_h, x + words_w, y + title_h + line_of(small)},
             LabelAlign::Left, kBannerInk, under);
    const Box art{x + words_w + k.s(tok::kS3), b.y0, b.x1 - k.s(tok::kS3), b.y1};
    if (art.w() >= k.s(sources_tok::kStaffMinW)) {
        staff_art(k, dl, art);
    }
    return back;
}

// A source's codes in a row at most `room` wide: a code's side and each column's width. A column is
// its code and some room, or its site's whole name where that is wider. Neither is ever more than
// half the row, so two codes stay inside it.
struct CodeRow {
    float side = 0.0f;
    float first = 0.0f;
    float second = 0.0f; // 0: the source has one code
    float width = 0.0f;
};

CodeRow code_row(const Kit& k, const Source& s, bool wide, float room) {
    const float full = k.s(wide ? sources_tok::kCodeSide : sources_tok::kCodeNarrowSide);
    const float size = k.s(wide ? tok::kBody : tok::kLabel);
    const float half = std::floor((room - k.s(tok::kHitGap)) * 0.5f);
    CodeRow row;
    row.side = std::min(full, half);
    const auto column = [&](const SourceLink& link) {
        const float name = std::ceil(label_width(k.regular, size, link.name.c_str()));
        return std::min(half, std::max(row.side + k.s(2.0f * tok::kS3), name + k.s(tok::kS1)));
    };
    row.first = column(s.site);
    row.width = row.first;
    if (s.second != nullptr) {
        row.second = column(s.support);
        row.width += k.s(tok::kHitGap) + row.second;
    }
    return row;
}

// A code with what it opens and the site's name under it, in a column `w` wide from (x, y); returns
// the y under it. Where the machine has a browser the column is a button that opens the address.
float code(Kit& k, ImDrawList* dl, AboutPort& port, const char* id, float x, float y, float w,
           float side, bool wide, const char* caption, const SourceLink& link) {
    const float body = k.s(tok::kBody);
    const float size = k.s(wide ? tok::kBody : tok::kLabel);
    const float under = y + side + k.s(tok::kS1) + line_of(body);
    const float bottom = under + line_of(size);
    if (port.opens_links()) {
        const Box b{x, y, x + w, bottom};
        const bool pressed = press_area(k, id, b);
        const State st = item_state(k, false);
        draw_state(k, dl, id, b, b, st, Idle::None, k.s(tok::kRadiusCard));
        note_if_whole(id, b);
        if (tapped(pressed)) {
            port.open_link(link.url);
        }
    }
    draw_qr(k, dl, {std::round(x + (w - side) * 0.5f), y}, side, qr_for(link.url));
    label_at(k, dl, k.bold, body, {x, under - line_of(body), x + w, under}, LabelAlign::Centre,
             col::kText, caption);
    label_at(k, dl, k.regular, size, {x, under, x + w, bottom}, LabelAlign::Centre, col::kText2,
             link.name.c_str());
    return bottom;
}

// The source's codes in `row` from (x, y); returns the y under them.
float codes(Kit& k, ImDrawList* dl, AboutPort& port, const Source& s, const CodeRow& row, float x,
            float y, bool wide) {
    float bottom =
        code(k, dl, port, "##source_site", x, y, row.first, row.side, wide, "Website", s.site);
    if (s.second != nullptr) {
        const float next = x + row.first + k.s(tok::kHitGap);
        bottom = std::max(bottom, code(k, dl, port, "##source_second", next, y, row.second,
                                       row.side, wide, s.second, s.support));
    }
    return bottom;
}

// A source's name on at most two lines of `room`.
const std::vector<std::string>& name_lines(const Kit& k, SourceList& list, std::size_t i,
                                           float size, float room) {
    list.names.resize(list.sources.size());
    SourceNameLines& slot = list.names[i];
    if (slot.font != k.bold || slot.size != size || slot.room != room) {
        slot.font = k.bold;
        slot.size = size;
        slot.room = room;
        slot.lines = wrap_words(list.sources[i].name, room, 2, [&](const std::string& line) {
            return label_width(k.bold, size, line.c_str());
        });
    }
    return slot.lines;
}

// How the list is laid out: beside the chosen source, in two columns on a page too short for that,
// or in one on a narrow page. Without the source beside it, a tap opens the source in its place.
enum class ListShape { Beside, TwoColumns, OneColumn };

float row_height(const Kit& k, ListShape shape) {
    // A narrow row is a little shorter, so a 7 inch panel shows that the list goes on.
    return k.s(sources_tok::kPlateH + (shape == ListShape::OneColumn ? tok::kS2 : 2.0f * tok::kS2));
}

// The list: a card for each source, its plate and its name. Returns the y under it.
float site_rows(Kit& k, ImDrawList* dl, SourceList& list, SongSourcesView& view, float x, float y,
                float w, ListShape shape) {
    const bool beside = shape == ListShape::Beside;
    const int per_row = shape == ListShape::TwoColumns ? 2 : 1;
    const float row_h = row_height(k, shape);
    const float gap = k.s(tok::kHitGap);
    const int count = static_cast<int>(list.sources.size());
    const float cell_w =
        std::floor((w - gap * static_cast<float>(per_row - 1)) / static_cast<float>(per_row));
    for (int i = 0; i < count; ++i) {
        const Source& s = list.sources[static_cast<std::size_t>(i)];
        const float left = x + static_cast<float>(i % per_row) * (cell_w + gap);
        const float top = y + static_cast<float>(i / per_row) * (row_h + gap);
        const float right = left + cell_w;
        if (source_tile(k, dl, s.id, {left, top, right, top + row_h}, beside && i == view.chosen)) {
            view.chosen = i;
            if (!beside) {
                view.detail = true;
                view.list_scroll = ImGui::GetScrollY();
                ImGui::SetScrollY(0.0f);
            }
        }
        const float pad = std::round((row_h - k.s(sources_tok::kPlateH)) * 0.5f);
        source_plate(k, dl,
                     {left + pad, top + pad, left + pad + k.s(sources_tok::kPlateW),
                      top + pad + k.s(sources_tok::kPlateH)},
                     s, LogoSlot::List);
        const float tx = left + pad + k.s(sources_tok::kPlateW) + k.s(tok::kS3);
        const float chevron = beside ? 0.0f : k.s(tok::kIcon) + k.s(tok::kS3);
        const float tw = right - k.s(tok::kS2) - chevron - tx;
        const float size = k.s(tok::kTitle);
        const std::vector<std::string>& name = name_lines(k, list, static_cast<std::size_t>(i), size, tw);
        const float line_h = line_of(size);
        float ty = std::round(top + (row_h - line_h * static_cast<float>(name.size())) * 0.5f);
        for (const std::string& line : name) {
            label_at(k, dl, k.bold, size, {tx, ty, tx + tw, ty + line_h}, LabelAlign::Left,
                     col::kText, line.c_str());
            ty += line_h;
        }
        if (!beside) {
            glyph(k, dl, icon::kChevron,
                  {right - k.s(tok::kS3) - k.s(tok::kIcon) * 0.5f, top + row_h * 0.5f},
                  k.s(tok::kIcon), col::kText3);
        }
    }
    const int rows = (count + per_row - 1) / per_row;
    return y + static_cast<float>(rows) * (row_h + gap) - gap;
}

// The chosen source beside the list, whose lit row names it: its line, the codes, then its two
// facts side by side where it has them, all on a card from `top`. Returns the card's bottom.
float chosen_card(Kit& k, ImDrawList* dl, AboutPort& port, const Source& s, float x0, float x1,
                  float top, float least_h) {
    const float pad = k.s(tok::kS4);
    const float x = x0 + pad;
    const float w = x1 - x0 - 2.0f * pad;
    dl->ChannelsSplit(2); // the card goes under what it holds, once its height is known
    dl->ChannelsSetCurrent(1);
    float y = top + pad;
    y += wrapped_text(k, dl, {x, y}, w, k.s(tok::kTitle), col::kText, s.line) + k.s(tok::kS4);
    const CodeRow row = code_row(k, s, true, w);
    y = codes(k, dl, port, s, row, std::round(x + (w - row.width) * 0.5f), y, true);
    y += k.s(tok::kS4);

    const float head = k.s(tok::kBody);
    const float body = k.s(tok::kTitle);
    const float column = std::floor((w - k.s(tok::kS4)) * 0.5f);
    const auto fact = [&](float fx, const char* heading, const char* value) {
        label_at(k, dl, k.bold, head, {fx, y, fx + column, y + line_of(head)}, LabelAlign::Left,
                 col::kText3, heading);
        const float vy = y + line_of(head) + k.s(tok::kS1);
        return vy + wrapped_text(k, dl, {fx, vy}, column, body, col::kText2, value);
    };
    float left = s.fact.empty() ? y : fact(x, s.fact_heading, s.fact.c_str());
    const FitText more = more_of(s, k.library);
    const float right =
        more.empty() ? y : fact(x + column + k.s(tok::kS4), s.more_heading, more.c_str());
    if (s.credit != nullptr) {
        left += k.s(tok::kS1);
        left += wrapped_text(k, dl, {x, left}, column, head, col::kText3, s.credit);
    }
    const float bottom = std::max(top + least_h, std::max(left, right) + k.s(tok::kS3));
    dl->ChannelsSetCurrent(0);
    card(k, dl, {x0, top}, {x1, bottom}, k.s(tok::kRadiusCard), col::kFill,
         ImDrawFlags_RoundCornersAll, 0.0f);
    dl->ChannelsMerge();
    return bottom;
}

// A narrow page's source in the list's place: Back, the plate and name, then the words with the
// codes at their right. Returns the y under it.
float source_page(Kit& k, ImDrawList* dl, AboutPort& port, SongSourcesView& view, const Source& s,
                  const Box& body) {
    const float x = body.x0 + k.s(tok::kS1);
    const float right = body.x1 - k.s(tok::kS1);
    const float head_h = k.s(tok::kHit);
    ChipOpts o;
    o.icon = icon::kBack;
    const float back_w = chip_width(k, icon::kBack, "Back");
    if (chip(k, "##source_back", "Back", {x, body.y0}, o)) {
        view.detail = false;
        view.restore_scroll = true;
    }
    const float px = x + back_w + k.s(tok::kS3);
    const float py = std::round(body.y0 + (head_h - k.s(sources_tok::kPlateH)) * 0.5f);
    source_plate(k, dl, {px, py, px + k.s(sources_tok::kPlateW), py + k.s(sources_tok::kPlateH)}, s,
          LogoSlot::Head);
    const float nx = px + k.s(sources_tok::kPlateW) + k.s(tok::kS3);
    float name_pt = k.s(tok::kDisplay);
    if (label_width(k.bold, name_pt, s.name) > right - nx) {
        name_pt = k.s(tok::kTitle);
    }
    label_at(k, dl, k.bold, name_pt, {nx, body.y0, right, body.y0 + head_h}, LabelAlign::Left,
             col::kText, s.name);

    const float y = body.y0 + head_h;
    const CodeRow row = code_row(k, s, false, right - x);
    const float codes_x = right - row.width;
    const float codes_bottom = codes(k, dl, port, s, row, codes_x, y, false);
    const float w = codes_x - k.s(tok::kS3) - x;
    const float size = k.s(tok::kBody);
    float ty = y + k.s(tok::kS1); // clear of the plate over them
    ty += wrapped_text(k, dl, {x, ty}, w, size, col::kText, s.line) + k.s(tok::kS2);
    if (!s.fact.empty()) {
        ty += wrapped_text(k, dl, {x, ty}, w, size, col::kText2, s.fact.c_str());
    }
    if (const FitText more = more_of(s, k.library); !more.empty()) {
        ty += k.s(tok::kS2);
        ty += wrapped_text(k, dl, {x, ty}, w, size, col::kText2, more.c_str());
    }
    if (s.credit != nullptr) {
        ty += k.s(tok::kS2);
        ty += wrapped_text(k, dl, {x, ty}, w, k.s(tok::kLabel), col::kText3, s.credit);
    }
    return std::max(codes_bottom, ty);
}

} // namespace

bool source_list_page(Kit& k, AboutPort& links, SourceList& list, SongSourcesView& view,
                      bool wide) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const Box body{at.x, at.y, at.x + room.x, at.y + room.y};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ListShape shape = !wide                                    ? ListShape::OneColumn
                            : room.y < k.s(sources_tok::kBesideMinH) ? ListShape::TwoColumns
                                                                     : ListShape::Beside;
    const bool beside = shape == ListShape::Beside;
    // The list and the source together have no step back to the list (a window made larger while a
    // source was open on its own).
    if (beside) {
        view.detail = false;
    }
    view.chosen = std::clamp(view.chosen, 0, static_cast<int>(list.sources.size()) - 1);
    bool back = false;
    float bottom = body.y0;
    if (!beside && view.detail) {
        bottom = source_page(k, dl, links, view,
                             list.sources[static_cast<std::size_t>(view.chosen)], body);
    } else {
        const float banner_h = k.s(beside ? sources_tok::kBannerH : sources_tok::kBannerNarrowH);
        if (banner(k, dl, {body.x0, body.y0, body.x1, body.y0 + banner_h}, list, beside)) {
            back = true;
            ImGui::SetScrollY(0.0f);
        }
        const float top = body.y0 + banner_h + k.s(tok::kHitGap);
        if (beside) {
            const float list_w = std::floor(
                std::min(k.s(sources_tok::kListMaxW), body.w() * sources_tok::kListShare));
            const float list_bottom = site_rows(k, dl, list, view, body.x0, top, list_w, shape);
            bottom =
                chosen_card(k, dl, links, list.sources[static_cast<std::size_t>(view.chosen)],
                            body.x0 + list_w + k.s(tok::kHitGap), body.x1, top, list_bottom - top);
        } else {
            bottom = site_rows(k, dl, list, view, body.x0, top, body.w(), shape);
            if (view.restore_scroll) {
                view.restore_scroll = false;
                ImGui::SetScrollY(view.list_scroll);
            }
        }
    }
    ImGui::SetCursorScreenPos(at);
    // A little room under the last card, so a page scrolled to its end shows it whole.
    ImGui::Dummy({room.x, bottom - at.y + k.s(tok::kS2)});
    return back;
}

bool source_list_back(SongSourcesView& view) {
    if (!view.detail) {
        return false;
    }
    view.detail = false;
    view.restore_scroll = true;
    return true;
}

} // namespace etude::app::ui
