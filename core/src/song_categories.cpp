// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/song_categories.hpp"

#include "etude/song_catalogue.hpp"
#include "etude/song_versions.hpp"

#include "song_versions_internal.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <string>
#include <vector>

namespace etude {

namespace {

constexpr CategoryFilter style(SongStyle s) { return {category_bit(s), 0, 0, 0, 0}; }
constexpr CategoryFilter era(SongEra e) { return {0, category_bit(e), 0, 0, 0}; }
constexpr CategoryFilter levels(int from, int to) {
    std::uint8_t bits = 0;
    for (int l = from; l <= to; ++l) {
        bits |= level_category_bit(l);
    }
    return {0, 0, bits, 0, 0};
}
constexpr CategoryFilter length(SongLength l) { return {0, 0, 0, category_bit(l), 0}; }
constexpr CategoryFilter hands(SongHandCount h) { return {0, 0, 0, 0, category_bit(h)}; }

struct Word {
    std::string_view word;
    CategoryFilter filter;
    bool form = false; // a form a title may name
};
constexpr Word kWords[] = {
    {"jazz", style(SongStyle::Jazz)},
    {"jazzy", style(SongStyle::Jazz)},
    {"rag", style(SongStyle::Rag), true},
    {"rags", style(SongStyle::Rag), true},
    {"ragtime", style(SongStyle::Rag), true},
    {"popular", style(SongStyle::Popular)},
    {"pop", style(SongStyle::Popular)},
    {"folk", style(SongStyle::Folk)},
    {"hymn", style(SongStyle::Hymn)},
    {"hymns", style(SongStyle::Hymn)},
    {"gospel", style(SongStyle::Hymn)},
    {"march", style(SongStyle::March), true},
    {"marches", style(SongStyle::March), true},
    {"marche", style(SongStyle::March), true},
    {"marsch", style(SongStyle::March), true},
    {"waltz", style(SongStyle::Waltz), true},
    {"waltzes", style(SongStyle::Waltz), true},
    {"valse", style(SongStyle::Waltz), true},
    {"walzer", style(SongStyle::Waltz), true},
    {"nocturne", style(SongStyle::Nocturne), true},
    {"nocturnes", style(SongStyle::Nocturne), true},
    {"medieval", era(SongEra::Early)},
    {"renaissance", era(SongEra::Early)},
    {"baroque", era(SongEra::Baroque)},
    {"classical", era(SongEra::Classical)},
    {"romantic", era(SongEra::Romantic)},
    {"modern", era(SongEra::Modern)},
    {"contemporary", era(SongEra::Contemporary)},
    {"easy", levels(1, 2)},
    {"beginner", levels(1, 2)},
    {"beginners", levels(1, 2)},
    // A title's "(Simple)" is level 1 (title_level), the library calls level 2 "Simple".
    {"simple", levels(1, 2)},
    {"medium", levels(3, 3)},
    {"intermediate", levels(3, 3)},
    {"hard", levels(4, 5)},
    {"difficult", levels(4, 5)},
    {"advanced", levels(4, 5)},
    {"expert", levels(5, 5)},
    {"virtuoso", levels(5, 5)},
    {"short", length(SongLength::Short)},
    {"long", length(SongLength::Long)},
};

const Word* find_word(std::string_view word) {
    const auto* it = std::find_if(std::begin(kWords), std::end(kWords),
                                  [&](const Word& w) { return w.word == word; });
    return it == std::end(kWords) ? nullptr : it;
}

// The styles `text` names; with `forms_only`, only the forms (what a title may say).
std::uint16_t styles_in(std::string_view text, bool forms_only) {
    std::uint16_t out = 0;
    const std::vector<TitleToken> t = tokens_of(text);
    for (std::size_t i = 0; i < t.size(); ++i) {
        const Word* w = find_word(t[i].word);
        // A rag doll is no rag.
        const bool doll = t[i].word == "rag" && i + 1 < t.size() && t[i + 1].word == "doll";
        if (w != nullptr && (w->form || !forms_only) && !doll) {
            out |= w->filter.styles;
        }
    }
    return out;
}

// The era a catalogue's style word names.
SongEra era_in(std::string_view tag) {
    for (const TitleToken& t : tokens_of(tag)) {
        const Word* w = find_word(t.word);
        if (w != nullptr && w->filter.eras != 0) {
            return static_cast<SongEra>(std::countr_zero(w->filter.eras));
        }
    }
    return SongEra::Unknown;
}

int level_of_label(VersionLabel label) {
    switch (label) {
    case VersionLabel::Beginner:
    case VersionLabel::Easy:
        return 1;
    case VersionLabel::Medium:
        return 3;
    case VersionLabel::Hard:
        return 4;
    case VersionLabel::Expert:
        return 5;
    case VersionLabel::None:
    case VersionLabel::Original:
        break;
    }
    return 0;
}

} // namespace

// Mutopia words it last in the piece's detail line.
std::string_view catalogue_style_tag(const CatalogueEntry& e) {
    if (e.source != CatalogueId::Mutopia) {
        return {};
    }
    const std::string_view detail = e.detail;
    const std::size_t comma = detail.rfind(", ");
    return comma == std::string_view::npos ? detail : detail.substr(comma + 2);
}

std::string_view song_length_name(SongLength l) {
    constexpr std::array<std::string_view, 4> kNames{"Unknown", "Short", "Medium", "Long"};
    return kNames[static_cast<std::size_t>(l)];
}

std::string_view song_style_name(SongStyle s) {
    constexpr std::array<std::string_view, kSongStyleCount> kNames{
        "Jazz", "Rag", "Popular", "Folk", "Hymn", "March", "Waltz", "Nocturne"};
    return kNames[static_cast<std::size_t>(s)];
}

std::string_view song_era_name(SongEra e) {
    constexpr std::array<std::string_view, kSongEraCount> kNames{
        "Unknown", "Medieval/Renaissance", "Baroque", "Classical", "Romantic",
        "Modern",  "Contemporary"};
    return kNames[static_cast<std::size_t>(e)];
}

SongEra era_of_born_year(int year) {
    return year <= 0                      ? SongEra::Unknown
           : year < kBaroqueBornFrom      ? SongEra::Early
           : year < kClassicalBornFrom    ? SongEra::Baroque
           : year < kRomanticBornFrom     ? SongEra::Classical
           : year < kModernBornFrom       ? SongEra::Romantic
           : year < kContemporaryBornFrom ? SongEra::Modern
                                          : SongEra::Contemporary;
}

int title_level(std::string_view title) {
    // A dash parts words even with no space beside it ("Canon–Easy"); " - " is as many bytes.
    std::string text(title);
    for (const std::string_view dash : {"\xE2\x80\x93", "\xE2\x80\x94"}) {
        for (std::size_t at = text.find(dash); at != std::string::npos; at = text.find(dash, at)) {
            text.replace(at, dash.size(), " - ");
        }
    }
    title = text;
    const std::vector<TitleToken> t = tokens_of(title);
    for (std::size_t i = 0; i < t.size(); ++i) {
        const std::string_view next = i + 1 < t.size() ? std::string_view(t[i + 1].word) : "";
        if (t[i].word == "level" || t[i].word == "lvl") {
            const int level = level_of_label(version_label("level " + std::string(next)));
            if (level != 0) {
                return level;
            }
        }
        // "Simple" is read as "simplified" is, but only set apart ("Simple Gifts" is a song).
        const bool simple = t[i].word == "simple";
        const int level = level_of_label(simple ? VersionLabel::Easy : t[i].level);
        if (level == 0) {
            continue;
        }
        if (t[i].anywhere) {
            return level;
        }
        const std::string_view before = title.substr(0, t[i].begin);
        const std::size_t open = before.find_last_of("([");
        const bool bracketed = open != std::string_view::npos &&
                               before.find_first_of(")]", open) == std::string_view::npos;
        // The last word, after a dash, comma or colon ("Canon - easy", not "Take It Easy").
        const std::size_t mark = before.find_last_not_of(' ');
        const bool tail = i + 1 == t.size() && mark != std::string_view::npos &&
                          std::string_view("-,:;|").find(before[mark]) != std::string_view::npos;
        const bool beginners = i > 0 && t[i - 1].word == "for" && t[i].word.starts_with("beginner");
        if (bracketed || tail || beginners || t[i].word == "simplified" || next == "version" ||
            next == "arrangement" || next == "edition" || next == "piano") {
            return level;
        }
    }
    return 0;
}

SongCategories categories_of(const CategoryFacts& f) {
    SongCategories out;
    out.styles = static_cast<std::uint16_t>(styles_in(f.style_tag, false) |
                                            styles_in(f.genre, false) | styles_in(f.title, true));
    out.era = composer_era(f.composer, f.born_of == f.composer ? f.composer_born : 0);
    if (out.era == SongEra::Unknown) {
        out.era = era_in(f.style_tag);
    }
    out.level = f.level >= 1 && f.level <= 5 ? static_cast<std::uint8_t>(f.level) : 0;
    if (f.duration_s > 0.0) {
        out.length = f.duration_s < kShortSongS  ? SongLength::Short
                     : f.duration_s > kLongSongS ? SongLength::Long
                                                 : SongLength::Medium;
    }
    if (f.unknown_notes == 0 && (f.left_notes > 0 || f.right_notes > 0)) {
        out.hands = f.left_notes > 0 && f.right_notes > 0 ? SongHandCount::Two : SongHandCount::One;
    }
    return out;
}

SongCategories categories_of(const CatalogueEntry& e) {
    CategoryFacts f;
    f.title = e.title;
    f.composer = e.composer;
    f.composer_born = e.composer_born;
    f.born_of = e.composer;
    f.style_tag = catalogue_style_tag(e);
    f.level = title_level(e.title);
    return categories_of(f);
}

bool passes(const SongCategories& s, const CategoryFilter& f) {
    return (f.styles == 0 || (s.styles & f.styles) != 0) &&
           (f.eras == 0 || (f.eras & category_bit(s.era)) != 0) &&
           (f.levels == 0 || (s.level != 0 && (f.levels & level_category_bit(s.level)) != 0)) &&
           (f.lengths == 0 || (f.lengths & category_bit(s.length)) != 0) &&
           (f.hands == 0 || (f.hands & category_bit(s.hands)) != 0);
}

void offer_categories(const SongCategories& s, const CategoryFilter& chosen,
                      CategoryFilter& offered) {
    // Which categories of `chosen` the song misses: it counts for a category only when no other
    // one leaves it out.
    const bool style = chosen.styles == 0 || (s.styles & chosen.styles) != 0;
    const bool era = chosen.eras == 0 || (chosen.eras & category_bit(s.era)) != 0;
    const bool level =
        chosen.levels == 0 || (s.level != 0 && (chosen.levels & level_category_bit(s.level)) != 0);
    const bool length = chosen.lengths == 0 || (chosen.lengths & category_bit(s.length)) != 0;
    const bool hands = chosen.hands == 0 || (chosen.hands & category_bit(s.hands)) != 0;
    const int misses = !style + !era + !level + !length + !hands;
    if (misses > 1) {
        return;
    }
    const auto counts = [misses](bool passed) { return misses == 0 || !passed; };
    if (counts(style)) {
        offered.styles |= s.styles;
    }
    if (counts(era) && s.era != SongEra::Unknown) {
        offered.eras |= category_bit(s.era);
    }
    if (counts(level) && s.level != 0) {
        offered.levels |= level_category_bit(s.level);
    }
    if (counts(length) && s.length != SongLength::Unknown) {
        offered.lengths |= category_bit(s.length);
    }
    if (counts(hands) && s.hands != SongHandCount::Unknown) {
        offered.hands |= category_bit(s.hands);
    }
}

std::size_t category_words(std::span<const std::string_view> words, CategoryFilter& out) {
    if (words.empty()) {
        return 0;
    }
    // "one hand", "two hands", "both hands", "one handed".
    if (words.size() > 1 && (words[1] == "hand" || words[1] == "hands" || words[1] == "handed")) {
        if (words[0] == "one" || words[0] == "1" || words[0] == "single") {
            out = hands(SongHandCount::One);
            return 2;
        }
        if (words[0] == "two" || words[0] == "2" || words[0] == "both") {
            out = hands(SongHandCount::Two);
            return 2;
        }
    }
    const Word* w = find_word(words[0]);
    if (w == nullptr) {
        return 0;
    }
    out = w->filter;
    return 1;
}

} // namespace etude
