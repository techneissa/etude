// SPDX-License-Identifier: GPL-3.0-or-later
// Find Songs on the Web, the page Add songs opens in its place: a few sites with song files, each
// with a line on what it has, its size, its file types and a QR code (drawn by source_list.hpp).
// The player downloads on the phone and sends the file with the phone page. A site shows its own
// logo (assets/brands/), or its letters where there is no file of it. The sizes are the sites' own
// numbers, rounded down.
#include "add_songs_sources.hpp"

#include "about_port.hpp"
#include "library_screen_shared.hpp"
#include "source_list.hpp"

#include "kit_chip.hpp"
#include "kit_core.hpp"
#include "tokens.hpp"

#include <optional>

namespace etude::app::ui {

namespace {

struct SiteWords {
    const char* line;
    const char* size;
    const char* files;
};

Source site(const char* id, const char* name, const char* letters, ImVec4 colour, const char* url,
            const SiteWords& words) {
    Source s{id,     name,       std::nullopt, std::nullopt,     letters,
             colour, words.line, words.size,   source_link(url), words.files};
    s.fact_heading = "Size";
    s.more_heading = "Files";
    return s;
}

// `s` with its logo; `bare`: it reads on the dark card. `credit`: what the logo's licence asks for.
Source with_logo(Source s, SourceLogo logo, bool bare = false, const char* credit = nullptr) {
    s.logo = logo;
    s.bare = bare;
    s.credit = credit;
    return s;
}

// The sites whose files Etude plays first; IMSLP's are mostly pictures of pages.
SourceList& find_sites() {
    static SourceList list{
        "Find Songs on the Web",
        "Download a song, then send it with the phone page",
        {with_logo(
             site("##find_mutopia", "Mutopia", "M", {0.44f, 0.66f, 0.88f, 1.0f},
                  "https://www.mutopiaproject.org",
                  {"Free sheet music that volunteers typed up. Get songs already has its piano "
                   "pieces.",
                   "Over 2,100 pieces",
                   "PDF, MIDI and LilyPond. Public domain or Creative Commons."}),
             SourceLogo::Mutopia, false, "Logo: Glen Larsen, CC BY-NC-SA 3.0"),
         with_logo(
             site("##find_cpdl", "CPDL", "CPDL", {0.61f, 0.77f, 0.48f, 1.0f},
                  "https://www.cpdl.org",
                  {"Free scores for choirs and singers.", "Over 56,000 choral and vocal works",
                   "PDF, and on many pages MIDI or MusicXML."}),
             SourceLogo::Cpdl, false, "Logo: Susan Partlan, CC BY-SA 3.0"),
         with_logo(site("##find_musescore", "MuseScore.com", "MS", {0.36f, 0.72f, 0.80f, 1.0f},
                        "https://musescore.com",
                        {"Scores that players share, from classical to film and game music.",
                         "Over 3.5 million scores",
                         "PDF, MIDI or MusicXML. A free account gets public-domain and original "
                         "pieces; most others need a paid plan."}),
                   SourceLogo::MuseScore),
         with_logo(site("##find_session", "The Session", "TS", kSourceGold,
                        "https://thesession.org",
                        {"Irish traditional tunes that musicians share: jigs, reels, hornpipes "
                         "and more.",
                         "Over 23,000 tunes", "ABC or MIDI, free."}),
                   SourceLogo::Session, true),
         site("##find_abc", "abcnotation.com", "ABC", {0.88f, 0.46f, 0.62f, 1.0f},
              "https://abcnotation.com",
              {"A search across folk and traditional tunes from many websites.",
               "About 800,000 tunes", "ABC, MIDI or MusicXML, free."}),
         with_logo(
             site("##find_imslp", "IMSLP", "IMSLP", {0.66f, 0.56f, 0.9f, 1.0f}, "https://imslp.org",
                  {"A very large library of scanned sheet music, mostly classical.",
                   "Over 890,000 scores", "Free. Mostly PDF, which Etude keeps but cannot play."}),
             SourceLogo::Imslp)}};
    return list;
}

} // namespace

void find_songs_header(Kit& k, ImVec2 body) {
    if (k.sources == nullptr || k.sources->open() != SourcesSheet::None) {
        return;
    }
    constexpr const char* kWords = "Find songs on the web";
    ChipOpts o;
    o.icon = lib_shared::lib_icon::kGlobe;
    const ImVec2 win = ImGui::GetWindowPos();
    const float y = win.y + (ImGui::GetWindowSize().y - k.s(tok::kHit)) * 0.5f;
    if (chip(k, "##find_songs", kWords, {win.x + body.x - chip_width(k, o.icon, kWords), y}, o)) {
        k.sources->web = {};
        k.sources->web.restore_scroll = true; // the page body starts at its top
        k.sources->set_open(SourcesSheet::Web);
    }
}

void page_find_songs(Kit& k, SourcesPort& port, bool wide) {
    static NullAboutPort no_browser;
    AboutPort& links = k.about != nullptr ? *k.about : no_browser;
    if (source_list_page(k, links, find_sites(), port.web, wide)) {
        port.set_open(SourcesSheet::None);
    }
}

bool find_songs_back(SourcesPort& port) {
    if (port.open() != SourcesSheet::Web) {
        return false;
    }
    if (!source_list_back(port.web)) {
        port.set_open(SourcesSheet::None);
    }
    return true;
}

} // namespace etude::app::ui
