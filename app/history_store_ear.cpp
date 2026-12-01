// SPDX-License-Identifier: GPL-3.0-or-later
// The Ear card's answers (migration 18): added on the frame thread, written and read on the history
// thread.
#include "history_store.hpp"

#include <utility>

namespace etude::app {

namespace {

constexpr std::string_view kInsertAnswer =
    "INSERT INTO ear_answers (profile_id, at_utc_ms, mode, correct, hinted) "
    "VALUES (?1, ?2, ?3, ?4, ?5) ON CONFLICT (profile_id, at_utc_ms) DO NOTHING";
constexpr std::string_view kSelectAnswers =
    "SELECT profile_id, at_utc_ms, mode, correct, hinted FROM ear_answers ORDER BY id";

} // namespace

bool HistoryStore::has_ear() const {
    constexpr std::int64_t kEarVersion = 18;
    return !migrations_.empty() && migrations_.back().version >= kEarVersion;
}

void HistoryStore::add_ear_answer(const EarAnswer& answer, std::int64_t profile_id) {
    const std::int64_t owner = profile_id > 0 ? profile_id : active_;
    if (loaded_ && !profiles_.contains(owner)) {
        return; // the profile was deleted: nobody's answer now
    }
    // Before the load there is only the active profile, as with runs.
    (owner == active_ || !loaded_ ? ear_ : other_ear_[owner]).add(answer);
    if (!loaded_) {
        early_ear_.push_back(answer);
    }
    {
        std::lock_guard lock(mutex_);
        if (!accepting_) {
            return;
        }
        Job job;
        job.profile_id = owner;
        job.ear = answer;
        queue_.push_back(std::move(job));
    }
    work_.notify_one();
}

// One statement, its own transaction. An answer the database has is left as it is.
int HistoryStore::write_ear(const Job& job, bool* written) {
    if (!has_ear()) {
        return SQLITE_OK;
    }
    if (!profile_known(job.profile_id)) {
        log("history: an Ear answer of profile " + std::to_string(job.profile_id) +
            ", which is gone; dropped");
        return SQLITE_OK;
    }
    sql::Statement insert;
    int rc = insert.prepare(db_.get(), kInsertAnswer);
    if (rc != SQLITE_OK) {
        return rc;
    }
    const EarAnswer& a = *job.ear;
    insert.bind(1, job.profile_id);
    insert.bind(2, a.at_utc_ms);
    insert.bind(3, static_cast<std::int64_t>(a.mode));
    insert.bind(4, std::int64_t{a.correct ? 1 : 0});
    insert.bind(5, std::int64_t{a.hinted ? 1 : 0});
    rc = insert.step();
    if (written != nullptr) {
        *written = rc == SQLITE_DONE && db_.changes() > 0;
    }
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}

int HistoryStore::for_each_ear_answer(
    const std::function<void(std::int64_t, const EarAnswer&)>& seen) {
    if (!has_ear()) {
        return SQLITE_OK;
    }
    sql::Statement select;
    int rc = select.prepare(db_.get(), kSelectAnswers);
    if (rc != SQLITE_OK) {
        return rc;
    }
    while ((rc = select.step()) == SQLITE_ROW) {
        const std::int64_t mode = select.column_int(2);
        if (mode < 0 || mode >= static_cast<std::int64_t>(kEarModeCount)) {
            continue;
        }
        EarAnswer a;
        a.at_utc_ms = select.column_int(1);
        a.mode = static_cast<LearnEarMode>(mode);
        a.correct = select.column_int(3) != 0;
        a.hinted = select.column_int(4) != 0;
        seen(stored_profile(select.column_int(0)), a);
    }
    return rc == SQLITE_DONE ? SQLITE_OK : rc;
}

int HistoryStore::read_ear_tallies(std::map<std::int64_t, EarTally>& out) {
    return for_each_ear_answer(
        [&](std::int64_t profile, const EarAnswer& a) { out[profile].add(a); });
}

HistoryStore::Attempt HistoryStore::load_ear(std::string& why) {
    thread_ear_.clear(); // an open tried again reads them again
    const int rc = read_ear_tallies(thread_ear_);
    return rc == SQLITE_OK ? Attempt::Ready : fail(rc, why);
}

} // namespace etude::app
