// SPDX-License-Identifier: GPL-3.0-or-later
// Song categories, the rules alone: composers, title levels, length, hands and genre. A wrong one
// hides a song the player asked for, or shows the wrong one.
#include "etude/library.hpp"
#include "etude/library_browse.hpp"
#include "etude/song_categories.hpp"

#include <doctest/doctest.h>

#include <utility>

using namespace etude;

TEST_CASE("categories: a composer's birth year, only when the name says who it is") {
    struct Row {
        const char* name;
        int born;
    };
    const Row rows[] = {
        {"J. S. Bach", 1685},
        {"Bach", 1685},
        {"C. P. E. Bach", 1714},
        {"P. D. Q. Bach", 0},
        {"L. V. Beethoven", 1770},
        {"Beethoven, Ludwig van", 1770},
        {"F. F. Chopin", 1810},
        {"Frédéric Chopin", 1810},
        {"George Frideric Handel", 1685},
        {"Antonín Dvořák", 1841},
        {"J. Strauss Jr.", 1825},
        {"Richard Strauss", 1864},
        {"Strauss", 0},
        {"N. Rimsky-Korsakov", 1844},
        {"F. Mendelssohn-Bartholdy", 1809},
        {"Fanny (Mendelssohn) Hensel", 1805},
        {"Clara Schumann", 1819},
        {"Schumann", 1810},
        {"John Williams", 0},
        {"John Field", 1782},
        {"Field", 0},
        {"Traditional", 0},
        {"J. Bach", 0},
        {"Johann Brahms", 1833},
        {"Franz Peter Schubert", 1797},
        {"Serge Rachmaninoff", 1873},
        {"Edward Grieg", 1843},
        {"Ferenc Liszt", 1811},
        {"Piotr Ilyich Tchaikovsky", 1840},
        {"Sir Edward Elgar", 1857},
        {"Elgar, Sir Edward", 1857},
        {"Tchaikovsky, P. I.", 1840},
        {"Guy d\xE2\x80\x99 Hardelot", 1857},
    };
    for (const Row& r : rows) {
        CAPTURE(r.name);
        CHECK(composer_born_year(r.name) == r.born);
    }
    // Filed by hand where the year says otherwise.
    const std::pair<const char*, SongEra> by_hand[] = {
        {"Sergei Rachmaninov", SongEra::Romantic}, {"Richard Strauss", SongEra::Romantic},
        {"Enrique Granados", SongEra::Romantic},   {"Amy Beach", SongEra::Romantic},
        {"F. Kuhlau", SongEra::Classical},         {"C. Debussy", SongEra::Modern},
    };
    for (const auto& [name, era] : by_hand) {
        CAPTURE(name);
        CHECK(composer_era(name) == era);
    }
    const std::pair<int, SongEra> eras[] = {
        {0, SongEra::Unknown},     {1564, SongEra::Early},       {1565, SongEra::Baroque},
        {1711, SongEra::Baroque},  {1712, SongEra::Classical},   {1781, SongEra::Classical},
        {1782, SongEra::Romantic}, {1861, SongEra::Romantic},    {1862, SongEra::Modern},
        {1929, SongEra::Modern},   {1930, SongEra::Contemporary}};
    for (const auto& [year, era] : eras) {
        CAPTURE(year);
        CHECK(era_of_born_year(year) == era);
    }
}

TEST_CASE("categories: level from a title, length and hands from the song") {
    const std::pair<const char*, int> titles[] = {
        {"Für Elise (Easy)", 1},
        {"Für Elise (Easy Piano Version)", 1},
        {"Canon in D - easy", 1},
        {"Minuet for beginners", 1},
        {"Sonata level 3", 3},
        // "Level 2" is the Easy step, written as two words or one.
        {"Minuet lvl 2", 1},
        {"Minuet lvl2", 1},
        {"Gymnopedie, simplified", 1},
        {"Etude (Simple)", 1},
        {"Rondo - Simple", 1},
        {"Canon\xE2\x80\x93"
         "Easy",
         1},
        {"Simple Gifts", 0},
        {"Toccata [Advanced]", 4},
        {"The Easy Winners", 0},
        {"Hard Times Come Again No More", 0},
        {"Original Rags", 0},
        {"Take It Easy", 0},
        {"Rondo", 0},
    };
    for (const auto& [title, level] : titles) {
        CAPTURE(title);
        CHECK(title_level(title) == level);
    }
    const std::pair<double, SongLength> lengths[] = {{0.0, SongLength::Unknown},
                                                     {119.9, SongLength::Short},
                                                     {120.0, SongLength::Medium},
                                                     {360.0, SongLength::Medium},
                                                     {360.1, SongLength::Long}};
    for (const auto& [seconds, length] : lengths) {
        CAPTURE(seconds);
        CategoryFacts f;
        f.duration_s = seconds;
        CHECK(categories_of(f).length == length);
    }
    struct Hands {
        int left, right, unknown;
        SongHandCount count;
    };
    const Hands hands[] = {{10, 10, 0, SongHandCount::Two},
                           {0, 10, 0, SongHandCount::One},
                           {10, 0, 0, SongHandCount::One},
                           {0, 0, 0, SongHandCount::Unknown},
                           {0, 10, 5, SongHandCount::Unknown}};
    for (const Hands& h : hands) {
        CategoryFacts f;
        f.left_notes = h.left;
        f.right_notes = h.right;
        f.unknown_notes = h.unknown;
        CHECK(categories_of(f).hands == h.count);
    }
}

TEST_CASE("categories: a library song's genre gives a style, never an era") {
    CategoryFacts f;
    f.title = "My song";
    f.genre = "Classical Jazz";
    CHECK(categories_of(f).styles == category_bit(SongStyle::Jazz));
    CHECK(categories_of(f).era == SongEra::Unknown);
}

TEST_CASE("categories: filters combine, and a row offers what the other rows let through") {
    BrowseSong easy_jazz;
    easy_jazz.categories.styles = category_bit(SongStyle::Jazz);
    easy_jazz.categories.era = SongEra::Modern;
    easy_jazz.categories.length = SongLength::Short;
    easy_jazz.difficulty = 1;
    easy_jazz.left = easy_jazz.right = true;
    BrowseSong hard_jazz = easy_jazz;
    hard_jazz.difficulty = 4;
    hard_jazz.left = false;
    BrowseSong easy_baroque = easy_jazz;
    easy_baroque.categories.styles = 0;
    easy_baroque.categories.era = SongEra::Baroque;
    BrowseSong unread; // nothing known: out of every filtered list, offered nowhere

    BrowseOrder order;
    order.styles = category_bit(SongStyle::Jazz);
    order.levels = level_category_bit(1);
    CHECK(passes_facets(easy_jazz, order));
    CHECK_FALSE(passes_facets(hard_jazz, order));
    CHECK_FALSE(passes_facets(easy_baroque, order));
    CHECK_FALSE(passes_facets(unread, order));

    FacetValues offered;
    for (const BrowseSong& song : {easy_jazz, hard_jazz, easy_baroque, unread}) {
        offer_facets(song, category_filter(order), order.hands, offered);
    }
    CHECK(offered.categories.styles == category_bit(SongStyle::Jazz));
    CHECK(offered.categories.levels == (level_category_bit(1) | level_category_bit(4)));
    CHECK(offered.categories.eras == category_bit(SongEra::Modern));
    CHECK(offered.categories.lengths == category_bit(SongLength::Short));
    CHECK(offered.hands == 1u << static_cast<int>(BrowseHands::Both));

    BrowseOrder by_era;
    by_era.eras = category_bit(SongEra::Baroque);
    CHECK(passes_facets(easy_baroque, by_era));
    CHECK_FALSE(passes_facets(easy_jazz, by_era));
    BrowseOrder by_length;
    by_length.lengths = category_bit(SongLength::Long);
    CHECK_FALSE(passes_facets(easy_jazz, by_length));

    // A note with no hand is played by both, so the song is under Both alone.
    SongEntry unsplit;
    unsplit.unknown_notes = 8;
    BrowseSong no_hands;
    no_hands.left = unsplit.plays_left();
    no_hands.right = unsplit.plays_right();
    BrowseOrder by_hands;
    by_hands.hands = BrowseHands::Both;
    CHECK(passes_facets(no_hands, by_hands));
}

TEST_CASE("categories: a renamed composer drops the source's birth year") {
    CategoryFacts f;
    f.born_of = "A. Unlisted";
    f.composer_born = 1700;
    f.composer = f.born_of;
    CHECK(categories_of(f).era == SongEra::Baroque);
    f.composer = "My Teacher";
    CHECK(categories_of(f).era == SongEra::Unknown);
}
