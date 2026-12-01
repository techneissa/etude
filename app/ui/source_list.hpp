// SPDX-License-Identifier: GPL-3.0-or-later
// A page of web sites with a QR code for each, as Song Sources and Find Songs on the Web show them:
// a banner with Back, then
//   wide    (a page of two columns tall enough) the list of sites and beside it the chosen one;
//   short   (two columns, less tall) the list in two columns; a tap opens the site in the list's
//           place, with its own Back;
//   narrow  the same with the list in one column.
// A site shows its logo (assets/brands/), on a white plate where part of it would be lost on the
// dark card, or its letters. Sizes are `sources_tok` (about_layout.hpp).
#pragma once

#include "about_port.hpp"
#include "brand_marks.hpp"
#include "kit_core.hpp"

#include "etude/song_catalogue.hpp"

#include <optional>
#include <string>
#include <vector>

namespace etude::app::ui {

inline constexpr ImVec4 kSourceGold{0.93f, 0.76f, 0.42f, 1.0f};

// An address a code opens, and its site's name as it is read out under the code. Worked out once.
struct SourceLink {
    std::string url;
    std::string name;
};

SourceLink source_link(std::string url);

// A site has two facts, each under a heading beside the other on a wide page (an empty one is left
// out): a source's licence and its song count, or a song site's size and its files.
struct Source {
    const char* id; // the row's ImGui id
    const char* name;
    std::optional<CatalogueId> catalogue; // whose listing gives the second fact, the count
    std::optional<SourceLogo> logo;       // none: the letters, or a globe when there are none
    const char* letters;                  // also for a logo whose file cannot be read
    ImVec4 colour;                        // behind the letters and the globe
    const char* line;
    std::string fact; // the first one
    SourceLink site;
    std::string more{};           // the second one, unless `catalogue` gives it
    const char* second = nullptr; // "Donate" or "Help Out"; null: the source has neither page
    SourceLink support{};
    const char* credit = nullptr; // the logo's credit, where its licence asks for one
    bool bare = false;            // its logo reads on the dark card, so it gets no white plate
    const char* fact_heading = "Licence";
    const char* more_heading = "Songs";
};

// A site's name on at most two lines of `room`, kept until the room or the scale changes.
struct SourceNameLines {
    ImFont* font = nullptr;
    float size = 0.0f;
    float room = -1.0f;
    std::vector<std::string> lines;
};

struct SourceList {
    const char* title;
    const char* under; // the banner's second line
    std::vector<Source> sources;
    std::vector<SourceNameLines> names{}; // the page's own cache
};

// A site's mark: its logo (on a white plate unless it is `bare`), else its letters (or the globe)
// on staff lines.
void source_plate(const Kit& k, ImDrawList* dl, const Box& b, const Source& s, LogoSlot slot);

// A pressable card; true on a tap.
bool source_tile(Kit& k, ImDrawList* dl, const char* id, const Box& b, bool selected);

// The page over the content region, from `view`; `links` opens an address where the machine has a
// browser. True on the banner's Back (the caller closes the page).
bool source_list_page(Kit& k, AboutPort& links, SourceList& list, SongSourcesView& view, bool wide);

// One step back from a site opened on its own: false when the list is showing.
bool source_list_back(SongSourcesView& view);

} // namespace etude::app::ui
