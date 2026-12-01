// SPDX-License-Identifier: GPL-3.0-or-later
#include "library_catalogue.hpp"

namespace etude::app {

void LibraryCatalogue::build_shelves() {
    const std::vector<std::uint32_t>& offsets = view_groups_cards_ ? view_offsets_ : group_offsets_;
    const std::vector<std::uint32_t>& members = view_groups_cards_ ? view_songs_ : group_songs_;
    compute_library_shelves(browser_.order(), browser_.sections(), facts_, inbox_flags_,
                            in_here_flags_, song_collection_, collections_.size(),
                            inbox_folder_of(collections_), offsets, members, order_, scope_,
                            searching_, shelves_, shelf_order_, shelf_scratch_);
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
        return shelf.key < shown_group_names_.size()
                   ? std::string_view(shown_group_names_[shelf.key])
                   : std::string_view();
    case LibraryShelf::Kind::Section:
        return shelf.key < browser_.sections().size()
                   ? section_label(browser_.sections()[shelf.key])
                   : std::string_view();
    case LibraryShelf::Kind::Here:
        switch (shown_scope_.kind) {
        case LibraryScope::Kind::All:
            return "Songs";
        case LibraryScope::Kind::Folder: {
            const std::size_t slash = shown_scope_.path.rfind('/');
            return slash == std::string_view::npos
                       ? std::string_view(shown_scope_.path)
                       : std::string_view(shown_scope_.path).substr(slash + 1);
        }
        case LibraryScope::Kind::Inbox:
            return "Inbox";
        case LibraryScope::Kind::Group:
            for (std::size_t g = 0; g < shown_group_ids_.size() && g < shown_group_names_.size();
                 ++g) {
                if (shown_group_ids_[g] == shown_scope_.group) {
                    return shown_group_names_[g];
                }
            }
            return {};
        }
        return {};
    }
    return {};
}

} // namespace etude::app
