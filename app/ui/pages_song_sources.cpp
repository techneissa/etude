// SPDX-License-Identifier: GPL-3.0-or-later
// Song Sources, the page a row on About opens in its place: where the free songs come from, with a
// QR code for each source's site and, where it has one, for its donation or help page (drawn by
// source_list.hpp). A catalogue's song count is its listing's, shown once that has been read; the
// bundled ones are counted from the manifest. The state is the AboutPort's `sources`; Get songs'
// credits open the page too.
#include "pages.hpp"

#include "about_layout.hpp"
#include "about_port.hpp"
#include "fit_text.hpp"
#include "icons.hpp"
#include "library_screen_shared.hpp"
#include "source_list.hpp"

#include "../melody_book.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_text.hpp"
#include "tokens.hpp"

#include "etude/melody_manifest.hpp"
#include "etude/song_catalogue.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace etude::app::ui {

namespace {

// What the page calls the songs that come with the app.
constexpr const char* kBundledSourceName = "Traditional Songs";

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
            source_link(std::string(info.site))};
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
    mutopia.support = source_link(mutopia.site.url + "/contribute.html");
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
    dcml.site = source_link("https://www.epfl.ch/labs/dcml/");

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
        source_link("https://www.hymnwiki.org")};
    hymnwiki.bare = true;
    hymnwiki.more =
        std::to_string(hymns) + (hymns == 1 ? " melody" : " melodies") + " in Learn, built in";

    Source world{"##source_world",
                 kBundledSourceName,
                 std::nullopt,
                 std::nullopt,
                 "",
                 kSourceGold,
                 "Songs arranged for Etude, each checked against an old print on Wikimedia "
                 "Commons, DBNL or the Internet Archive.",
                 "CC0 arrangements of public-domain melodies",
                 source_link("https://commons.wikimedia.org")};
    FitText songs;
    lib_shared::songs_text(songs, melodies.songs.size());
    songs.append(", built in");
    world.more = songs.view();
    world.second = "Donate";
    world.support = source_link("https://donate.wikimedia.org");

    std::vector<Source> all{mutopia, piano_midi, openscore, dcml, hymnwiki, world};
    // A catalogue that is switched off is not shown.
    std::erase_if(
        all, [](const Source& s) { return s.catalogue && !catalogue_info(*s.catalogue).enabled; });
    return all;
}

SourceList& song_sources() {
    static SourceList list{"Song Sources", "Where Etude's free songs come from", make_sources()};
    return list;
}

} // namespace

void song_sources_row(Kit& k, AboutPort& port) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = k.s(tok::kHit + tok::kS2);
    const Box b{at.x, at.y, at.x + w, at.y + h};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (source_tile(k, dl, "##about_sources", b, false)) {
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
    const std::vector<Source>& sources = song_sources().sources;
    const float count = static_cast<float>(sources.size());
    float x = chevron - k.s(tok::kIcon) * 0.5f - pad - count * side - (count - 1.0f) * gap;
    if (x >= b.x0 + pad + label_w + pad) {
        const float y = std::round(b.cy() - tall * 0.5f);
        for (const Source& s : sources) {
            source_plate(k, dl, {std::round(x), y, std::round(x) + side, y + tall}, s, LogoSlot::Row);
            x += side + gap;
        }
    }
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy({w, h});
}

void page_song_sources(Kit& k, AboutPort& port, bool wide) {
    if (source_list_page(k, port, song_sources(), port.sources, wide)) {
        port.sources.open = false;
    }
}

bool song_sources_back(AboutPort& port) {
    SongSourcesView& view = port.sources;
    if (!view.open) {
        return false;
    }
    if (!source_list_back(view)) {
        view.open = false;
    }
    return true;
}

} // namespace etude::app::ui
