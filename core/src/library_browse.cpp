// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/library_browse.hpp"

#include "etude/library.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace etude {

BrowseOrder with_sort(BrowseOrder order, BrowseSort sort) {
    if (order.sort == sort) {
        order.reversed = !order.reversed;
    } else {
        order.sort = sort;
        order.reversed = false;
    }
    return order;
}

std::string composer_sort_key(std::string_view composer) {
    std::string folded = fold_for_search(composer);
    if (const std::size_t open = folded.find('('); open != std::string::npos) {
        folded.resize(open);
    }
    std::vector<std::string_view> words;
    std::string_view rest = folded;
    while (!rest.empty()) {
        const std::size_t start = rest.find_first_not_of(" ,.");
        if (start == std::string_view::npos) {
            break;
        }
        rest.remove_prefix(start);
        const std::size_t end = std::min(rest.find_first_of(" ,"), rest.size());
        words.push_back(rest.substr(0, end));
        rest.remove_prefix(end);
    }
    const auto suffix = [](std::string_view w) {
        return w == "jr" || w == "jr." || w == "sr" || w == "sr." || w == "i" || w == "ii" ||
               w == "iii" || w == "iv";
    };
    while (words.size() > 1 && suffix(words.back())) {
        words.pop_back();
    }
    std::string key = words.empty() ? std::string() : std::string(words.back());
    for (const std::string_view w : words) {
        key += ' ';
        key += w;
    }
    return key;
}

Progress progress_of(const BrowseSong& song) {
    if (song.recency < 0 && song.best_permille < 0) {
        return Progress::NotStarted;
    }
    if (song.best_permille >= kMasteredPermille) {
        return Progress::Mastered;
    }
    return Progress::InProgress;
}

bool passes_filter(const BrowseSong& song, BrowseFilter filter, std::int32_t today) {
    switch (filter) {
    case BrowseFilter::All:
        return true;
    case BrowseFilter::Favourites:
        return song.favourite;
    case BrowseFilter::Recent:
        return song.recency >= 0 && today - song.last_day < kRecentDays && song.last_day <= today;
    case BrowseFilter::InProgress:
        return progress_of(song) == Progress::InProgress;
    }
    return true;
}

int facet_count(const BrowseOrder& order) {
    return ((order.styles & kStyleBits) != 0 ? 1 : 0) + ((order.eras & kEraBits) != 0 ? 1 : 0) +
           ((order.levels & kLevelBits) != 0 ? 1 : 0) +
           ((order.lengths & kLengthBits) != 0 ? 1 : 0) + (order.hands != BrowseHands::Any ? 1 : 0);
}

void clear_facets(BrowseOrder& order) {
    order.styles = order.eras = order.lengths = 0;
    order.levels = kAllLevels;
    order.hands = BrowseHands::Any;
}

CategoryFilter category_filter(const BrowseOrder& order) {
    CategoryFilter f;
    f.styles = static_cast<std::uint16_t>(order.styles & kStyleBits);
    f.eras = static_cast<std::uint8_t>(order.eras & kEraBits);
    f.levels = static_cast<std::uint8_t>(order.levels & kLevelBits);
    f.lengths = static_cast<std::uint8_t>(order.lengths & kLengthBits);
    return f;
}

namespace {

// The song's categories with the level the library shows.
SongCategories filtered_categories(const BrowseSong& song) {
    SongCategories c = song.categories;
    c.level = song.difficulty <= 5 ? song.difficulty : 0;
    return c;
}

bool passes_hands(const BrowseSong& song, BrowseHands hands) {
    switch (hands) {
    case BrowseHands::Any:
        return true;
    case BrowseHands::Both:
        return song.left && song.right;
    case BrowseHands::RightOnly:
        return song.right && !song.left;
    case BrowseHands::LeftOnly:
        return song.left && !song.right;
    }
    return true;
}

} // namespace

bool passes_facets(const BrowseSong& song, const BrowseOrder& order) {
    return passes_hands(song, order.hands) &&
           passes(filtered_categories(song), category_filter(order));
}

void offer_facets(const BrowseSong& song, const CategoryFilter& chosen, BrowseHands hands,
                  FacetValues& offered) {
    const SongCategories categories = filtered_categories(song);
    if (passes_hands(song, hands)) {
        offer_categories(categories, chosen, offered.categories);
    }
    if (passes(categories, chosen)) {
        for (const BrowseHands h :
             {BrowseHands::Both, BrowseHands::RightOnly, BrowseHands::LeftOnly}) {
            if (passes_hands(song, h)) {
                offered.hands |= static_cast<std::uint8_t>(1u << static_cast<int>(h));
            }
        }
    }
}

namespace {

// The group a song is in, as the section's key and its place among the groups.
struct GroupOf {
    std::uint32_t key = 0;
    std::uint64_t place = 0;
};

GroupOf group_of(const BrowseSong& s, BrowseGroup group) {
    switch (group) {
    case BrowseGroup::None:
        return {};
    case BrowseGroup::Composer:
        return {s.composer_rank, s.composer_rank};
    case BrowseGroup::Genre:
        return {s.genre_rank, s.genre_rank};
    case BrowseGroup::Difficulty:
        // Easy to hard, then the songs not read yet.
        return {s.difficulty, s.difficulty == 0 ? 6u : s.difficulty};
    case BrowseGroup::Progress:
        return {static_cast<std::uint32_t>(progress_of(s)),
                static_cast<std::uint64_t>(progress_of(s))};
    case BrowseGroup::MyGroups:
        return {}; // sectioned by browse() from the group lists
    }
    return {};
}

// The sort's value of a song, bigger later in the natural direction, and whether it has one.
struct SortValue {
    bool missing = false;
    double v = 0.0;
};

SortValue sort_value(const BrowseSong& s, BrowseSort sort) {
    switch (sort) {
    case BrowseSort::Name:
        return {false, static_cast<double>(s.name_rank)};
    case BrowseSort::Composer:
        return {s.composer_rank == kNoRank, static_cast<double>(s.composer_rank)};
    case BrowseSort::Difficulty:
        return {s.difficulty == 0, static_cast<double>(s.difficulty)};
    case BrowseSort::Progress:
        return {s.best_permille < 0, -static_cast<double>(s.best_permille)}; // best first
    case BrowseSort::Length:
        return {!(s.duration_s > 0.0), s.duration_s};
    case BrowseSort::Recent:
        return {s.recency < 0, -static_cast<double>(s.recency)}; // latest first
    case BrowseSort::Added:
        return {s.added_s <= 0, -static_cast<double>(s.added_s)}; // newest first
    }
    return {};
}

} // namespace

void LibraryBrowser::browse(std::span<const BrowseSong> songs, const BrowseOrder& order,
                            std::int32_t today, std::span<const std::uint8_t> include,
                            GroupLists groups) {
    order_.clear();
    sections_.clear();
    order_.reserve(songs.size());
    sections_.reserve(songs.size() + 1);
    const bool mine = order.group == BrowseGroup::MyGroups;
    const BrowseGroup by = mine ? BrowseGroup::None : order.group;
    for (std::size_t i = 0; i < songs.size(); ++i) {
        if (!include.empty() && (i >= include.size() || include[i] == 0)) {
            continue;
        }
        if (passes_filter(songs[i], order.filter, today) && passes_facets(songs[i], order)) {
            order_.push_back(static_cast<std::uint32_t>(i));
        }
    }
    std::sort(order_.begin(), order_.end(), [&](std::uint32_t a, std::uint32_t b) {
        const BrowseSong& x = songs[a];
        const BrowseSong& y = songs[b];
        const GroupOf gx = group_of(x, by);
        const GroupOf gy = group_of(y, by);
        if (gx.place != gy.place) {
            return gx.place < gy.place;
        }
        const SortValue vx = sort_value(x, order.sort);
        const SortValue vy = sort_value(y, order.sort);
        if (vx.missing != vy.missing) {
            return vy.missing;
        }
        if (!vx.missing && vx.v != vy.v) {
            return order.reversed ? vx.v > vy.v : vx.v < vy.v;
        }
        if (x.name_rank != y.name_rank) {
            // A name sort turned round keeps its own direction for the ties it has none of.
            const bool down = order.reversed && order.sort == BrowseSort::Name;
            return down ? x.name_rank > y.name_rank : x.name_rank < y.name_rank;
        }
        return a < b;
    });
    if (mine) {
        // Each group's songs in the order just made, then the songs in no group.
        constexpr std::uint32_t kOut = std::numeric_limits<std::uint32_t>::max();
        place_.assign(songs.size(), kOut);
        grouped_.assign(songs.size(), 0);
        sorted_.assign(order_.begin(), order_.end());
        for (std::uint32_t k = 0; k < sorted_.size(); ++k) {
            place_[sorted_[k]] = k;
        }
        order_.clear();
        const std::size_t n = groups.offsets.empty() ? 0 : groups.offsets.size() - 1;
        for (std::size_t g = 0; g < n; ++g) {
            const auto begin = static_cast<std::uint32_t>(order_.size());
            for (std::uint32_t m = groups.offsets[g]; m < groups.offsets[g + 1]; ++m) {
                const std::uint32_t song = groups.songs[m];
                if (song < songs.size()) {
                    grouped_[song] = 1;
                    if (place_[song] != kOut) {
                        order_.push_back(song);
                    }
                }
            }
            std::sort(order_.begin() + begin, order_.end(),
                      [&](std::uint32_t a, std::uint32_t b) { return place_[a] < place_[b]; });
            order_.erase(std::unique(order_.begin() + begin, order_.end()), order_.end());
            const auto end = static_cast<std::uint32_t>(order_.size());
            if (end > begin) {
                sections_.push_back({static_cast<std::uint32_t>(g), begin, end});
            }
        }
        const auto begin = static_cast<std::uint32_t>(order_.size());
        for (const std::uint32_t song : sorted_) {
            if (grouped_[song] == 0) {
                order_.push_back(song);
            }
        }
        if (order_.size() > begin) {
            sections_.push_back({kNoRank, begin, static_cast<std::uint32_t>(order_.size())});
        }
        return;
    }
    for (std::uint32_t k = 0; k < order_.size(); ++k) {
        const std::uint32_t key = group_of(songs[order_[k]], order.group).key;
        if (sections_.empty() || sections_.back().key != key) {
            sections_.push_back({key, k, k + 1});
        } else {
            sections_.back().end = k + 1;
        }
    }
}

void LibraryBrowser::ranked(std::span<const SearchHit> hits) {
    order_.clear();
    sections_.clear();
    order_.reserve(hits.size());
    for (const SearchHit& h : hits) {
        order_.push_back(h.song);
    }
    if (!order_.empty()) {
        sections_.push_back({0, 0, static_cast<std::uint32_t>(order_.size())});
    }
}

void LibraryBrowser::remap_indices(std::span<const std::uint32_t> to, std::uint32_t absent) {
    std::vector<BrowseSection> next;
    next.reserve(sections_.size());
    std::uint32_t write = 0;
    for (const BrowseSection& sec : sections_) {
        const std::uint32_t begin = write;
        for (std::uint32_t k = sec.begin; k < sec.end && k < order_.size(); ++k) {
            const std::uint32_t old = order_[k];
            if (old < to.size() && to[old] != absent) {
                order_[write++] = to[old];
            }
        }
        if (write > begin) {
            next.push_back({sec.key, begin, write});
        }
    }
    order_.resize(write);
    sections_ = std::move(next);
}

// ---- The grid

float GridColumns::x(int column) const { return x0 + static_cast<float>(column) * (card_w + gap); }

GridColumns grid_columns(float width, float min_card_w, float gap, float pad) {
    GridColumns g;
    g.gap = gap;
    const float inner = std::max(0.0f, width - 2.0f * pad);
    g.x0 = pad;
    if (!(min_card_w > 0.0f) || !(inner > 0.0f)) {
        g.columns = 1;
        g.card_w = inner;
        return g;
    }
    g.columns = std::max(1, static_cast<int>(std::floor((inner + gap) / (min_card_w + gap))));
    g.card_w = (inner - gap * static_cast<float>(g.columns - 1)) / static_cast<float>(g.columns);
    return g;
}

void GridRows::build(std::span<const BrowseSection> sections, int columns, float card_h, float gap,
                     float header_h, bool headers, std::span<const float> extra) {
    sections_.clear();
    rows_.clear();
    columns_ = std::max(1, columns);
    card_h_ = card_h;
    header_h_ = headers ? header_h : 0.0f;
    const auto cols = static_cast<std::uint32_t>(columns_);
    float y = 0.0f;
    for (std::size_t i = 0; i < sections.size(); ++i) {
        const BrowseSection& s = sections[i];
        Section out;
        if (i > 0) {
            y += gap;
        }
        out.begin = s.begin;
        out.end = s.end;
        out.first_row = rows_.size();
        y += header_h_;
        for (std::uint32_t k = s.begin; k < s.end; k += cols) {
            Row row{k > s.begin ? y + gap : y, card_h, k, std::min(s.end, k + cols)};
            float most = 0.0f;
            for (std::uint32_t c = row.begin; c < row.end && c < extra.size(); ++c) {
                most = std::max(most, extra[c]);
            }
            row.height += most;
            y = row.top + row.height;
            rows_.push_back(row);
        }
        sections_.push_back(out);
    }
    height_ = y;
}

void GridRows::set_extra(std::size_t first, std::span<const float> extra) {
    float shift = 0.0f;
    for (std::size_t r = first; r < rows_.size(); ++r) {
        rows_[r].top += shift;
        if (r - first < extra.size()) {
            const float height = card_h_ + extra[r - first];
            shift += height - rows_[r].height;
            rows_[r].height = height;
        } else if (shift == 0.0f) {
            return;
        }
    }
    height_ += shift;
}

std::size_t GridRows::row_at(float y) const {
    return static_cast<std::size_t>(
        std::partition_point(rows_.begin(), rows_.end(),
                             [&](const Row& r) { return r.top + r.height <= y; }) -
        rows_.begin());
}

std::size_t GridRows::section_of(std::uint32_t k) const {
    const auto it = std::upper_bound(sections_.begin(), sections_.end(), k,
                                     [](std::uint32_t v, const Section& s) { return v < s.begin; });
    return it == sections_.begin() ? 0 : static_cast<std::size_t>(it - sections_.begin() - 1);
}

GridRows::Place GridRows::place(std::uint32_t k) const {
    if (sections_.empty()) {
        return {};
    }
    const Section& s = sections_[section_of(k)];
    const std::uint32_t i = k - std::min(k, s.begin);
    const auto cols = static_cast<std::uint32_t>(columns_);
    const std::size_t row = s.first_row + i / cols;
    if (row >= rows_.size()) {
        return {};
    }
    return {rows_[row].top, static_cast<int>(i % cols), rows_[row].height};
}

float GridRows::section_top(std::size_t s) const {
    // Its header stands right over its first row.
    return s < sections_.size() && sections_[s].first_row < rows_.size()
               ? rows_[sections_[s].first_row].top - header_h_
               : height_;
}

GridRows::Range GridRows::visible(float top, float bottom) const {
    if (bottom <= top) {
        return {};
    }
    // The first row that ends below `top`, and the first that starts at `bottom` or later.
    const auto first = std::partition_point(rows_.begin(), rows_.end(),
                                            [&](const Row& r) { return r.top + r.height <= top; });
    const auto last =
        std::partition_point(first, rows_.end(), [&](const Row& r) { return r.top < bottom; });
    if (first == last) {
        return {};
    }
    return {first->begin, std::prev(last)->end};
}

GridRows::Sticky GridRows::sticky(float scroll) const {
    Sticky out;
    if (header_h_ <= 0.0f || sections_.empty() || scroll <= section_top(0)) {
        return out;
    }
    std::size_t s = 0;
    while (s + 1 < sections_.size() && section_top(s + 1) <= scroll) {
        ++s;
    }
    if (section_top(s) >= scroll) {
        return out; // its header is in its own place
    }
    out.section = static_cast<int>(s);
    out.y = scroll;
    if (s + 1 < sections_.size()) {
        out.y = std::min(out.y, section_top(s + 1) - header_h_);
    }
    return out;
}

} // namespace etude
