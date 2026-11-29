// SPDX-License-Identifier: GPL-3.0-or-later
// The birth years of common composers, for the era of a song whose source gives no dates.
#include "etude/song_categories.hpp"

#include "next_word.hpp"
#include "song_versions_internal.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace etude {

namespace {

struct Composer {
    std::string_view surname; // folded, its words space separated
    // The given names in order, spellings of one side by side: a name matches when its own are
    // some of these, in order, each in full or as its initial.
    std::string_view given;
    int born;
    bool alone; // the surname alone means this composer
    // Set by hand where the birth year files the music wrong; Unknown: by the year.
    SongEra era = SongEra::Unknown;
};

// Birth years checked against Wikidata's date of birth (P569) and the dates in Mutopia's piano
// listing. Where sources differ by a few years (Byrd, Scriabin, Turpin) the era is the same.
constexpr Composer kComposers[] = {
    {"abt", "franz", 1819, false},
    {"albeniz", "isaac manuel francisco", 1860, true},
    {"alkan", "charles valentin", 1813, true},
    {"arne", "thomas", 1710, false},
    {"bach", "johann sebastian", 1685, true},
    {"bach", "carl philipp emanuel", 1714, false},
    {"bach", "johann christian", 1735, false},
    {"bantock", "granville", 1868, false},
    {"barnard", "charlotte alington aka claribel", 1830, false},
    {"bartholomew", "ann mounsey", 1811, false},
    {"bartok", "bela", 1881, true},
    {"beach", "amy marcy", 1867, false, SongEra::Romantic}, // late-Romantic
    {"beethoven", "ludwig van", 1770, true},
    {"benda", "jiri antonin georg", 1722, false},
    {"berlioz", "hector", 1803, true},
    {"bizet", "georges", 1838, true},
    {"borodin", "alexander", 1833, true},
    {"boulanger", "lili", 1893, false},
    {"boulanger", "nadia", 1887, false},
    {"boulton", "harold", 1859, false},
    {"brahms", "johannes johann", 1833, true},
    {"bridge", "frank", 1879, false},
    {"britten", "benjamin", 1913, true},
    {"browne", "augusta", 1820, false},
    {"burgmuller", "johann friedrich franz", 1806, true},
    {"burleigh", "harry thacker", 1866, false},
    {"butterworth", "george", 1885, false},
    {"buxtehude", "dieterich dietrich", 1637, true},
    {"byrd", "william", 1540, false},
    {"chabrier", "emmanuel", 1841, true},
    {"chaminade", "cecile", 1857, true},
    {"chausson", "ernest", 1855, true},
    {"chopin", "fryderyk frederic frederick francois", 1810, true},
    {"clementi", "muzio", 1752, true},
    {"coleridge taylor", "samuel", 1875, true},
    {"copland", "aaron", 1900, true},
    {"corelli", "arcangelo", 1653, true},
    {"cornelius", "peter", 1824, false},
    {"couperin", "francois", 1668, true},
    {"cowen", "frederic hymen", 1852, false},
    {"czerny", "carl karl", 1791, true},
    {"davies", "walford", 1869, false},
    {"debussy", "achille claude", 1862, true},
    {"delius", "frederick", 1862, true},
    {"diabelli", "anton", 1781, true},
    {"dickson", "ellen", 1819, false},
    {"dowland", "john", 1563, true},
    {"duchambge", "pauline", 1778, false},
    {"dussek", "jan johann ladislav ludwig", 1760, true},
    {"dvorak", "antonin", 1841, true},
    {"einaudi", "ludovico", 1955, true},
    {"elgar", "edward", 1857, true},
    {"faisst", "clara mathilda", 1872, false},
    {"falla", "manuel de", 1876, true},
    {"faltis", "evelyn", 1887, false},
    {"faure", "gabriel", 1845, true},
    {"field", "john", 1782, false},
    {"foster", "stephen collins", 1826, false},
    {"franck", "cesar", 1822, false},
    {"franz", "robert", 1815, false},
    {"gabriel", "virginia", 1825, false},
    {"german", "edward", 1862, false},
    {"gershwin", "george", 1898, true},
    {"gibbons", "orlando", 1583, false},
    {"gluck", "christoph willibald", 1714, true},
    {"gonzaga", "chiquinha", 1847, false},
    {"gottschalk", "louis moreau", 1829, true},
    {"gounod", "charles", 1818, true},
    {"granados", "enrique", 1867, true, SongEra::Romantic}, // late-Romantic
    {"grandval", "clemence de", 1828, false},
    {"greger", "luise", 1862, false},
    {"grieg", "edvard edward", 1843, true},
    {"gurlitt", "cornelius", 1820, false},
    {"gurney", "ivor", 1890, false},
    {"haendel", "georg george friedrich frideric", 1685, true},
    {"handel", "georg george friedrich frideric", 1685, true},
    {"hardelot", "guy d", 1857, false},
    {"haydn", "franz joseph", 1732, true},
    {"heller", "stephen", 1813, false},
    {"hensel", "fanny", 1805, false},
    {"holmes", "augusta mary anne", 1847, false},
    {"holst", "gustav", 1874, true},
    {"horrocks", "amy elsie", 1867, false},
    {"hummel", "johann nepomuk", 1778, false},
    {"jacobs bond", "carrie", 1862, false},
    {"jaell", "marie", 1846, false},
    {"janacek", "leos", 1854, true},
    {"joplin", "scott", 1868, true},
    {"kabalevsky", "dmitry", 1904, true},
    {"khachaturian", "aram", 1903, true},
    {"kinkel", "johanna", 1810, false},
    {"kohler", "louis", 1820, false},
    {"kralik", "mathilde", 1857, false},
    {"kuhlau", "friedrich", 1786, true, SongEra::Classical}, // sonatinas
    {"lang", "josephine", 1815, false},
    {"le beau", "luise adolpha", 1850, false},
    {"lehmann", "liza", 1862, false},
    {"lehmann", "amelia", 1838, false},
    {"liszt", "franz ferenc", 1811, true},
    {"macdowell", "edward", 1860, true},
    {"mackenzie", "alexander", 1847, false},
    {"mahler", "gustav", 1860, true},
    {"martini", "giovanni battista", 1706, false},
    {"massenet", "jules", 1842, true},
    {"mayer", "emilie", 1812, false},
    {"medtner", "nikolai nicolas", 1880, true},
    {"mendelssohn", "felix", 1809, true},
    {"mendelssohn", "fanny", 1805, false},
    {"mendelssohn bartholdy", "felix", 1809, true},
    {"monteverdi", "claudio", 1567, true},
    {"moussorgsky", "modest", 1839, true},
    {"mozart", "wolfgang amadeus", 1756, true},
    {"mozart", "leopold", 1719, false},
    {"munktell", "helena", 1852, false},
    {"mussorgsky", "modest", 1839, true},
    {"netzel", "laura", 1839, false},
    {"offenbach", "jacques", 1819, true},
    {"pachelbel", "johann", 1653, true},
    {"paganini", "niccolo", 1782, true},
    {"palestrina", "giovanni pierluigi da", 1525, true},
    {"paradis", "maria theresia von", 1759, false},
    {"parratt", "walter", 1841, false},
    {"parry", "charles hubert", 1848, false},
    {"pergolesi", "giovanni battista", 1710, true},
    {"petzold", "christian", 1677, false},
    {"pleyel", "ignaz joseph", 1757, true},
    {"poldowski", "poldowski", 1879, true},
    {"poulenc", "francis", 1899, true},
    {"prokofiev", "sergei sergey", 1891, true},
    {"puccini", "giacomo", 1858, true},
    {"puget", "loisa", 1810, false},
    {"purcell", "henry", 1659, true},
    {"quilter", "roger", 1877, true},
    {"rachmaninoff", "sergei sergey serge", 1873, true, SongEra::Romantic}, // late-Romantic
    {"rachmaninov", "sergei sergey serge", 1873, true, SongEra::Romantic},  // late-Romantic
    {"rameau", "jean philippe", 1683, true},
    {"ravel", "maurice", 1875, true},
    {"reichardt", "louise", 1779, false},
    {"rimsky korsakov", "nikolai nikolay", 1844, true},
    {"rossini", "gioachino gioacchino", 1792, true},
    {"saint saens", "camille", 1835, true},
    {"satie", "erik", 1866, true},
    {"scarlatti", "domenico", 1685, true},
    {"scarlatti", "alessandro", 1660, false},
    {"schoenberg", "arnold", 1874, true},
    {"schroter", "corona", 1751, false},
    {"schubert", "franz peter", 1797, true},
    {"schumann", "robert", 1810, true},
    {"schumann", "clara", 1819, false},
    {"scriabin", "alexander aleksandr", 1872, true},
    {"shostakovich", "dmitri dmitry", 1906, true},
    {"sibelius", "jean", 1865, true},
    {"smetana", "bedrich", 1824, true},
    {"somervell", "arthur", 1863, false},
    {"sor", "fernando", 1778, true},
    {"sousa", "john philip", 1854, true},
    {"stanford", "charles villiers", 1852, false},
    {"strauss", "johann", 1825, false},
    {"strauss", "richard", 1864, false, SongEra::Romantic}, // late-Romantic
    {"stravinsky", "igor", 1882, true},
    {"streabbog", "louis", 1835, true},
    {"tchaikovsky", "pyotr peter piotr ilyich ilich", 1840, true},
    {"telemann", "georg philipp", 1681, true},
    {"tschaikowsky", "pyotr peter piotr ilyich ilich", 1840, true},
    {"turpin", "tom thomas", 1873, false},
    {"vaughan williams", "ralph", 1872, true},
    {"verdi", "giuseppe", 1813, true},
    {"viardot", "pauline", 1821, false},
    {"vivaldi", "antonio", 1678, true},
    {"wagner", "richard", 1813, true},
    {"wanhal", "johann baptist", 1739, true},
    {"warlock", "peter", 1894, true},
    {"weber", "carl maria von", 1786, false},
    {"webern", "anton", 1883, true},
    {"white", "maude valerie", 1855, false},
    {"wolf", "hugo", 1860, false},
    {"zumsteeg", "emilie", 1796, false},
};

// The name as the table is matched against: folded words, space separated, given names first,
// brackets and a leading "Sir" dropped.
std::string name_words(std::string_view composer) {
    std::string name;
    int depth = 0;
    for (const char c : composer) {
        if (c == '(' || c == '[') {
            ++depth;
        } else if (c == ')' || c == ']') {
            depth = std::max(0, depth - 1);
        } else if (depth == 0) {
            name += c;
        }
    }
    // A curly apostrophe parts words as the straight one does ("Guy d’Hardelot").
    for (std::size_t at = name.find("\xE2\x80\x99"); at != std::string::npos;
         at = name.find("\xE2\x80\x99", at)) {
        name.replace(at, 3, " ");
    }
    std::vector<std::string> words = composer_name_words(name);
    if (words.size() > 1 && words.front() == "sir") {
        words.erase(words.begin());
    }
    return join(words);
}

// Whether `name` (name_words) can mean `c`. Allocates nothing: it runs for every row of the table.
bool names(const Composer& c, std::string_view name) {
    if (!name.ends_with(c.surname)) {
        return false;
    }
    std::string_view before = name.substr(0, name.size() - c.surname.size()); // the given names
    if (before.empty()) {
        return c.alone;
    }
    if (before.back() != ' ') {
        return false;
    }
    before.remove_suffix(1);
    std::string_view given = c.given;
    while (!before.empty()) {
        const std::string_view word = next_word(before);
        while (true) {
            const std::string_view g = next_word(given);
            if (g.empty()) {
                return false;
            }
            if (g == word || (word.size() == 1 && g.front() == word.front())) {
                break;
            }
        }
    }
    return true;
}

// What the table says of a name: nothing when it names nobody in it, or may be composers of
// different eras ("J. Bach").
struct Found {
    int born = 0;
    SongEra era = SongEra::Unknown;
    bool by_hand = false;
};
Found find_composer(std::string_view composer) {
    const std::string name = name_words(composer);
    Found out;
    for (const Composer& c : kComposers) {
        if (!names(c, name)) {
            continue;
        }
        const bool by_hand = c.era != SongEra::Unknown;
        const SongEra era = by_hand ? c.era : era_of_born_year(c.born);
        if (out.born == 0) {
            out = {c.born, era, by_hand};
        } else if (out.era != era) {
            return {};
        }
    }
    return out;
}

} // namespace

int written_born_year(std::string_view composer) {
    for (std::size_t open = composer.find('('); open != std::string_view::npos;
         open = composer.find('(', open + 1)) {
        const std::string_view s = composer.substr(open + 1);
        if (s.size() < 5 || !all_digits(s.substr(0, 4))) {
            continue;
        }
        // A range: a hyphen or an en dash follows ("(1999)" is an edition's year, not a birth).
        const std::string_view rest = s.substr(4);
        if (rest.starts_with("-") || rest.starts_with("\xE2\x80\x93")) {
            return (s[0] - '0') * 1000 + (s[1] - '0') * 100 + (s[2] - '0') * 10 + (s[3] - '0');
        }
    }
    return 0;
}

int composer_born_year(std::string_view composer) {
    const int written = written_born_year(composer);
    return written > 0 ? written : find_composer(composer).born;
}

SongEra composer_era(std::string_view composer, int born) {
    const Found found = find_composer(composer);
    if (found.by_hand) {
        return found.era;
    }
    born = born > 0 ? born : written_born_year(composer);
    return born > 0 ? era_of_born_year(born) : found.era;
}

} // namespace etude
