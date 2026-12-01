// SPDX-License-Identifier: GPL-3.0-or-later
// The Melodies page of the Learn screen (learn_melodies.hpp): the sections, the tiles and their
// touch. The picture of a tile's border and ring is in learn_melodies_art.cpp.
#include "learn_melodies.hpp"

#include "icon_audit.hpp"
#include "icons.hpp"
#include "kit_card.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_press.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "learn_melodies_art.hpp"
#include "learn_screen.hpp"
#include "library_screen_shared.hpp"
#include "tokens.hpp"
#include "tokens_learn.hpp"
#include "tokens_melody.hpp"

#include "etude/learn_colours.hpp"
#include "etude/melody_progress.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <span>

namespace etude::app::ui {

namespace {

ImVec4 ink_of(RGBA c) {
    return {static_cast<float>(c.r) / 255.0f, static_cast<float>(c.g) / 255.0f,
            static_cast<float>(c.b) / 255.0f, 1.0f};
}

// The icon a path wears by the name the manifest gives it (the parser refuses any other).
const char* path_icon(const std::string& name) {
    if (name == "sprout") {
        return icon::kSprout;
    }
    return name == "handshake" ? icon::kHandshake : icon::kAward;
}

// What the path's button says: Start (nothing begun), Continue, or Again (all passed).
constexpr std::array<const char*, 3> kButtonWords{"Start", "Continue", "Again"};
std::size_t button_kind(const MelodyPathProgress& p) {
    if (p.next < 0) {
        return 2;
    }
    return p.started ? 1 : 0;
}

constexpr const char* kLibraryName = "From your library";
const char* library_words(const LibraryTiles& library) {
    return library.pieces.empty() ? "No song fits a step yet. Add one from its details."
                                  : "Sorted into the 5 steps by stars, hands and range";
}

MelodyPathProgress path_progress(const MelodyBook& book, const MelodyPath& path) {
    // The manifest's parser refuses a path over `kMelodyMaxPieces`, so every piece is counted.
    std::array<int, kMelodyMaxPieces> best{};
    const std::size_t count = path.pieces.size();
    for (std::size_t i = 0; i < count; ++i) {
        best[i] = book.pieces[path.pieces[i]].best_permille;
    }
    return melody_path_progress(std::span<const int>(best.data(), count));
}

// What "Next ·" is followed by: the piece's title, its version and its goal, or "All passed".
FitText next_words(const MelodyBook& book, const MelodyPath& path,
                   const MelodyPathProgress& progress) {
    FitText words;
    if (progress.next < 0) {
        words.assign("All passed");
        return words;
    }
    const MelodyPiece& piece = book.pieces[path.pieces[static_cast<std::size_t>(progress.next)]];
    // The goal reads on after the title, so its first letter is a small one.
    const char small = static_cast<char>(std::tolower(static_cast<unsigned char>(piece.goal[0])));
    if (piece.tag.empty()) {
        words.format("%s: %c%s", piece.title.c_str(), small, piece.goal.c_str() + 1);
    } else {
        words.format("%s (%s): %c%s", piece.title.c_str(), piece.tag.c_str(), small,
                     piece.goal.c_str() + 1);
    }
    return words;
}

Box clipped(const Box& a, const Box& b) {
    return {std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1)};
}

bool shows(const Box& b) { return b.w() > 0.0f && b.h() > 0.0f; }

// The badge: the number in a ring (a library song's step in a rounded square), or a green disc with a
// check once passed.
void draw_badge(Kit& k, const Box& badge, const char* id, bool passed, bool next, bool library,
                int number, RGBA colour) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 bc{badge.cx(), badge.cy()};
    const float br = badge.w() * 0.5f;
    if (passed) {
        dl->AddCircleFilled(bc, br, u32(ink_of(melody_fill_colour(1.0f))), 32);
        glyph(k, dl, icon::kCheck, bc, k.s(tok::kIconSm), col::kAccentInk);
        audit::note(id, {badge.x0, badge.y0}, {badge.x1, badge.y1}, InkKind::Centred);
        return;
    }
    const ImVec4 ink = next || library ? ink_of(colour) : col::kText3;
    if (library) {
        dl->AddRect({badge.x0, badge.y0}, {badge.x1, badge.y1}, u32(ink), k.s(tok::kRadiusControl), 0,
                    k.s(tok::kHairline) * 1.5f);
    } else {
        dl->AddCircle(bc, br - k.s(tok::kHairline), u32(ink), 32, k.s(tok::kHairline) * 1.5f);
    }
    char text[16];
    std::snprintf(text, sizeof text, "%d", number);
    label_at(k, dl, k.bold, k.s(tok::kLabel), badge, LabelAlign::Centre,
             next || library ? ink_of(colour) : col::kText2, text);
}

} // namespace

bool MelodiesView::moving() const {
    return page_.drag.busy() || std::any_of(strips_.begin(), strips_.end(),
                                            [](const ChipStrip& s) { return s.busy(); });
}

void MelodiesView::cancel() {
    page_.drag.cancel();
    for (ChipStrip& s : strips_) {
        s.cancel();
    }
}

// ---- Touch --------------------------------------------------------------------------------------

// The pointer on one path's row: a press on it may become a sideways scroll (the tile under it lets
// go), and the wheel's sideways turn scrolls it.
void MelodiesView::row_pointer(Kit& k, std::size_t path, const Box& view) {
    k.block_edge_swipe({view.x0, view.y0, view.w(), view.h()});
    ChipStrip& strip = strips_[path];
    const ImGuiIO& io = ImGui::GetIO();
    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                         view.holds({io.MousePos.x, io.MousePos.y, io.MousePos.x, io.MousePos.y});
    const float px = io.MousePos.x / k.u;
    const float py = io.MousePos.y / k.u;
    if (ImGui::IsMouseClicked(0) && hovered) {
        strip.press(px, py, k.now, io.MouseSource != ImGuiMouseSource_Mouse);
    }
    if (hovered && io.MouseWheelH != 0.0f) {
        strip.scroll_by(-io.MouseWheelH * learn_tok::kStripWheel);
    }
    if (strip.busy()) {
        if (ImGui::IsMouseDown(0)) {
            strip.move(px, py, k.now);
        } else {
            strip.release(px, py, k.now);
        }
    }
    if (strip.update(k.now)) {
        ImGui::ClearActiveID();
    }
}

MelodiesLayout MelodiesView::begin(Kit& k, const Box& area, MelodyNeeds needs,
                                   const MelodyBook& book, const LibraryTiles& library) {
    fit_words(k, area, needs, book, library);
    const MelodiesLayout first = melodies_layout(area, k.u, needs, page_.at * k.u);
    page_.pointer(k, first.body, first.max_scroll);
    return melodies_layout(area, k.u, needs, page_.at * k.u);
}

// ---- Words --------------------------------------------------------------------------------------

// Each piece's title whole: one line, or two split between words so the longer is shortest
// ("Twinkle Twinkle / Little Star", not "Twinkle Twinkle Little / Star"), or as many as it takes;
// the goal or composer under it the same. Made once for a width and size, never in a frame that
// changed neither.
void MelodiesView::wrap_titles(Kit& k, const std::vector<MelodyPiece>& pieces,
                               std::vector<Title>& out, const MelodyTileBoxes& shape, float size,
                               bool goal, bool library) {
    const float width = shape.title.w();
    const float caption = k.s(tok::kCaption);
    const float under_w =
        !goal ? width : shape.goal.w() - (library ? k.s(tok::kIconSm) + k.s(tok::kS1) : 0.0f);
    out.assign(pieces.size(), Title{});
    for (std::size_t i = 0; i < pieces.size(); ++i) {
        const std::string& whole = pieces[i].title;
        Title& t = out[i];
        if (!pieces[i].tag.empty()) {
            t.tag_w = label_width(k.regular, k.s(melody_tok::kTagPt), pieces[i].tag.c_str()) + 2.0f * k.s(tok::kS2);
        }
        // A tagged piece's pill takes its place after the second line, which gives it room.
        const float room = t.tag_w > 0.0f ? width - t.tag_w - k.s(tok::kS1) : width;
        std::size_t cut = std::string::npos;
        if (label_width(k.bold, size, whole.c_str()) <= width) {
            t.lines.push_back(whole);
        } else {
            float best = 0.0f;
            for (std::size_t at = whole.find(' '); at != std::string::npos;
                 at = whole.find(' ', at + 1)) {
                const float a = label_width(k.bold, size, whole.substr(0, at).c_str());
                const float b = label_width(k.bold, size, whole.substr(at + 1).c_str());
                const float longer = std::max(a, b);
                if (a <= width && b <= room && (cut == std::string::npos || longer < best)) {
                    cut = at;
                    best = longer;
                }
            }
            if (cut == std::string::npos) {
                t.lines = wrapped_lines(k.bold, size, whole, width);
            } else {
                t.lines = {whole.substr(0, cut), whole.substr(cut + 1)};
            }
        }
        t.last_w = label_width(k.bold, size, t.lines.back().c_str());
        t.tag_row =
            t.tag_w > 0.0f && (t.lines.size() == 1 || t.last_w + k.s(tok::kS1) + t.tag_w > width);
        // A library tile with no goal line has its composer under the title, in the same room.
        if (goal || library) {
            t.under = wrapped_lines(k.regular, caption, pieces[i].goal, under_w);
        }
        const std::size_t rows = t.lines.size() + (t.tag_row ? 1 : 0) + (goal ? 0 : t.under.size());
        t.grow = rows > 2 ? static_cast<float>(rows - 2) * shape.title_row : 0.0f;
    }
}

float MelodiesView::next_prefix_width(const Kit& k) {
    const float size = k.s(melody_tok::kNextWords);
    if (std::abs(size - next_prefix_size_) > 0.01f) {
        next_prefix_w_ = label_width(k.regular, size, "Next \xC2\xB7");
        next_prefix_size_ = size;
    }
    return next_prefix_w_;
}

void MelodiesView::wrap_head(Kit& k, Head& head, const MelodySectionBoxes& s, const char* name,
                             std::string_view words, float prefix_w) {
    const float body = k.s(tok::kBody);
    const float size = k.s(melody_tok::kNextWords);
    const float width = s.next.w();
    if (head.words == words && std::abs(head.width - width) < 0.5f &&
        std::abs(head.size - size) < 0.01f) {
        return;
    }
    head.words.assign(words);
    head.width = width;
    head.size = size;
    head.name = wrapped_lines(k.bold, body, name, s.title.w());
    head.next.clear();
    head.stacked = false;
    if (shows(s.next)) {
        float room = width - (prefix_w > 0.0f ? prefix_w + k.s(tok::kS1) : 0.0f);
        if (prefix_w > 0.0f && widest_word(k.regular, size, words) > room) {
            head.stacked = true;
            room = width;
        }
        head.next = wrapped_lines(k.regular, size, words, room);
    }
    const float named = head.name.size() > 1 ? lines_height(body, head.name.size()) +
                                                   lines_height(k.s(tok::kLabel), 1)
                                             : 0.0f;
    const float next = lines_height(size, head.next.size() + (head.stacked ? 1 : 0));
    head.grow = std::max(0.0f, std::max(named, next) - k.s(tok::kHit));
}

void MelodiesView::fit_words(Kit& k, const Box& area, MelodyNeeds& needs, const MelodyBook& book,
                             const LibraryTiles& library) {
    // The widths come from a layout with nothing grown: growing changes heights alone.
    const MelodiesLayout lay = melodies_layout(area, k.u, needs, 0.0f);
    const float size = k.s(lay.goal ? tok::kBody : tok::kLabel);
    const Box tile{0.0f, 0.0f, lay.tile_w, lay.tile_h};
    const MelodyTileBoxes shape = melody_tile_boxes(tile, lay.goal, 3, k.u);
    if (titles_.size() != book.pieces.size() || std::abs(shape.title.w() - title_width_) >= 0.5f ||
        std::abs(size - title_size_) >= 0.01f || title_goal_ != lay.goal) {
        wrap_titles(k, book.pieces, titles_, shape, size, lay.goal, false);
        title_width_ = shape.title.w();
        title_size_ = size;
        title_goal_ = lay.goal;
    }
    // What the tallest of a row's tiles adds to every one of them.
    const auto taller = [&](const Title& t) {
        const std::size_t more = lay.goal && t.under.size() > 1 ? t.under.size() - 1 : 0;
        return t.grow / k.u + static_cast<float>(more) * melody_tok::kGoalLine;
    };
    for (std::size_t i = 0; i < static_cast<std::size_t>(lay.sections) && i < book.paths.size();
         ++i) {
        const MelodyPath& path = book.paths[i];
        MelodyGrow& grow = needs.grow[i];
        for (const std::size_t piece : path.pieces) {
            grow.tile = std::max(grow.tile, taller(titles_[piece]));
        }
        const MelodyPathProgress progress = path_progress(book, path);
        const FitText words = next_words(book, path, progress);
        wrap_head(k, heads_[i], lay.section[i], path.title.c_str(), words.view(),
                  progress.next < 0 ? 0.0f : next_prefix_width(k));
        grow.head = heads_[i].grow / k.u;
    }
    if (!library.on) {
        return;
    }
    const MelodyTileBoxes own = melody_tile_boxes(tile, lay.goal, 3, k.u, true);
    if (library_titles_for_ != library.serial ||
        std::abs(own.title.w() - library_title_width_) >= 0.5f ||
        std::abs(size - library_title_size_) >= 0.01f || library_goal_ != lay.goal) {
        wrap_titles(k, library.pieces, library_titles_, own, size, lay.goal, true);
        library_goal_ = lay.goal;
        library_titles_for_ = library.serial;
        library_title_width_ = own.title.w();
        library_title_size_ = size;
    }
    for (const Title& t : library_titles_) {
        needs.library_grow.tile = std::max(needs.library_grow.tile, taller(t));
    }
    wrap_head(k, heads_[kMelodyMaxPaths], lay.library, kLibraryName, library_words(library), 0.0f);
    needs.library_grow.head = heads_[kMelodyMaxPaths].grow / k.u;
}

// ---- Drawing ------------------------------------------------------------------------------------

void MelodiesView::draw_title(Kit& k, const MelodyPiece& piece, const Title& title, const MelodyTileBoxes& t,
                              float size, ImVec4 ink, bool library_short) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const auto row = [&](std::size_t at) {
        const float y0 = t.title.y0 + static_cast<float>(at) * t.title_row;
        return Box{t.title.x0, y0, t.title.x1, y0 + t.title_row};
    };
    const bool tagged = title.tag_w > 0.0f;
    // One line alone is centred beside the badge.
    const bool alone = title.lines.size() == 1 && !tagged && !library_short;
    std::size_t at = 0;
    for (const std::string& line : title.lines) {
        label_at(k, dl, k.bold, size, alone ? t.title : row(at), LabelAlign::Left, ink,
                 line.c_str());
        ++at;
    }
    if (library_short) {
        for (const std::string& line : title.under) {
            label_at(k, dl, k.regular, k.s(tok::kCaption), row(at), LabelAlign::Left, col::kText2,
                     line.c_str());
            ++at;
        }
        return;
    }
    if (!tagged) {
        return;
    }
    // The pill: a plain muted face with the tag in it, after the last line or in a line of its own.
    const Box in = row(title.tag_row ? at : at - 1);
    const float h = std::min(k.s(melody_tok::kTagH), in.h());
    const float x = in.x0 + (title.tag_row ? 0.0f : title.last_w + k.s(tok::kS1));
    const Box pill{x, in.cy() - h * 0.5f, x + title.tag_w, in.cy() + h * 0.5f};
    dl->AddRectFilled({pill.x0, pill.y0}, {pill.x1, pill.y1}, u32(col::kFill), h * 0.5f);
    label_at(k, dl, k.regular, k.s(melody_tok::kTagPt), {pill.x0, pill.y0, pill.x1, pill.y1}, LabelAlign::Centre,
             col::kText2, piece.tag.c_str());
}

void MelodiesView::draw_hands(Kit& k, const MelodyPiece& piece, const MelodyTileBoxes& t) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const auto one = [&](const Box& cell, const char* glyph_text, const char* mark, ImVec4 colour, int keys,
                         const char* id) {
        if (!shows(cell)) {
            return;
        }
        const float icon_h = k.s(melody_tok::kHandIcon);
        const Box icon_box{cell.x0, cell.y0, cell.x1, cell.y0 + icon_h};
        glyph(k, dl, glyph_text, {cell.cx(), icon_box.cy()}, icon_h, colour);
        audit::note(id, {icon_box.x0, icon_box.y0}, {icon_box.x1, icon_box.y1}, InkKind::Centred, false);
        // Under the glyph, centred as a pair: the hand's letter and its key count.
        char count[16];
        std::snprintf(count, sizeof count, "%d", keys);
        const float size = k.s(melody_tok::kCountPt);
        const float gap = k.s(tok::kS1) * 0.75f;
        const float mark_w = label_width(k.bold, size, mark);
        const float count_w = label_width(k.regular, size, count);
        const float x = cell.cx() - (mark_w + gap + count_w) * 0.5f;
        const float y0 = icon_box.y1 + k.s(tok::kS1);
        label_at(k, dl, k.bold, size, {x, y0, x + mark_w, cell.y1}, LabelAlign::Left, colour, mark);
        label_at(k, dl, k.regular, size, {x + mark_w + gap, y0, x + mark_w + gap + count_w, cell.y1},
                 LabelAlign::Left, col::kText2, count);
    };
    one(t.hand_left, icon::kLeftHand, "L", k.hand_left, piece.shape.left.keys(), "##melody-left");
    one(t.hand_right, icon::kRightHand, "R", k.hand_right, piece.shape.right.keys(), "##melody-right");
}

void MelodiesView::draw_play(Kit& k, const MelodyTileBoxes& t, const char* id, MelodyMark mark,
                             float share) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c{t.play.cx(), t.play.cy()};
    const float disc = k.s(melody_tok::kPlay) * 0.5f;
    const float thick = k.s(melody_tok::kRing);
    const float ring = disc + k.s(melody_tok::kPlayGap) + thick * 0.5f;
    dl->AddCircleFilled(c, disc, u32(col::kFill), 40);
    melody_draw_ring(dl, c, ring, thick, mark == MelodyMark::New ? 0.0f : share,
                     u32(ink_of(melody_fill_colour(share))), u32(col::kHairline));
    glyph(k, dl, icon::kPlay, c, k.s(tok::kIconSm), col::kText);
    char name[48];
    std::snprintf(name, sizeof name, "%s-play", id);
    audit::note(name, {c.x - disc, c.y - disc}, {c.x + disc, c.y + disc}, InkKind::PlayTriangle);
}

void MelodiesView::draw_tile(Kit& k, const MelodyPiece& piece, const Title& title, int place,
                             bool next, const Box& tile, const Box& visible, const MelodiesLayout& lay,
                             const char* id, bool library, bool* pressed_out) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float radius = k.s(tok::kRadiusCard);
    const MelodyMark mark = melody_mark(piece.best_permille);
    const float share = mark == MelodyMark::Passed ? 1.0f : melody_share(piece.best_permille);
    const bool whole = visible.x0 <= tile.x0 + 0.5f && visible.x1 >= tile.x1 - 0.5f &&
                       visible.y0 <= tile.y0 + 0.5f && visible.y1 >= tile.y1 - 0.5f;
    // One pressable, the tile; a tile cut by the row's or the page's edge to less than a hit is only
    // drawn, and takes a tap once it is scrolled in.
    const bool pressable = visible.w() >= k.s(tok::kHit) - 0.5f && visible.h() >= k.s(tok::kHit) - 0.5f;
    dl->AddRectFilled({tile.x0, tile.y0}, {tile.x1, tile.y1}, u32(col::kSurface), radius);
    if (next) {
        const ImVec4 own = ink_of(colour_);
        dl->AddRectFilled({tile.x0, tile.y0}, {tile.x1, tile.y1}, u32(with_alpha(own, tok::kHoverAlpha)),
                          radius);
    }
    bool pressed = false;
    State st;
    if (pressable) {
        pressed = tapped(press_area(k, id, visible));
        st = item_state(k, false);
        draw_state(k, dl, id, whole ? tile : visible, visible, st, Idle::None, radius);
        audit::note(id, {visible.x0, visible.y0}, {visible.x1, visible.y1}, InkKind::Target);
    }
    progress_border(dl, {tile.x0, tile.y0}, {tile.x1, tile.y1}, radius, k.s(melody_tok::kBorder),
                    mark == MelodyMark::New ? 0.0f : share, u32(ink_of(melody_fill_colour(share))),
                    u32(col::kHairline));
    const int hands = (piece.shape.left.used() ? 1 : 0) | (piece.shape.right.used() ? 2 : 0);
    const MelodyTileBoxes t = melody_tile_boxes(tile, lay.goal, hands, k.u, library, title.grow,
                                                static_cast<int>(title.under.size()));
    draw_badge(k, t.badge, id, mark == MelodyMark::Passed, next, library, library ? piece.step : place + 1,
               colour_);
    // The title; a library tile with no room for a goal line has the composer (else the file's
    // name) under the title, in the title's room.
    const float size = k.s(lay.goal ? tok::kBody : tok::kLabel);
    const ImVec4 ink = state_ink(st, col::kText);
    draw_title(k, piece, title, t, size, ink, library && !lay.goal);
    if (shows(t.goal)) {
        Box words = t.goal;
        if (library) {
            // The composer (else the file's name), after the library's mark.
            const float lib_icon = k.s(tok::kIconSm);
            glyph(k, dl, icon::kLibrary, {t.goal.x0 + lib_icon * 0.5f, t.goal.cy()}, lib_icon, col::kText3);
            words.x0 += lib_icon + k.s(tok::kS1);
        }
        float y = words.y0;
        for (const std::string& line : title.under) {
            const Box slot{words.x0, y, words.x1, y + k.s(melody_tok::kGoalLine)};
            label_at(k, dl, k.regular, k.s(tok::kCaption), slot, LabelAlign::Left,
                     next ? ink_of(colour_) : col::kText2, line.c_str());
            y = slot.y1;
        }
    } else if (shows(t.mark)) {
        glyph(k, dl, icon::kLibrary, {t.mark.cx(), t.mark.cy()}, t.mark.w(), col::kText3);
    }
    draw_hands(k, piece, t);
    // The library's difficulty stars: the level's colour, filled, half and empty, at the tile's size.
    const lib_shared::LevelStarLook stars{melody_tok::kStar, melody_tok::kStarGap, melody_tok::kStarLine};
    lib_shared::draw_level_stars(k, dl, t.stars.x0, t.stars.cy(), piece.half_stars, &stars);
    draw_play(k, t, id, mark, share);
    *pressed_out = pressed;
}

// The width of a button's words, measured once for the size they are drawn at.
float MelodiesView::button_words_width(const Kit& k, std::size_t kind) {
    const float size = k.s(tok::kLabel);
    if (std::abs(size - words_size_) > 0.01f) {
        for (std::size_t i = 0; i < kButtonWords.size(); ++i) {
            words_w_[i] = label_width(k.bold, size, kButtonWords[i]);
        }
        words_size_ = size;
    }
    return words_w_[kind];
}

// A header's words: the name over its count, and beside them the next piece (or the library's
// sentence), each on the lines it takes.
void MelodiesView::draw_head_words(Kit& k, const Head& head, const MelodySectionBoxes& s,
                                   const char* count) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float body = k.s(tok::kBody);
    const float label = k.s(tok::kLabel);
    if (head.name.size() == 1) {
        // The name over its count, each a line of its own in a hit's height.
        const float h = k.s(tok::kHit);
        const float y0 = s.title.cy() - h * 0.5f;
        const Box name_slot{s.title.x0, y0, s.title.x1, y0 + h * melody_tok::kHeadNameShare};
        const Box count_slot{s.title.x0, y0 + h * (1.0f - melody_tok::kHeadCountShare), s.title.x1,
                             y0 + h};
        label_at(k, dl, k.bold, body, name_slot, LabelAlign::Left, col::kText,
                 head.name.front().c_str());
        label_at(k, dl, k.regular, label, count_slot, LabelAlign::Left, col::kText2, count);
        return;
    }
    const float name_h = lines_height(body, head.name.size());
    const float y0 = s.title.cy() - (name_h + lines_height(label, 1)) * 0.5f;
    label_lines(k, dl, k.bold, body, {s.title.x0, y0, s.title.x1, y0 + name_h}, LabelAlign::Left,
                col::kText, head.name);
    const Box count_slot{s.title.x0, y0 + name_h, s.title.x1, y0 + name_h + lines_height(label, 1)};
    label_at(k, dl, k.regular, label, count_slot, LabelAlign::Left, col::kText2, count);
}

void MelodiesView::draw_head(Kit& k, const MelodyBook& book, std::size_t path_at,
                             const MelodyPathProgress& progress, const MelodySectionBoxes& s,
                             MelodyAsk* asked) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const MelodyPath& path = book.paths[path_at];
    const ImVec4 own = ink_of(colour_);
    // The icon chip in the Melodies colour, as the tabs' chips are in theirs.
    const float half = k.s(tok::kFace) * 0.5f;
    dl->AddRectFilled({s.icon.cx() - half, s.icon.cy() - half}, {s.icon.cx() + half, s.icon.cy() + half},
                      u32(with_alpha(own, tok::kSelectedFill)), k.s(tok::kRadiusControl));
    glyph(k, dl, path_icon(path.icon), {s.icon.cx(), s.icon.cy()}, k.s(tok::kIcon), own);
    const Head& head = heads_[path_at];
    FitText count;
    count.format("%d of %d", progress.passed, progress.total);
    draw_head_words(k, head, s, count.c_str());
    // "Next · Oh! Susanna: small leaps".
    if (shows(s.next)) {
        const float size = k.s(melody_tok::kNextWords);
        const float line_h = lines_height(size, 1);
        const std::size_t rows = head.next.size() + (head.stacked ? 1 : 0);
        float y = s.next.cy() - lines_height(size, rows) * 0.5f;
        float x = s.next.x0;
        if (progress.next >= 0) {
            const float prefix_w = next_prefix_width(k);
            label_at(k, dl, k.regular, size, {x, y, x + prefix_w, y + line_h}, LabelAlign::Left,
                     col::kText2, progress.started ? "Next \xC2\xB7" : "First \xC2\xB7");
            if (head.stacked) {
                y += line_h;
            } else {
                x += prefix_w + k.s(tok::kS1);
            }
        }
        for (const std::string& line : head.next) {
            label_at(k, dl, k.regular, size, {x, y, s.next.x1, y + line_h}, LabelAlign::Left,
                     progress.next < 0 ? col::kText2 : col::kText, line.c_str());
            y += line_h;
        }
    }
    // Continue, Start or Again: the next piece (the first, once all are passed).
    char id[40];
    std::snprintf(id, sizeof id, "##melody-go-%zu", path_at);
    const bool pressed = tapped(press_area(k, id, s.button));
    const State st = item_state(k, false);
    const float face_h = k.s(tok::kFace);
    const Box face{s.button.x0, s.button.cy() - face_h * 0.5f, s.button.x1, s.button.cy() + face_h * 0.5f};
    dl->AddRectFilled({face.x0, face.y0}, {face.x1, face.y1}, u32(own), k.s(tok::kRadiusControl));
    draw_state(k, dl, id, face, s.button, st, Idle::None, k.s(tok::kRadiusControl));
    audit::note(id, {face.x0, face.y0}, {face.x1, face.y1}, InkKind::Target);
    const ImVec4 ink_on_own = state_ink(st, col::kAccentInk, true);
    if (s.button_words) {
        const std::size_t kind = button_kind(progress);
        const char* words = kButtonWords[kind];
        const float icon_size = k.s(tok::kIconSm);
        const float words_w = button_words_width(k, kind);
        const float gap = k.s(tok::kS2);
        const float x0 = face.cx() - (icon_size + gap + words_w) * 0.5f;
        glyph(k, dl, icon::kPlay, {x0 + icon_size * 0.5f, face.cy()}, icon_size, ink_on_own);
        audit::note("##melody-go-icon", {x0, face.y0}, {x0 + icon_size, face.y1}, InkKind::PlayTriangle);
        label_at(k, dl, k.bold, k.s(tok::kLabel), {x0 + icon_size + gap, face.y0, face.x1, face.y1},
                 LabelAlign::Left, ink_on_own, words);
    } else {
        glyph(k, dl, icon::kPlay, {face.cx(), face.cy()}, k.s(tok::kIcon), ink_on_own);
    }
    if (pressed) {
        const std::size_t place = static_cast<std::size_t>(std::max(progress.next, 0));
        asked->piece = static_cast<int>(path.pieces[place]);
    }
}

// The tiles of one row, as many as `count`, in the row's view: its strip scrolls them sideways, the
// next tile cut by the edge. A tile the edge cuts is shown but is not the audit's.
template <class One>
void MelodiesView::draw_row(Kit& k, const MelodiesLayout& lay, const MelodySectionBoxes& s,
                            std::size_t strip_at, std::size_t count, One&& one) {
    ChipStrip& strip = strips_[strip_at];
    strip.set_extent(s.content_w / k.u, s.row.w() / k.u);
    if (s.scrolls) {
        row_pointer(k, strip_at, clipped(s.row, lay.body));
    } else {
        strip.cancel();
    }
    const float offset = s.scrolls ? strip.offset() * k.u : 0.0f;
    const Box view = clipped(s.row, lay.body);
    ImGui::PushClipRect({view.x0, view.y0}, {view.x1, view.y1}, true);
    const bool was_quiet = audit::quiet();
    for (std::size_t place = 0; place < count; ++place) {
        const Box tile =
            melody_tile_at(s.row, static_cast<int>(place), lay.tile_w, s.row.h(), k.u, offset);
        if (tile.x1 <= view.x0 || tile.x0 >= view.x1) {
            continue;
        }
        const Box visible = clipped(tile, view);
        const bool whole = visible.w() >= tile.w() - 0.5f && visible.h() >= tile.h() - 0.5f;
        whole_ += whole ? 1 : 0;
        audit::set_quiet(was_quiet || !whole);
        one(place, tile, visible);
    }
    audit::set_quiet(was_quiet);
    if (s.scrolls) {
        melody_draw_fades(k, view, strip.offset() > 0.5f / k.u,
                          strip.offset() < strip.max_offset() - 0.5f / k.u);
    }
    ImGui::PopClipRect();
}

void MelodiesView::draw_section(Kit& k, const MelodyBook& book,
                                std::size_t path_at, const MelodiesLayout& lay, MelodyAsk* asked) {
    const MelodyPath& path = book.paths[path_at];
    const MelodySectionBoxes& s = lay.section[path_at];
    if (s.whole.y1 < lay.body.y0 || s.whole.y0 > lay.body.y1) {
        strips_[path_at].cancel();
        return; // scrolled out of view
    }
    const std::size_t count = path.pieces.size();
    const MelodyPathProgress progress = path_progress(book, path);
    draw_head(k, book, path_at, progress, s, asked);
    draw_row(k, lay, s, path_at, count, [&](std::size_t place, const Box& tile, const Box& visible) {
        char id[40];
        std::snprintf(id, sizeof id, "##melody-%zu", path.pieces[place]);
        bool pressed = false;
        draw_tile(k, book.pieces[path.pieces[place]], titles_[path.pieces[place]], static_cast<int>(place),
                  static_cast<int>(place) == progress.next, tile, visible, lay, id, false, &pressed);
        if (pressed) {
            asked->piece = static_cast<int>(path.pieces[place]);
        }
    });
}

// "From your library": the header (the icon, the name over "6 of 212 songs", what the row is, and the
// way to the library) and the tiles under it, one for each song the sort chose.
void MelodiesView::draw_library(Kit& k, const LibraryTiles& library, const MelodiesLayout& lay,
                                MelodyAsk* asked) {
    const MelodySectionBoxes& s = lay.library;
    const std::size_t strip_at = kMelodyMaxPaths;
    if (s.whole.y1 < lay.body.y0 || s.whole.y0 > lay.body.y1) {
        strips_[strip_at].cancel();
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec4 own = ink_of(colour_);
    const float half = k.s(tok::kFace) * 0.5f;
    dl->AddRectFilled({s.icon.cx() - half, s.icon.cy() - half}, {s.icon.cx() + half, s.icon.cy() + half},
                      u32(with_alpha(own, tok::kSelectedFill)), k.s(tok::kRadiusControl));
    glyph(k, dl, icon::kLibrary, {s.icon.cx(), s.icon.cy()}, k.s(tok::kIcon), own);
    FitText count;
    count.format("%zu fit a step", library.sorted);
    const Head& head = heads_[kMelodyMaxPaths];
    draw_head_words(k, head, s, count.c_str());
    if (shows(s.next)) {
        label_lines(k, dl, k.regular, k.s(melody_tok::kNextWords), s.next, LabelAlign::Left,
                    col::kText2, head.next);
    }
    // Open library: the other way in, in the quiet button's look (the paths' Continue is the loud one).
    const char* id = "##melody-open-library";
    const bool pressed = tapped(press_area(k, id, s.button));
    const State st = item_state(k, false);
    const float face_h = k.s(tok::kFace);
    const Box face{s.button.x0, s.button.cy() - face_h * 0.5f, s.button.x1, s.button.cy() + face_h * 0.5f};
    dl->AddRectFilled({face.x0, face.y0}, {face.x1, face.y1}, u32(col::kFill), k.s(tok::kRadiusControl));
    draw_state(k, dl, id, face, s.button, st, Idle::None, k.s(tok::kRadiusControl));
    audit::note(id, {face.x0, face.y0}, {face.x1, face.y1}, InkKind::Target);
    const ImVec4 ink = state_ink(st, col::kText);
    if (s.button_words) {
        const float icon_size = k.s(tok::kIconSm);
        const float words_w = label_width(k.bold, k.s(tok::kLabel), "Open library");
        const float gap = k.s(tok::kS2);
        const float x0 = face.cx() - (icon_size + gap + words_w) * 0.5f;
        glyph(k, dl, icon::kLibrary, {x0 + icon_size * 0.5f, face.cy()}, icon_size, ink);
        label_at(k, dl, k.bold, k.s(tok::kLabel), {x0 + icon_size + gap, face.y0, face.x1, face.y1},
                 LabelAlign::Left, ink, "Open library");
    } else {
        glyph(k, dl, icon::kLibrary, {face.cx(), face.cy()}, k.s(tok::kIcon), ink);
    }
    asked->open_library = pressed;
    draw_row(k, lay, s, strip_at, library.pieces.size(),
             [&](std::size_t place, const Box& tile, const Box& visible) {
                 char tile_id[40];
                 std::snprintf(tile_id, sizeof tile_id, "##melody-library-%zu", place);
                 bool tile_pressed = false;
                 draw_tile(k, library.pieces[place], library_titles_[place], static_cast<int>(place), false,
                           tile, visible, lay, tile_id, true, &tile_pressed);
                 if (tile_pressed) {
                     asked->library = static_cast<int>(place);
                 }
             });
}

MelodyAsk MelodiesView::draw_body(Kit& k, const MelodyBook& book, const LibraryTiles& library,
                                  const MelodiesLayout& lay, RGBA colour) {
    MelodyAsk asked;
    whole_ = 0;
    colour_ = colour;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (book.paths.empty()) {
        label_at(k, dl, k.regular, k.s(tok::kBody), lay.body, LabelAlign::Centre, col::kText2,
                 "The bundled melodies could not be read.");
        return asked;
    }
    ImGui::PushClipRect({lay.body.x0, lay.body.y0}, {lay.body.x1, lay.body.y1}, true);
    for (std::size_t i = 0; i < static_cast<std::size_t>(lay.sections) && i < book.paths.size(); ++i) {
        draw_section(k, book, i, lay, &asked);
    }
    if (library.on && lay.has_library) {
        draw_library(k, library, lay, &asked);
    }
    melody_draw_page_fades(k, lay.body, lay.scroll > 0.5f, lay.scroll < lay.max_scroll - 0.5f);
    ImGui::PopClipRect();
    return asked;
}

// The page: the header (back arrow, the page's name, the four tabs) and the body under it. A tap on a
// piece asks the port to open it in the player, and the screen closes once it does; a tap on a library
// tile opens that song through the library.
void LearnScreen::draw_melodies(Kit& k, UiModel& model, LearnPort& port, const Box& area) {
    AppSettings& app = model.app;
    const MelodyBook& book = port.melodies();
    const LibraryTiles& library = library_tiles(app, k.now);
    MelodyNeeds needs;
    needs.tabs = learn_measure_tabs(k, 3);
    needs.paths = static_cast<int>(book.paths.size()); // at most `kMelodyMaxPaths`: the parser refuses more
    for (int i = 0; i < needs.paths; ++i) {
        needs.pieces[static_cast<std::size_t>(i)] =
            static_cast<int>(book.paths[static_cast<std::size_t>(i)].pieces.size());
    }
    needs.library = library.on ? static_cast<int>(library.pieces.size()) : -1;
    const MelodiesLayout lay = melodies_.begin(k, area, needs, book, library);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (draw_back(k, lay.back, "##learn-back")) {
        back();
        return;
    }
    label_at(k, dl, k.bold, k.s(tok::kTitle), lay.title, LabelAlign::Left, col::kText, "Melodies");
    dl->AddLine({area.x0, lay.header.y1}, {area.x1, lay.header.y1}, u32(col::kHairline),
                k.s(tok::kHairline));
    draw_tabs(k, model.look, lay.tabs, lay.tab_label, 3);
    const MelodyAsk asked =
        melodies_.draw_body(k, book, library, lay, learn_section_colour(model.look, LearnSection::Melodies));
    if (asked.open_library) {
        library_asked_ = true;
        return;
    }
    if (asked.library >= 0) {
        // A song of the player's library opens as any library song does, the screen closing as it is asked.
        library_->open(library_tiles_.index[static_cast<std::size_t>(asked.library)]);
        close();
        return;
    }
    if (asked.piece < 0) {
        return;
    }
    std::string why;
    if (port.play_melody(static_cast<std::size_t>(asked.piece), why)) {
        close();
    } else {
        k.say_free(why.empty() ? "That piece cannot be opened." : why, true);
    }
}

} // namespace etude::app::ui
