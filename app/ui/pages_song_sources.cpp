// SPDX-License-Identifier: GPL-3.0-or-later
// Song Sources, the page a row on About opens in its place: where the free songs come from, with a
// QR code for each source's site and, where it has one, for its donation or help page.
//   wide    (a page of two columns) a banner, the list of sources and beside it the chosen one.
//   narrow  a banner and the list; a tap opens the source in the list's place, with its own Back.
// A source shows its own logo (assets/brands/), on a white plate where part of it would be lost on
// the dark card, and its letters where the file cannot be read. A catalogue's song count is its
// listing's, shown once that has been read; the bundled ones are counted from the manifest. The
// state is the AboutPort's `sources`; Get songs' credits open the page too. Sizes are `sources_tok`
// (about_layout.hpp).
#include "pages.hpp"

#include "about_layout.hpp"
#include "about_port.hpp"
#include "brand_marks.hpp"
#include "clef_icon.hpp"
#include "fit_text.hpp"
#include "icon_audit.hpp"
#include "icons.hpp"
#include "library_port.hpp"
#include "library_screen_shared.hpp"
#include "music_glyph.hpp"
#include "qr_draw.hpp"
#include "tap.hpp"

#include "../melody_book.hpp"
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

#include "etude/melody_manifest.hpp"
#include "etude/progress_text.hpp"
#include "etude/song_catalogue.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace etude::app::ui {

namespace {

// What the page calls the songs that come with the app.
constexpr const char* kBundledSourceName = "Traditional Songs";

constexpr ImVec4 kWine{0.36f, 0.075f, 0.13f, 1.0f}; // the banner: the app icon spread wide
constexpr ImVec4 kGold{0.93f, 0.76f, 0.42f, 1.0f};
constexpr ImVec4 kBannerInk{0.93f, 0.84f, 0.82f, 1.0f};
// An address a code opens, and its site's name as it is read out under the code. Worked out once.
struct Link {
    std::string url;
    std::string name;
};

Link link_to(std::string url) {
    Link link;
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

struct Source {
    const char* id; // the row's ImGui id
    const char* name;
    std::optional<CatalogueId> catalogue; // whose listing gives the count
    std::optional<SourceLogo> logo;       // none: Etude's own songs, shown with a globe
    const char* letters;                  // for a logo whose file cannot be read
    ImVec4 colour;                        // behind the letters and the globe
    const char* line;
    std::string licence;
    Link site;
    std::string count{};          // a bundled source's; a catalogue's comes from its listing
    const char* second = nullptr; // "Donate" or "Help Out"; null: the source has neither page
    Link support{};
    const char* credit = nullptr; // the logo's credit, where its licence asks for one
    bool bare = false;            // its logo reads on the dark card, so it gets no white plate
};

// A catalogue's name, licence and address are the catalogue's own.
Source catalogue_source(const char* id, CatalogueId catalogue, std::optional<SourceLogo> logo,
                        const char* letters, ImVec4 colour, const char* line) {
    const CatalogueInfo& info = catalogue_info(catalogue);
    return {id,
            info.name.data(),
            catalogue,
            logo,
            letters,
            colour,
            line,
            std::string(info.licence),
            link_to(std::string(info.site))};
}

std::vector<Source> make_sources() {
    const MelodyManifest melodies = parse_melody_manifest(embedded_melody_manifest_text());
    const auto hymns =
        std::count_if(melodies.files.begin(), melodies.files.end(), [](const MelodyFileEntry& f) {
            return f.source.find("hymnwiki.org") != std::string::npos;
        });

    Source mutopia = catalogue_source(
        "##source_mutopia", CatalogueId::Mutopia, SourceLogo::Mutopia, "M",
        {0.44f, 0.66f, 0.88f, 1.0f},
        "A free sheet music library that volunteers run. Etude gets piano pieces and songs from "
        "it.");
    mutopia.second = "Help Out";
    mutopia.support = link_to(mutopia.site.url + "/contribute.html");
    mutopia.credit = "Logo: Glen Larsen, CC BY-NC-SA 3.0";

    const Source piano_midi =
        catalogue_source("##source_piano_midi", CatalogueId::PianoMidi, std::nullopt, "PM",
                         {0.88f, 0.54f, 0.35f, 1.0f},
                         "Classical piano MIDI files by Bernd Krueger, who runs the site.");

    const Source openscore = catalogue_source(
        "##source_openscore", CatalogueId::OpenScoreLieder, SourceLogo::OpenScore, "OS",
        {0.61f, 0.77f, 0.48f, 1.0f},
        "Songs for voice and piano that OpenScore volunteers typed up and its proofreaders "
        "checked.");

    Source dcml = catalogue_source(
        "##source_dcml", CatalogueId::Dcml, SourceLogo::Dcml, "DCM", {0.88f, 0.46f, 0.62f, 1.0f},
        "A music research lab at EPFL in Lausanne. Etude gets piano scores from its collections.");
    // The lab's own page, not the catalogue's list of its corpora.
    dcml.site = link_to("https://www.epfl.ch/labs/dcml/");

    Source hymnwiki{
        "##source_hymnwiki",
        "HymnWiki",
        std::nullopt,
        SourceLogo::HymnWiki,
        "HW",
        {0.66f, 0.56f, 0.9f, 1.0f},
        "A non-profit wiki of hymns, hosted by the More Good Foundation. Learn's Amazing Grace "
        "comes from it.",
        "Public domain, for the melody Etude uses",
        link_to("https://www.hymnwiki.org")};
    hymnwiki.bare = true;
    hymnwiki.count =
        std::to_string(hymns) + (hymns == 1 ? " melody" : " melodies") + " in Learn, built in";

    Source world{"##source_world",
                 kBundledSourceName,
                 std::nullopt,
                 std::nullopt,
                 "",
                 kGold,
                 "Songs arranged for Etude, each checked against an old print on Wikimedia "
                 "Commons, DBNL or the Internet Archive.",
                 "CC0 arrangements of public-domain melodies",
                 link_to("https://commons.wikimedia.org")};
    FitText songs;
    lib_shared::songs_text(songs, melodies.songs.size());
    songs.append(", built in");
    world.count = songs.view();
    world.second = "Donate";
    world.support = link_to("https://donate.wikimedia.org");

    std::vector<Source> all{mutopia, piano_midi, openscore, dcml, hymnwiki, world};
    // A catalogue that is switched off is not shown.
    std::erase_if(
        all, [](const Source& s) { return s.catalogue && !catalogue_info(*s.catalogue).enabled; });
    return all;
}

const std::vector<Source>& sources() {
    static const std::vector<Source> all = make_sources();
    return all;
}

// The line under "Songs": a bundled source's count, or how many Get songs has of a catalogue's.
// Empty until a whole listing has been read.
FitText count_of(const Source& s, const LibraryPort* library) {
    FitText text;
    if (!s.catalogue) {
        text.assign(s.count);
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

ImVec2 min_of(const Box& b) { return {b.x0, b.y0}; }
ImVec2 max_of(const Box& b) { return {b.x1, b.y1}; }

float line_of(float size) { return std::round(size * phone_tok::kLineRatio); }

// A source's mark: its logo (on a white plate unless it is `bare`), else its letters (or the
// globe) on staff lines.
void plate(const Kit& k, ImDrawList* dl, const Box& b, const Source& s, LogoSlot slot) {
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

// The audit's own taps go to a card only while the page shows all of it, so "scroll:" reaches one
// further down.
void note_if_whole(const char* id, const Box& b) {
    const ImDrawList* dl = ImGui::GetWindowDrawList();
    // A point of slack: a page scrolled to its end leaves the last card on the clip's edge.
    if (b.y0 >= dl->GetClipRectMin().y - 1.0f && b.y1 <= dl->GetClipRectMax().y + 1.0f) {
        audit::note(id, min_of(b), max_of(b), InkKind::Target);
    }
}

// A pressable card; true on a tap.
bool tile(Kit& k, ImDrawList* dl, const char* id, const Box& b, bool selected) {
    card(k, dl, min_of(b), max_of(b), k.s(tok::kRadiusCard), col::kFill,
         ImDrawFlags_RoundCornersAll, 0.0f);
    const bool pressed = press_area(k, id, b);
    const State st = item_state(k, selected);
    draw_state(k, dl, id, b, b, st, Idle::None, k.s(tok::kRadiusCard));
    note_if_whole(id, b);
    return tapped(pressed);
}

// The banner's picture: staff lines, a clef and as many quarter notes as `art` holds.
void staff_art(const Kit& k, ImDrawList* dl, const Box& art) {
    const float gap = std::round(art.h() / 8.0f);
    const float top = std::round(art.cy() - gap * 2.0f);
    for (int i = 0; i < 5; ++i) {
        const float y = top + gap * static_cast<float>(i);
        dl->AddLine({art.x0, y}, {art.x1, y}, u32(with_alpha(kGold, 0.45f)), k.s(tok::kHairline));
    }
    draw_clef(k, dl, {art.x0 + gap * 2.0f, top + gap * 2.0f}, gap * 6.4f, kGold);
    constexpr std::array<int, 8> kSteps{6, 5, 3, 4, 2, 3, 5, 6}; // half lines down from the top
    const float room = art.w() - gap * 6.0f;
    const int notes = std::clamp(static_cast<int>(room / (gap * 3.0f)), 0, 8);
    for (int i = 0; i < notes; ++i) {
        const float x =
            art.x0 + gap * 5.5f + room * (static_cast<float>(i) + 0.5f) / static_cast<float>(notes);
        const float head =
            top + gap * 0.5f * static_cast<float>(kSteps[static_cast<std::size_t>(i)]);
        // The glyph's note head is at the bottom of its ink.
        draw_music_glyph(k, dl, {x, head - gap * 1.1f}, 0x2669, gap * 3.0f, u32(kGold));
    }
}

// Back, the title and its line, and the staff in the room to their right. True on Back.
bool banner(Kit& k, ImDrawList* dl, const Box& b, bool wide) {
    dl->AddRectFilled(min_of(b), max_of(b), u32(kWine), k.s(tok::kRadiusCard));
    const float pad = k.s(tok::kS2);
    ChipOpts o;
    o.icon = icon::kBack;
    const float back_w = chip_width(k, icon::kBack, "Back");
    const bool back = chip(k, "##sources_back", "Back",
                           {b.x0 + pad, std::round(b.cy() - k.s(tok::kHit) * 0.5f)}, o);
    const float title = k.s(wide ? tok::kDisplay : tok::kTitle);
    const float small = k.s(wide ? tok::kBody : tok::kLabel);
    const char* heading = "Song Sources";
    const char* under = "Where Etude's free songs come from";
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
    const auto column = [&](const Link& link) {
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
           float side, bool wide, const char* caption, const Link& link) {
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

// A source's name on at most two lines of `room`, kept until the room or the scale changes.
struct NameLines {
    ImFont* font = nullptr;
    float size = 0.0f;
    float room = -1.0f;
    std::vector<std::string> lines;
};

const std::vector<std::string>& name_lines(const Kit& k, std::size_t i, float size, float room) {
    static std::vector<NameLines> kept(sources().size());
    NameLines& slot = kept[i];
    if (slot.font != k.bold || slot.size != size || slot.room != room) {
        slot.font = k.bold;
        slot.size = size;
        slot.room = room;
        slot.lines = wrap_words(sources()[i].name, room, 2, [&](const std::string& line) {
            return label_width(k.bold, size, line.c_str());
        });
    }
    return slot.lines;
}

// The list: a card for each source, its plate and its name. Returns the y under it.
float source_list(Kit& k, ImDrawList* dl, AboutPort& port, float x, float y, float w, bool wide) {
    // A narrow row is a little shorter, so a 7 inch panel shows that the list goes on.
    const float row_h = k.s(sources_tok::kPlateH + (wide ? 2.0f * tok::kS2 : tok::kS2));
    const float gap = k.s(tok::kHitGap);
    SongSourcesView& view = port.sources;
    const int count = static_cast<int>(sources().size());
    for (int i = 0; i < count; ++i) {
        const Source& s = sources()[static_cast<std::size_t>(i)];
        const float top = y + static_cast<float>(i) * (row_h + gap);
        if (tile(k, dl, s.id, {x, top, x + w, top + row_h}, wide && i == view.chosen)) {
            view.chosen = i;
            if (!wide) {
                view.detail = true;
                view.list_scroll = ImGui::GetScrollY();
                ImGui::SetScrollY(0.0f);
            }
        }
        const float pad = std::round((row_h - k.s(sources_tok::kPlateH)) * 0.5f);
        plate(k, dl,
              {x + pad, top + pad, x + pad + k.s(sources_tok::kPlateW),
               top + pad + k.s(sources_tok::kPlateH)},
              s, LogoSlot::List);
        const float tx = x + pad + k.s(sources_tok::kPlateW) + k.s(tok::kS3);
        const float chevron = wide ? 0.0f : k.s(tok::kIcon) + k.s(tok::kS3);
        const float tw = x + w - k.s(tok::kS2) - chevron - tx;
        const float size = k.s(tok::kTitle);
        const std::vector<std::string>& name = name_lines(k, static_cast<std::size_t>(i), size, tw);
        const float line_h = line_of(size);
        float ty = std::round(top + (row_h - line_h * static_cast<float>(name.size())) * 0.5f);
        for (const std::string& line : name) {
            label_at(k, dl, k.bold, size, {tx, ty, tx + tw, ty + line_h}, LabelAlign::Left,
                     col::kText, line.c_str());
            ty += line_h;
        }
        if (!wide) {
            glyph(k, dl, icon::kChevron,
                  {x + w - k.s(tok::kS3) - k.s(tok::kIcon) * 0.5f, top + row_h * 0.5f},
                  k.s(tok::kIcon), col::kText3);
        }
    }
    return y + static_cast<float>(count) * (row_h + gap) - gap;
}

// The chosen source beside the list, whose lit row names it: its line, the codes, then the licence
// and the count side by side, all on a card from `top`. Returns the card's bottom.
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
    float left = fact(x, "Licence", s.licence.c_str());
    const FitText count = count_of(s, k.library);
    const float right =
        count.empty() ? y : fact(x + column + k.s(tok::kS4), "Songs", count.c_str());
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
float source_page(Kit& k, ImDrawList* dl, AboutPort& port, const Source& s, const Box& body) {
    SongSourcesView& view = port.sources;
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
    plate(k, dl, {px, py, px + k.s(sources_tok::kPlateW), py + k.s(sources_tok::kPlateH)}, s,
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
    ty += wrapped_text(k, dl, {x, ty}, w, size, col::kText2, s.licence.c_str());
    if (const FitText count = count_of(s, k.library); !count.empty()) {
        ty += k.s(tok::kS2);
        ty += wrapped_text(k, dl, {x, ty}, w, size, col::kText2, count.c_str());
    }
    if (s.credit != nullptr) {
        ty += k.s(tok::kS2);
        ty += wrapped_text(k, dl, {x, ty}, w, k.s(tok::kLabel), col::kText3, s.credit);
    }
    return std::max(codes_bottom, ty);
}

} // namespace

void song_sources_row(Kit& k, AboutPort& port) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = k.s(tok::kHit + tok::kS2);
    const Box b{at.x, at.y, at.x + w, at.y + h};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (tile(k, dl, "##about_sources", b, false)) {
        port.sources = {};
        port.sources.open = true;
        ImGui::SetScrollY(0.0f);
    }
    const float pad = k.s(tok::kS3);
    const float chevron = b.x1 - pad - k.s(tok::kIcon) * 0.5f;
    glyph(k, dl, icon::kChevron, {chevron, b.cy()}, k.s(tok::kIcon), col::kText3);
    const float size = k.s(tok::kBody);
    const float label_w = std::ceil(label_width(k.regular, size, "Song Sources")) + k.s(tok::kS1);
    label_at(k, dl, k.regular, size, {b.x0 + pad, b.y0, b.x0 + pad + label_w, b.y1},
             LabelAlign::Left, col::kText, "Song Sources");
    // The sources' plates, where the row has room for them all.
    const float side = k.s(sources_tok::kRowPlateW);
    const float tall = k.s(sources_tok::kRowPlateH);
    const float gap = k.s(tok::kS2);
    const float count = static_cast<float>(sources().size());
    float x = chevron - k.s(tok::kIcon) * 0.5f - pad - count * side - (count - 1.0f) * gap;
    if (x >= b.x0 + pad + label_w + pad) {
        const float y = std::round(b.cy() - tall * 0.5f);
        for (const Source& s : sources()) {
            plate(k, dl, {std::round(x), y, std::round(x) + side, y + tall}, s, LogoSlot::Row);
            x += side + gap;
        }
    }
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy({w, h});
}

void page_song_sources(Kit& k, AboutPort& port, bool wide) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const Box body{at.x, at.y, at.x + room.x, at.y + room.y};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    SongSourcesView& view = port.sources;
    // A wide page shows the list and the source together, so there is no step back to the list (a
    // window made wide while a source was open on its own).
    if (wide) {
        view.detail = false;
    }
    view.chosen = std::clamp(view.chosen, 0, static_cast<int>(sources().size()) - 1);
    const Source& chosen = sources()[static_cast<std::size_t>(view.chosen)];
    float bottom = body.y0;
    if (!wide && view.detail) {
        bottom = source_page(k, dl, port, chosen, body);
    } else {
        const float banner_h = k.s(wide ? sources_tok::kBannerH : sources_tok::kBannerNarrowH);
        if (banner(k, dl, {body.x0, body.y0, body.x1, body.y0 + banner_h}, wide)) {
            view.open = false;
            ImGui::SetScrollY(0.0f);
        }
        const float top = body.y0 + banner_h + k.s(tok::kHitGap);
        if (wide) {
            const float list_w = std::floor(
                std::min(k.s(sources_tok::kListMaxW), body.w() * sources_tok::kListShare));
            const float list_bottom = source_list(k, dl, port, body.x0, top, list_w, true);
            bottom =
                chosen_card(k, dl, port, sources()[static_cast<std::size_t>(view.chosen)],
                            body.x0 + list_w + k.s(tok::kHitGap), body.x1, top, list_bottom - top);
        } else {
            bottom = source_list(k, dl, port, body.x0, top, body.w(), false);
            if (view.restore_scroll) {
                view.restore_scroll = false;
                ImGui::SetScrollY(view.list_scroll);
            }
        }
    }
    ImGui::SetCursorScreenPos(at);
    // A little room under the last card, so a page scrolled to its end shows it whole.
    ImGui::Dummy({room.x, bottom - at.y + k.s(tok::kS2)});
}

bool song_sources_back(AboutPort& port) {
    SongSourcesView& view = port.sources;
    if (!view.open) {
        return false;
    }
    if (view.detail) {
        view.detail = false;
        view.restore_scroll = true;
    } else {
        view.open = false;
    }
    return true;
}

} // namespace etude::app::ui
