// SPDX-License-Identifier: GPL-3.0-or-later
#include "library_catalogue.hpp"

#include <algorithm>

namespace etude::app {

void LibraryCatalogue::build_shelves() {
    shelves_.clear();
    shelf_order_.clear();
    const std::vector<std::uint32_t>& shown = browser_.order();
    shelf_order_.reserve(shown.size() + kShelfSongs * 8);
    if (searching_ || order_.group != BrowseGroup::None) {
        // One shelf per section, as the grid has them.
        shelf_order_.assign(shown.begin(), shown.end());
        for (std::uint32_t k = 0; k < browser_.sections().size(); ++k) {
            const BrowseSection& sec = browser_.sections()[k];
            shelves_.push_back(
                {LibraryShelf::Kind::Section, k, sec.begin, sec.end, sec.end - sec.begin});
        }
        return;
    }
    const auto add = [&](LibraryShelf::Kind kind, std::uint32_t key, auto&& in) {
        LibraryShelf shelf{kind, key, static_cast<std::uint32_t>(shelf_order_.size()), 0, 0};
        for (const std::uint32_t i : shown) {
            if (in(i)) {
                if (shelf.total < kShelfSongs) {
                    shelf_order_.push_back(i);
                }
                ++shelf.total;
            }
        }
        shelf.end = static_cast<std::uint32_t>(shelf_order_.size());
        if (shelf.total > 0) {
            shelves_.push_back(shelf);
        }
    };
    // Recent: the latest played first, whatever the sort.
    {
        shelf_scratch_.clear();
        for (const std::uint32_t i : shown) {
            if (songs_[i].recency >= 0) {
                shelf_scratch_.push_back(i);
            }
        }
        std::sort(shelf_scratch_.begin(), shelf_scratch_.end(),
                  [&](std::uint32_t a, std::uint32_t b) {
                      return songs_[a].recency > songs_[b].recency;
                  });
        LibraryShelf shelf{LibraryShelf::Kind::Recent, 0,
                           static_cast<std::uint32_t>(shelf_order_.size()), 0,
                           static_cast<std::uint32_t>(shelf_scratch_.size())};
        for (std::size_t k = 0; k < shelf_scratch_.size() && k < kShelfSongs; ++k) {
            shelf_order_.push_back(shelf_scratch_[k]);
        }
        shelf.end = static_cast<std::uint32_t>(shelf_order_.size());
        if (shelf.total > 0) {
            shelves_.push_back(shelf);
        }
    }
    add(LibraryShelf::Kind::Favourites, 0, [&](std::uint32_t i) { return songs_[i].piece_favourite; });
    add(LibraryShelf::Kind::InProgress, 0,
        [&](std::uint32_t i) { return progress_of(facts_[i]) == Progress::InProgress; });
    if (scope_.kind != LibraryScope::Kind::Inbox) {
        add(LibraryShelf::Kind::Inbox, 0, [&](std::uint32_t i) { return songs_[i].inbox; });
    }
    add_collection_shelves(shown);
    // The songs right here, in no collection inside: every song of a group or the Inbox.
    const bool by_folder =
        scope_.kind == LibraryScope::Kind::All || scope_.kind == LibraryScope::Kind::Folder;
    add(LibraryShelf::Kind::Here, 0,
        [&](std::uint32_t i) { return !by_folder || songs_[i].folder == scope_.path; });
    if (scope_.kind != LibraryScope::Kind::Group) {
        add_group_shelves(shown);
    }
}

// A shelf per collection, each song put in its own as the shown list is walked once: a walk per
// collection costs the songs times the folders.
void LibraryCatalogue::add_collection_shelves(const std::vector<std::uint32_t>& shown) {
    const std::size_t count = collections_.size();
    shelf_total_.assign(count, 0);
    for (const std::uint32_t i : shown) {
        if (song_collection_[i] != kNoCollection) {
            ++shelf_total_[song_collection_[i]];
        }
    }
    shelf_at_.resize(count);
    std::uint32_t at = static_cast<std::uint32_t>(shelf_order_.size());
    for (std::uint32_t c = 0; c < count; ++c) {
        const std::uint32_t kept = std::min(shelf_total_[c], kShelfSongs);
        shelf_at_[c] = at;
        if (shelf_total_[c] > 0) {
            shelves_.push_back(
                {LibraryShelf::Kind::Collection, c, at, at + kept, shelf_total_[c]});
        }
        at += kept;
    }
    shelf_order_.resize(at);
    shelf_total_.assign(count, 0); // now the songs written into each
    for (const std::uint32_t i : shown) {
        const std::uint32_t c = song_collection_[i];
        if (c != kNoCollection && shelf_total_[c] < kShelfSongs) {
            shelf_order_[shelf_at_[c] + shelf_total_[c]++] = i;
        }
    }
}

// A shelf per group of the player's, its songs in the shown order: each member's place in that list,
// sorted, so a group costs its own songs and not a walk of the whole list.
void LibraryCatalogue::add_group_shelves(const std::vector<std::uint32_t>& shown) {
    const std::vector<std::uint32_t>& offsets = view_groups_cards_ ? view_offsets_ : group_offsets_;
    const std::vector<std::uint32_t>& members = view_groups_cards_ ? view_songs_ : group_songs_;
    if (offsets.size() < 2) {
        return;
    }
    shelf_place_.assign(songs_.size(), kNoPlace);
    for (std::uint32_t k = 0; k < shown.size(); ++k) {
        shelf_place_[shown[k]] = k;
    }
    for (std::uint32_t g = 0; g + 1 < offsets.size(); ++g) {
        shelf_scratch_.clear();
        for (std::uint32_t m = offsets[g]; m < offsets[g + 1]; ++m) {
            if (shelf_place_[members[m]] != kNoPlace) {
                shelf_scratch_.push_back(shelf_place_[members[m]]);
            }
        }
        std::sort(shelf_scratch_.begin(), shelf_scratch_.end());
        shelf_scratch_.erase(std::unique(shelf_scratch_.begin(), shelf_scratch_.end()),
                             shelf_scratch_.end());
        if (shelf_scratch_.empty()) {
            continue;
        }
        LibraryShelf shelf{LibraryShelf::Kind::Group, g,
                           static_cast<std::uint32_t>(shelf_order_.size()), 0,
                           static_cast<std::uint32_t>(shelf_scratch_.size())};
        for (std::size_t k = 0; k < shelf_scratch_.size() && k < kShelfSongs; ++k) {
            shelf_order_.push_back(shown[shelf_scratch_[k]]);
        }
        shelf.end = static_cast<std::uint32_t>(shelf_order_.size());
        shelves_.push_back(shelf);
    }
}

std::string_view LibraryCatalogue::shelf_label(const LibraryShelf& shelf) const {
    switch (shelf.kind) {
    case LibraryShelf::Kind::Recent:
        return "Recent";
    case LibraryShelf::Kind::Favourites:
        return "Favourites";
    case LibraryShelf::Kind::InProgress:
        return "In progress";
    case LibraryShelf::Kind::Inbox:
        return "Inbox";
    case LibraryShelf::Kind::Collection:
        return shelf.key < collections_.size() ? std::string_view(collections_[shelf.key].name)
                                               : std::string_view();
    case LibraryShelf::Kind::Group:
        return shelf.key < group_names_.size() ? std::string_view(group_names_[shelf.key])
                                               : std::string_view();
    case LibraryShelf::Kind::Section:
        return shelf.key < browser_.sections().size()
                   ? section_label(browser_.sections()[shelf.key])
                   : std::string_view();
    case LibraryShelf::Kind::Here:
        switch (scope_.kind) {
        case LibraryScope::Kind::All:
            return "Songs";
        case LibraryScope::Kind::Folder: {
            const std::size_t slash = scope_.path.rfind('/');
            return slash == std::string::npos ? std::string_view(scope_.path)
                                              : std::string_view(scope_.path).substr(slash + 1);
        }
        case LibraryScope::Kind::Inbox:
            return "Inbox";
        case LibraryScope::Kind::Group:
            if (const std::optional<std::size_t> g = group_index(scope_.group)) {
                return group_names_[*g];
            }
            return {};
        }
        return {};
    }
    return {};
}

} // namespace etude::app
