// SPDX-License-Identifier: GPL-3.0-or-later
#include "library_view_compute.hpp"

#include "etude/library.hpp"

#include <algorithm>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace etude::app {

namespace {

constexpr std::uint32_t kNoPlace = ~std::uint32_t{0};

std::string_view key_title(const std::shared_ptr<const LibraryRankKey>& k) {
    return k ? std::string_view(k->title_key) : std::string_view{};
}
std::string_view key_relative(const std::shared_ptr<const LibraryRankKey>& k) {
    return k ? std::string_view(k->relative) : std::string_view{};
}
std::string_view key_composer(const std::shared_ptr<const LibraryRankKey>& k) {
    return k ? std::string_view(k->composer_key) : std::string_view{};
}
std::string_view key_composer_shown(const std::shared_ptr<const LibraryRankKey>& k) {
    return k ? std::string_view(k->composer) : std::string_view{};
}
std::string_view key_genre(const std::shared_ptr<const LibraryRankKey>& k) {
    return k ? std::string_view(k->genre_key) : std::string_view{};
}
std::string_view key_genre_shown(const std::shared_ptr<const LibraryRankKey>& k) {
    return k ? std::string_view(k->genre) : std::string_view{};
}
std::string_view key_folder(const std::shared_ptr<const LibraryRankKey>& k) {
    return k ? std::string_view(k->folder) : std::string_view{};
}

} // namespace

void compute_library_ranks(std::span<const std::shared_ptr<const LibraryRankKey>> keys,
                           std::vector<std::uint32_t>& name_rank,
                           std::vector<std::uint32_t>& composer_rank,
                           std::vector<std::uint32_t>& genre_rank,
                           std::vector<std::string>& composer_names,
                           std::vector<std::string>& genre_names) {
    const std::size_t n = keys.size();
    std::vector<std::uint32_t> by(n);
    std::iota(by.begin(), by.end(), 0u);
    std::sort(by.begin(), by.end(), [&](std::uint32_t a, std::uint32_t b) {
        const std::string_view ta = key_title(keys[a]);
        const std::string_view tb = key_title(keys[b]);
        const int order = ta.compare(tb);
        if (order != 0) {
            return order < 0;
        }
        const std::string_view ra = key_relative(keys[a]);
        const std::string_view rb = key_relative(keys[b]);
        if (ra != rb) {
            return ra < rb;
        }
        return a < b;
    });
    name_rank.resize(n);
    for (std::uint32_t r = 0; r < n; ++r) {
        name_rank[by[r]] = r;
    }
    // Composers and genres: one rank per distinct key, the name shown from its first song in name
    // order. Only the distinct keys are sorted.
    const auto rank_texts = [&](auto get_key, auto get_shown, std::vector<std::string>& names,
                                std::vector<std::uint32_t>& out_rank) {
        std::unordered_map<std::string_view, std::uint32_t> ids;
        std::vector<std::pair<std::string_view, std::uint32_t>> distinct; // key, its first song
        std::vector<std::uint32_t> id_of(n, kNoRank);
        for (const std::uint32_t i : by) {
            const std::string_view k = get_key(keys[i]);
            if (k.empty()) {
                continue;
            }
            const auto [it, added] =
                ids.try_emplace(k, static_cast<std::uint32_t>(distinct.size()));
            if (added) {
                distinct.emplace_back(k, i);
            }
            id_of[i] = it->second;
        }
        std::vector<std::uint32_t> sorted(distinct.size());
        std::iota(sorted.begin(), sorted.end(), 0u);
        std::sort(sorted.begin(), sorted.end(), [&](std::uint32_t a, std::uint32_t b) {
            return distinct[a].first < distinct[b].first;
        });
        std::vector<std::uint32_t> rank_of(distinct.size());
        names.clear();
        names.reserve(sorted.size());
        for (std::uint32_t r = 0; r < sorted.size(); ++r) {
            rank_of[sorted[r]] = r;
            names.emplace_back(get_shown(keys[distinct[sorted[r]].second]));
        }
        out_rank.resize(n);
        for (std::uint32_t i = 0; i < n; ++i) {
            out_rank[i] = id_of[i] == kNoRank ? kNoRank : rank_of[id_of[i]];
        }
    };
    rank_texts(key_composer, key_composer_shown, composer_names, composer_rank);
    rank_texts(key_genre, key_genre_shown, genre_names, genre_rank);
}

void compute_library_collections(std::span<const std::shared_ptr<const LibraryRankKey>> keys,
                                 std::string_view parent, std::vector<Collection>& collections,
                                 std::vector<std::uint32_t>& song_collection) {
    collections.clear();
    std::unordered_map<std::string_view, std::uint32_t> by_name;
    for (const std::shared_ptr<const LibraryRankKey>& k : keys) {
        const std::string_view f = key_folder(k);
        if (!in_collection(f, parent) || f.size() == parent.size()) {
            continue;
        }
        const std::string_view rest = f.substr(parent.empty() ? 0 : parent.size() + 1);
        const std::string_view name = rest.substr(0, rest.find('/'));
        if (name.empty()) {
            continue;
        }
        const auto [it, added] =
            by_name.try_emplace(name, static_cast<std::uint32_t>(collections.size()));
        if (added) {
            Collection c;
            c.name.assign(name);
            c.path = parent.empty() ? c.name : std::string(parent) + "/" + c.name;
            collections.push_back(std::move(c));
        }
        ++collections[it->second].songs;
    }
    std::sort(collections.begin(), collections.end(), [](const Collection& a, const Collection& b) {
        const std::string fa = fold_for_search(a.name);
        const std::string fb = fold_for_search(b.name);
        return fa != fb ? fa < fb : a.name < b.name;
    });
    by_name.clear();
    for (std::uint32_t c = 0; c < collections.size(); ++c) {
        by_name.emplace(collections[c].name, c);
    }
    song_collection.assign(keys.size(), kNoLibraryCollection);
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const std::string_view folder = key_folder(keys[i]);
        if (!in_collection(folder, parent) || folder.size() == parent.size()) {
            continue;
        }
        const std::string_view rest = folder.substr(parent.empty() ? 0 : parent.size() + 1);
        if (const auto it = by_name.find(rest.substr(0, rest.find('/'))); it != by_name.end()) {
            song_collection[i] = it->second;
        }
    }
}

void compute_alpha_from_slots(std::span<const std::uint32_t> order,
                              std::span<const std::uint8_t> slots, AlphaIndex& out) {
    out.fill(-1);
    for (std::size_t k = 0; k < order.size(); ++k) {
        const std::uint32_t song = order[k];
        if (song >= slots.size()) {
            continue;
        }
        const std::size_t slot = slots[song];
        if (slot < out.size() && out[slot] < 0) {
            out[slot] = static_cast<std::int32_t>(k);
        }
    }
}

void compute_library_shelves(std::span<const std::uint32_t> shown,
                             std::span<const BrowseSection> sections,
                             std::span<const BrowseSong> facts,
                             std::span<const std::uint8_t> inbox,
                             std::span<const std::uint8_t> in_here,
                             std::span<const std::uint32_t> song_collection,
                             std::size_t collection_count,
                             std::span<const std::uint32_t> group_offsets,
                             std::span<const std::uint32_t> group_songs, const BrowseOrder& order,
                             const LibraryScope& scope, bool searching,
                             std::vector<LibraryShelf>& shelves,
                             std::vector<std::uint32_t>& shelf_order, ShelfScratch& scratch) {
    shelves.clear();
    shelf_order.clear();
    shelf_order.reserve(shown.size() + kLibraryShelfSongs * 8);
    if (searching || order.group != BrowseGroup::None) {
        shelf_order.assign(shown.begin(), shown.end());
        for (std::uint32_t k = 0; k < sections.size(); ++k) {
            const BrowseSection& sec = sections[k];
            shelves.push_back(
                {LibraryShelf::Kind::Section, k, sec.begin, sec.end, sec.end - sec.begin});
        }
        return;
    }
    const auto add = [&](LibraryShelf::Kind kind, std::uint32_t key, auto&& in) {
        LibraryShelf shelf{kind, key, static_cast<std::uint32_t>(shelf_order.size()), 0, 0};
        for (const std::uint32_t i : shown) {
            if (in(i)) {
                if (shelf.total < kLibraryShelfSongs) {
                    shelf_order.push_back(i);
                }
                ++shelf.total;
            }
        }
        shelf.end = static_cast<std::uint32_t>(shelf_order.size());
        if (shelf.total > 0) {
            shelves.push_back(shelf);
        }
    };
    // Recent: the latest played first, whatever the sort.
    {
        scratch.scratch.clear();
        for (const std::uint32_t i : shown) {
            if (facts[i].recency >= 0) {
                scratch.scratch.push_back(i);
            }
        }
        std::sort(scratch.scratch.begin(), scratch.scratch.end(),
                  [&](std::uint32_t a, std::uint32_t b) {
                      return facts[a].recency > facts[b].recency;
                  });
        LibraryShelf shelf{LibraryShelf::Kind::Recent, 0,
                           static_cast<std::uint32_t>(shelf_order.size()), 0,
                           static_cast<std::uint32_t>(scratch.scratch.size())};
        for (std::size_t k = 0; k < scratch.scratch.size() && k < kLibraryShelfSongs; ++k) {
            shelf_order.push_back(scratch.scratch[k]);
        }
        shelf.end = static_cast<std::uint32_t>(shelf_order.size());
        if (shelf.total > 0) {
            shelves.push_back(shelf);
        }
    }
    add(LibraryShelf::Kind::Favourites, 0, [&](std::uint32_t i) { return facts[i].favourite; });
    add(LibraryShelf::Kind::InProgress, 0,
        [&](std::uint32_t i) { return progress_of(facts[i]) == Progress::InProgress; });
    if (scope.kind != LibraryScope::Kind::Inbox) {
        add(LibraryShelf::Kind::Inbox, 0, [&](std::uint32_t i) { return inbox[i] != 0; });
    }
    // Collection shelves in one pass over the shown list.
    {
        scratch.total.assign(collection_count, 0);
        for (const std::uint32_t i : shown) {
            if (i < song_collection.size() && song_collection[i] != kNoLibraryCollection) {
                ++scratch.total[song_collection[i]];
            }
        }
        scratch.at.resize(collection_count);
        std::uint32_t at = static_cast<std::uint32_t>(shelf_order.size());
        for (std::uint32_t c = 0; c < collection_count; ++c) {
            const std::uint32_t kept = std::min(scratch.total[c], kLibraryShelfSongs);
            scratch.at[c] = at;
            if (scratch.total[c] > 0) {
                shelves.push_back(
                    {LibraryShelf::Kind::Collection, c, at, at + kept, scratch.total[c]});
            }
            at += kept;
        }
        shelf_order.resize(at);
        scratch.total.assign(collection_count, 0);
        for (const std::uint32_t i : shown) {
            const std::uint32_t c =
                i < song_collection.size() ? song_collection[i] : kNoLibraryCollection;
            if (c != kNoLibraryCollection && scratch.total[c] < kLibraryShelfSongs) {
                shelf_order[scratch.at[c] + scratch.total[c]++] = i;
            }
        }
    }
    add(LibraryShelf::Kind::Here, 0, [&](std::uint32_t i) { return in_here[i] != 0; });
    // Group shelves: each member's place in the shown list, sorted.
    if (scope.kind != LibraryScope::Kind::Group && group_offsets.size() >= 2) {
        scratch.place.assign(facts.size(), kNoPlace);
        for (std::uint32_t k = 0; k < shown.size(); ++k) {
            scratch.place[shown[k]] = k;
        }
        for (std::uint32_t g = 0; g + 1 < group_offsets.size(); ++g) {
            scratch.scratch.clear();
            for (std::uint32_t m = group_offsets[g]; m < group_offsets[g + 1]; ++m) {
                if (scratch.place[group_songs[m]] != kNoPlace) {
                    scratch.scratch.push_back(scratch.place[group_songs[m]]);
                }
            }
            std::sort(scratch.scratch.begin(), scratch.scratch.end());
            scratch.scratch.erase(std::unique(scratch.scratch.begin(), scratch.scratch.end()),
                                  scratch.scratch.end());
            if (scratch.scratch.empty()) {
                continue;
            }
            LibraryShelf shelf{LibraryShelf::Kind::Group, g,
                               static_cast<std::uint32_t>(shelf_order.size()), 0,
                               static_cast<std::uint32_t>(scratch.scratch.size())};
            for (std::size_t k = 0; k < scratch.scratch.size() && k < kLibraryShelfSongs; ++k) {
                shelf_order.push_back(shown[scratch.scratch[k]]);
            }
            shelf.end = static_cast<std::uint32_t>(shelf_order.size());
            shelves.push_back(shelf);
        }
    }
}

LibraryViewResult compute_library_view(LibraryViewJob job) {
    LibraryViewResult out;
    out.songs_version = job.songs_version;
    out.serial = job.serial;
    out.rank_serial = job.rank_serial;
    out.collections_serial = job.collections_serial;
    if (job.need_rank) {
        compute_library_ranks(job.rank_keys, out.name_rank, out.composer_rank, out.genre_rank,
                              out.composer_names, out.genre_names);
        for (std::size_t i = 0; i < job.facts.size() && i < out.name_rank.size(); ++i) {
            job.facts[i].name_rank = out.name_rank[i];
            job.facts[i].composer_rank = out.composer_rank[i];
            job.facts[i].genre_rank = out.genre_rank[i];
        }
        out.ranked = true;
    }
    if (job.need_collections) {
        const std::string_view parent = job.scope.kind == LibraryScope::Kind::Folder
                                            ? std::string_view(job.scope.path)
                                            : std::string_view();
        compute_library_collections(job.rank_keys, parent, out.collections, out.song_collection);
        out.has_collections = true;
    }
    LibraryBrowser browser;
    browser.browse(job.facts, job.order, job.today, job.include,
                   LibraryBrowser::GroupLists{job.group_offsets, job.group_songs});
    out.order = browser.order();
    out.sections = browser.sections();
    out.has_alpha = view_has_alpha(job.order, false, out.order.size());
    if (out.has_alpha) {
        compute_alpha_from_slots(out.order, job.alpha_slots, out.alpha);
    }
    const std::span<const std::uint32_t> song_col =
        out.has_collections ? std::span<const std::uint32_t>(out.song_collection)
                            : std::span<const std::uint32_t>(job.song_collection);
    const std::size_t col_count =
        out.has_collections ? out.collections.size() : job.collection_count;
    ShelfScratch scratch;
    compute_library_shelves(out.order, out.sections, job.facts, job.inbox, job.in_here, song_col,
                            col_count, job.group_offsets, job.group_songs, job.order, job.scope,
                            false, out.shelves, out.shelf_order, scratch);
    out.group = job.order.group;
    out.scope = std::move(job.scope);
    out.group_ids = std::move(job.group_ids);
    out.group_names = std::move(job.group_names);
    return out;
}

} // namespace etude::app
