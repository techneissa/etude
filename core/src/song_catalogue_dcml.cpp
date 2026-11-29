// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/song_catalogue.hpp"

#include "song_catalogue_internal.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace etude {

namespace {

constexpr std::array<std::string_view, 10> kCorpora{
    "beethoven_piano_sonatas", "chopin_mazurkas",      "debussy_suite_bergamasque",
    "dvorak_silhouettes",      "grieg_lyric_pieces",   "liszt_pelerinage",
    "medtner_tales",           "mozart_piano_sonatas", "schumann_kinderszenen",
    "tchaikovsky_seasons"};
constexpr std::string_view kRaw = "https://raw.githubusercontent.com/DCMLab/";

// The next row of a tab-separated table, into `row`; false at the end. A field in quotes may hold
// tabs, line breaks and a doubled quote for one quote.
bool next_row(std::string_view text, std::size_t& at, std::vector<std::string>& row) {
    if (at >= text.size()) {
        return false;
    }
    row.assign(1, {});
    bool quoted = false;
    for (; at < text.size(); ++at) {
        const char c = text[at];
        if (quoted) {
            if (c != '"') {
                row.back() += c;
            } else if (at + 1 < text.size() && text[at + 1] == '"') {
                row.back() += '"';
                ++at;
            } else {
                quoted = false;
            }
        } else if (c == '"' && row.back().empty()) {
            quoted = true;
        } else if (c == '\t') {
            row.emplace_back();
        } else if (c == '\n') {
            ++at;
            break;
        } else if (c != '\r') {
            row.back() += c;
        }
    }
    return true;
}

} // namespace

std::span<const std::string_view> dcml_corpora() { return kCorpora; }

std::string dcml_index_url(std::string_view corpus) {
    return std::string(kRaw) + std::string(corpus) + "/main/metadata.tsv";
}

void parse_dcml_corpus(std::string_view tsv, std::string_view corpus,
                       std::vector<CatalogueEntry>& out) {
    // The corpora's tables share these column names, among many others and in no one order.
    constexpr std::array<std::string_view, 6> kColumns{
        "piece", "composer", "workTitle", "workNumber", "movementNumber", "movementTitle"};
    if (tsv.starts_with("\xEF\xBB\xBF")) {
        tsv.remove_prefix(3); // a byte-order mark would be part of the first column's name
    }
    std::size_t at = 0;
    std::vector<std::string> row;
    if (!next_row(tsv, at, row)) {
        return;
    }
    std::array<std::size_t, kColumns.size()> column{};
    for (std::size_t i = 0; i < kColumns.size(); ++i) {
        column[i] =
            static_cast<std::size_t>(std::find(row.begin(), row.end(), kColumns[i]) - row.begin());
        if (column[i] == row.size()) {
            return;
        }
    }
    const CatalogueInfo& info = catalogue_info(CatalogueId::Dcml);
    while (next_row(tsv, at, row)) {
        std::array<std::string, kColumns.size()> field;
        for (std::size_t i = 0; i < kColumns.size(); ++i) {
            field[i] = column[i] < row.size()
                           ? std::string(catalogue_detail::trimmed(row[column[i]]))
                           : std::string();
        }
        const auto& [piece, composer, work, number, movement, name] = field;
        if (piece.empty() || work.empty() || piece.find('/') != std::string::npos) {
            continue;
        }
        CatalogueEntry e;
        e.source = CatalogueId::Dcml;
        e.id = std::string(corpus) + "/" + piece;
        e.composer = composer;
        // "Lyric Pieces: 1. Arietta" with the opus beside it; a piece with no name of its own
        // ("Mazurkas, Op. 30 No. 2") is told apart by the opus and its number.
        e.title = work;
        if (!name.empty()) {
            e.title += ": " + (movement.empty() ? name : movement + ". " + name);
            e.detail = number;
        } else {
            e.title += number.empty() ? "" : ", " + number;
            e.title += movement.empty() ? "" : " No. " + movement;
        }
        const std::string file = "MS3/" + catalogue_detail::url_path(piece) + ".mscx";
        e.url = std::string(kRaw) + std::string(corpus) + "/main/" + file;
        e.page = "https://github.com/DCMLab/" + std::string(corpus) + "/blob/main/" + file;
        e.licence = std::string(info.licence);
        e.licence_url = "https://creativecommons.org/licenses/by-nc-sa/4.0/";
        e.credit = std::string(info.credit);
        if (catalogue_file_allowed(e)) {
            out.push_back(std::move(e));
        }
    }
}

} // namespace etude
