// SPDX-License-Identifier: GPL-3.0-or-later
// What kind of piece a song is, for filtering and search: style, era, level, length and hands, read
// from what a library song or a catalogue entry already says. What nothing says stays unknown,
// never a guess. Pure functions over a few values.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace etude {

struct CatalogueEntry;

// A song may have several styles (a ragtime piece is Jazz and Rag) or none (unknown). The period
// a catalogue tags a piece with ("Baroque", "Romantic") is its era, not a style.
enum class SongStyle : std::uint8_t { Jazz, Rag, Popular, Folk, Hymn, March, Waltz, Nocturne };
inline constexpr int kSongStyleCount = 8;
// Early: Medieval and Renaissance.
enum class SongEra : std::uint8_t {
    Unknown,
    Early,
    Baroque,
    Classical,
    Romantic,
    Modern,
    Contemporary,
};
inline constexpr int kSongEraCount = 7;
enum class SongLength : std::uint8_t { Unknown, Short, Medium, Long };
enum class SongHandCount : std::uint8_t { Unknown, One, Two };

// A song under this is short, over kLongSongS long, anything between (both ends too) medium.
inline constexpr double kShortSongS = 120.0;
inline constexpr double kLongSongS = 360.0;

// A composer's era is read from the year they were born: before the first of these, Early.
inline constexpr int kBaroqueBornFrom = 1565;
inline constexpr int kClassicalBornFrom = 1712;
inline constexpr int kRomanticBornFrom = 1782;
inline constexpr int kModernBornFrom = 1862;
inline constexpr int kContemporaryBornFrom = 1930;

constexpr std::uint16_t category_bit(SongStyle s) {
    return static_cast<std::uint16_t>(1u << static_cast<int>(s));
}
constexpr std::uint8_t category_bit(SongEra e) {
    return static_cast<std::uint8_t>(1u << static_cast<int>(e));
}
constexpr std::uint8_t category_bit(SongLength l) {
    return static_cast<std::uint8_t>(1u << static_cast<int>(l));
}
constexpr std::uint8_t category_bit(SongHandCount h) {
    return static_cast<std::uint8_t>(1u << static_cast<int>(h));
}
// A level of 1 to 5 (level_name), as BrowseOrder::levels counts its bits.
constexpr std::uint8_t level_category_bit(int level) {
    return static_cast<std::uint8_t>(1u << (level - 1));
}

std::string_view song_style_name(SongStyle style);
std::string_view song_era_name(SongEra era);          // "Unknown" for Unknown
std::string_view song_length_name(SongLength length); // "Short", "Medium", "Long"
// The style word a catalogue's listing gives a piece (Mutopia: "Romantic", "Jazz"); empty for a
// catalogue that gives none.
std::string_view catalogue_style_tag(const CatalogueEntry& entry);

struct SongCategories {
    std::uint16_t styles = 0; // category_bit(SongStyle) for each; none: unknown
    SongEra era = SongEra::Unknown;
    std::uint8_t level = 0; // 1 to 5; 0 unknown
    SongLength length = SongLength::Unknown;
    SongHandCount hands = SongHandCount::Unknown;

    friend bool operator==(const SongCategories&, const SongCategories&) = default;
};

// What a song says about itself; anything left empty or 0 is not known.
struct CategoryFacts {
    std::string_view title;
    std::string_view composer;
    int composer_born = 0;      // the year, when the source gives it
    std::string_view born_of;   // the composer it gave it for: it counts while `composer` is that
    std::string_view style_tag; // the catalogue's own style word ("Romantic", "Popular / Dance")
    std::string_view genre;     // the player's genre, else the song's folder
    int level = 0;              // 1 to 5
    double duration_s = 0.0;
    int left_notes = 0;
    int right_notes = 0;
    int unknown_notes = 0; // notes with no hand: the hands are not known
};

// The style comes from the catalogue's tag and the genre, and from a form the title names (rag,
// waltz, nocturne, march). The era comes from the composer (composer_era), else from the
// catalogue's tag; a genre never gives an era.
SongCategories categories_of(const CategoryFacts& facts);
// A catalogue entry: no file has been read, so no length or hands, and a level only when the title
// states one (title_level).
SongCategories categories_of(const CatalogueEntry& entry);

// The level a title states for its arrangement, 1 to 5; 0 when it states none. Only a level word
// set apart counts: in brackets, last after a dash, comma or colon, before "version",
// "arrangement", "edition" or "piano", "level 3", "simplified" or "for beginners". "Simple" set
// apart counts as "simplified" does. "The Easy Winners", "Take It Easy" and "Simple Gifts" state
// none.
int title_level(std::string_view title);

// The composer's birth year: written after the name ("Satie (1866-1925)"), else from a table of
// common composers; 0 when neither says. A surname alone counts only for a composer it commonly
// means ("Bach" is Johann Sebastian, "Mozart" Wolfgang Amadeus), not where several are as likely
// ("Strauss") or the surname is an everyday one ("Field").
int composer_born_year(std::string_view composer);
// The composer's era: set by hand for a few the birth year files wrong (Rachmaninoff is Romantic),
// else by `born` (when the source gives it), else by composer_born_year. Unknown when none says.
SongEra composer_era(std::string_view composer, int born = 0);
// The year written as "(1866-1925)" or "(1988-)" in a composer's name; 0 for none.
int written_born_year(std::string_view composer);
SongEra era_of_born_year(int year); // Unknown for 0

// ---- Filtering

// The categories a song must be in. A field with no bit keeps every song; one with bits keeps the
// songs in any of them (never an unknown one). All the fields set must hold.
struct CategoryFilter {
    std::uint16_t styles = 0; // category_bit(SongStyle)
    std::uint8_t eras = 0;    // category_bit(SongEra)
    std::uint8_t levels = 0;  // level_category_bit
    std::uint8_t lengths = 0; // category_bit(SongLength)
    std::uint8_t hands = 0;   // category_bit(SongHandCount)

    bool empty() const { return !styles && !eras && !levels && !lengths && !hands; }
    friend bool operator==(const CategoryFilter&, const CategoryFilter&) = default;
};
bool passes(const SongCategories& song, const CategoryFilter& filter);
// What a row of filter chips offers: adds the song's value of each category to `offered` when the
// song passes every other category of `chosen`, so a chip never leads to nothing and a second
// choice in one category stays offered. Unknown values are never offered.
void offer_categories(const SongCategories& song, const CategoryFilter& chosen,
                      CategoryFilter& offered);

// The category the search words at the start of `words` name ("jazz", "easy", "short", "baroque",
// "two hands"), into `out`; returns how many words it took, 0 when they name none. The words are
// folded (fold_for_search) and cut as the search cuts them.
std::size_t category_words(std::span<const std::string_view> words, CategoryFilter& out);

} // namespace etude
