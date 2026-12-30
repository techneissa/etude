// SPDX-License-Identifier: GPL-3.0-or-later
#include "library_catalogue.hpp"

#include <algorithm>
#include <utility>

namespace etude::app {

namespace {

constexpr std::string_view kLevelLabels[] = {"Not read yet",
                                             "Level 1 \xC2\xB7 Easy",
                                             "Level 2 \xC2\xB7 Simple",
                                             "Level 3 \xC2\xB7 Medium",
                                             "Level 4 \xC2\xB7 Hard",
                                             "Level 5 \xC2\xB7 Expert"};

} // namespace

std::shared_ptr<const LibraryViewData> LibraryCatalogue::make_view_data(std::int32_t today) const {
    auto d = std::make_shared<LibraryViewData>();
    collect_rank_keys(d->keys);
    d->facts = facts_;
    d->base = base_;
    d->include = include_;
    d->recency = recency_;
    d->favourite = favourite_;
    d->failed = failed_;
    d->alpha_slots = alpha_slots_;
    d->inbox = inbox_flags_;
    d->in_here = in_here_flags_;
    d->song_collection = song_collection_;
    d->collection_count = collections_.size();
    if (view_groups_cards_) {
        d->piece = ver_group_;
        d->card = ver_card_;
        d->group_offsets = view_offsets_;
        d->group_songs = view_songs_;
    } else {
        d->group_offsets = group_offsets_;
        d->group_songs = group_songs_;
    }
    d->group_ids = group_ids_;
    d->group_names = group_names_;
    d->order = order_;
    d->today = today;
    d->scope = scope_;
    return d;
}

void LibraryCatalogue::submit_view_job(std::int32_t today, double now_s, bool need_rank,
                                       bool filling) {
    // The songs' data is made again only when it changed: a new search text goes to the worker
    // with the data it already has. While songs keep arriving, they are taken in now and then.
    const bool remake = view_data_ == nullptr || view_data_built_for_ != view_data_serial_ ||
                        view_data_->today != today || need_rank || edited_ ||
                        ((submitted_songs_serial_ != songs_dirty_serial_ || collections_dirty_) &&
                         (!filling || now_s - browsed_at_s_ >= kRankEveryS));
    LibraryViewJob job;
    job.serial = ++view_request_serial_;
    job.rank_serial = rank_serial_;
    job.collections_serial = collections_serial_;
    if (remake) {
        prepare_browse(today);
        view_data_ = make_view_data(today);
        view_data_built_for_ = view_data_serial_;
        submitted_songs_serial_ = songs_dirty_serial_;
        job.need_rank = need_rank;
        job.need_collections = collections_dirty_;
        edited_ = false;
        browsed_at_s_ = now_s;
        if (need_rank) {
            ranked_at_s_ = now_s;
        }
    }
    job.data = view_data_;
    job.query = query_;
    if (view_dirty_) {
        view_floor_serial_ = job.serial;
        view_pending_ = true;
    }
    view_in_flight_ = true;
    view_dirty_ = false;
    user_view_dirty_ = false;
    view_worker_->request(std::move(job));
}

bool LibraryCatalogue::take_view_result() {
    if (view_worker_ == nullptr) {
        return false;
    }
    std::unique_ptr<LibraryViewResult> res = view_worker_->take();
    if (!res) {
        return false;
    }
    if (res->serial == view_request_serial_) {
        view_in_flight_ = false;
        view_pending_ = false;
    }
    // Older than the last change of the view, of the search text or of the list of songs (which
    // moves the indices): dropped.
    if (res->serial < view_floor_serial_) {
        if (!view_in_flight_ && !view_dirty_) {
            mark_songs_dirty();
        }
        return false;
    }
    if (res->updated != nullptr && res->from == view_data_) {
        view_data_ = std::move(res->updated);
    }
    browser_.adopt(std::move(res->order), std::move(res->sections));
    searching_ = res->searching;
    shown_query_ = std::move(res->query);
    near_ = std::move(res->near);
    offered_ = res->offered;
    shelves_ = std::move(res->shelves);
    shelf_order_ = std::move(res->shelf_order);
    shown_group_ = res->group;
    shown_scope_ = std::move(res->scope);
    shown_group_ids_ = std::move(res->group_ids);
    shown_group_names_ = std::move(res->group_names);
    has_alpha_ = res->has_alpha;
    alpha_ = res->alpha;
    if (res->ranked) {
        for (std::size_t i = 0; i < facts_.size() && i < res->name_rank.size(); ++i) {
            facts_[i].name_rank = res->name_rank[i];
            facts_[i].composer_rank = res->composer_rank[i];
            facts_[i].genre_rank = res->genre_rank[i];
        }
        composer_names_ = std::move(res->composer_names);
        genre_names_ = std::move(res->genre_names);
        if (res->rank_serial == rank_serial_) {
            ranks_dirty_ = false;
        }
    }
    if (res->has_collections) {
        root_collections_ = std::move(res->root_collections);
        collections_ = std::move(res->collections);
        song_collection_ = std::move(res->song_collection);
        if (res->collections_serial == collections_serial_) {
            collections_dirty_ = false;
        }
    }
    if (res->serial == view_request_serial_ && submitted_songs_serial_ == songs_dirty_serial_) {
        songs_dirty_ = false;
    }
    ++view_version_;
    return true;
}

bool LibraryCatalogue::update_view(std::int32_t today, double now_s) {
    const bool updated = take_view_result();
    // While the player is viewing a populated list, background scan/download arrivals do not
    // reorder it; explicit player actions (user_view_dirty_) still apply immediately.
    if (order_frozen_ && !user_view_dirty_ && !browser_.order().empty()) {
        return updated;
    }
    // While songs keep arriving (still being read, or read and not built here yet) the names are
    // put in order and the list made again now and then, not on every one.
    const bool filling = (pending_ > 0 || !caught_up()) && !edited_;
    if (view_worker_ != nullptr && size() > 0) {
        const bool retyped = view_data_ != nullptr && view_data_built_for_ == view_data_serial_;
        const bool need_rank = ranks_dirty_ && (!filling || (view_dirty_ && !retyped) ||
                                                now_s - ranked_at_s_ >= kRankEveryS);
        const bool background = songs_dirty_ && !view_dirty_ && !need_rank;
        const bool due = view_dirty_ || need_rank ||
                         (background && (!filling || now_s - browsed_at_s_ >= kRankEveryS));
        if (!due || (view_in_flight_ && !view_dirty_ && !edited_)) {
            return updated;
        }
        submit_view_job(today, now_s, need_rank, filling);
        return updated;
    }
    if (view_worker_ != nullptr) {
        view_floor_serial_ = ++view_request_serial_;
        view_in_flight_ = false;
        view_pending_ = false;
        view_data_ = nullptr;
    }
    if (ranks_dirty_ && (!filling || view_dirty_ || now_s - ranked_at_s_ >= kRankEveryS)) {
        rank();
        ranks_dirty_ = false;
        ranked_at_s_ = now_s;
        mark_songs_dirty();
    }
    const bool background = songs_dirty_ && !view_dirty_;
    if (!view_dirty_ && !songs_dirty_) {
        return updated;
    }
    if (background && filling && now_s - browsed_at_s_ < kRankEveryS) {
        return updated;
    }
    browse(today);
    browsed_at_s_ = now_s;
    edited_ = false;
    view_dirty_ = false;
    user_view_dirty_ = false;
    songs_dirty_ = false;
    ++view_version_;
    return true;
}

std::string_view LibraryCatalogue::section_label(const BrowseSection& section) const {
    if (searching_) {
        return {};
    }
    switch (shown_group_) {
    case BrowseGroup::None:
        return {};
    case BrowseGroup::Composer:
        return section.key < composer_names_.size() ? std::string_view(composer_names_[section.key])
                                                    : std::string_view("Unknown composer");
    case BrowseGroup::Genre:
        return section.key < genre_names_.size() ? std::string_view(genre_names_[section.key])
                                                 : std::string_view("Other");
    case BrowseGroup::Difficulty:
        return kLevelLabels[std::min<std::size_t>(section.key, 5)];
    case BrowseGroup::MyGroups:
        return section.key < shown_group_names_.size()
                   ? std::string_view(shown_group_names_[section.key])
                   : std::string_view("My songs");
    case BrowseGroup::Progress:
        switch (static_cast<Progress>(section.key)) {
        case Progress::NotStarted:
            return "Not started";
        case Progress::InProgress:
            return "In progress";
        case Progress::Mastered:
            return "Mastered";
        }
        break;
    }
    return {};
}

} // namespace etude::app
