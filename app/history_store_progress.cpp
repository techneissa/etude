// SPDX-License-Identifier: GPL-3.0-or-later
// The Progress page's request to the history thread, and the thread's answer.
#include "history_store_internal.hpp"

#include "etude/session_state.hpp"

#include <algorithm>

namespace etude::app {

std::uint64_t HistoryStore::request_progress(ProgressRequest request) {
    Job job;
    job.extra = Job::Extra::ReadProgress;
    job.profile_id = request.profile_id > 0 ? request.profile_id : active_;
    job.progress = std::move(request);
    for (const Profile& p : profiles_.all()) {
        const auto text = profile_settings_.find(p.id);
        const int goal = text == profile_settings_.end() ? -1 : goal_minutes_of_settings(text->second);
        job.progress.people.push_back({p.id, p.created_utc_s, goal >= 0 ? goal : AppSettings{}.daily_goal_minutes});
    }
    std::lock_guard lock(mutex_);
    if (!accepting_) {
        return 0;
    }
    job.serial = ++read_serial_;
    queue_.push_back(std::move(job));
    work_.notify_one();
    return read_serial_;
}

std::vector<ProgressAnswer> HistoryStore::take_progress() {
    std::lock_guard lock(mutex_);
    return std::exchange(progress_answers_, {});
}

std::vector<NewMedalsAnswer> HistoryStore::take_new_medals() {
    std::lock_guard lock(mutex_);
    return std::exchange(new_medals_, {});
}

// History thread: the medals one profile earned since a moment, from its own runs and Ear answers,
// with the daily goal as it is now (the saved settings may hold an older one).
int HistoryStore::run_new_medals_job(const Job& job) {
    const std::int64_t asked = stored_profile(job.profile_id);
    std::vector<ProfiledRun> stored;
    if (const int rc = read_all_runs(stored); rc != SQLITE_OK) {
        return rc;
    }
    std::vector<RunRecord> runs;
    for (ProfiledRun& one : stored) {
        if (stored_profile(one.profile_id) == asked) {
            runs.push_back(std::move(one.run));
        }
    }
    std::vector<EarAnswer> answers;
    if (const int rc = for_each_ear_answer([&](std::int64_t profile, const EarAnswer& a) {
            if (profile == asked) {
                answers.push_back(a);
            }
        });
        rc != SQLITE_OK) {
        return rc;
    }
    std::int64_t created = 0;
    for (const ProgressRequest::Person& person : job.progress.people) {
        if (person.id == asked) {
            created = person.created_utc_s;
        }
    }
    const MedalContext context{job.progress.today,        job.progress.goal_minutes, created,
                               job.progress.utc_offset_s, job.progress.pieces.get(), EarTally{}};
    NewMedalsAnswer answer{job.profile_id, medals_earned_since(std::move(runs), answers, context,
                                                               job.progress.new_since_ms)};
    std::lock_guard lock(mutex_);
    new_medals_.push_back(std::move(answer));
    return SQLITE_OK;
}

// History thread. Every profile's runs are read from the open database in their own statements (no
// transaction held), grouped by profile in the order the profiles were made, and handed to core.
// A failed read is held or retried like any read job: the answer comes when it succeeds, or empty
// when the store ends first.
int HistoryStore::run_progress_job(const Job& job) {
    if (job.progress.new_since_ms != 0) {
        return run_new_medals_job(job);
    }
    std::vector<ProfiledRun> stored;
    if (const int rc = read_all_runs(stored); rc != SQLITE_OK) {
        return rc;
    }
    const std::int64_t asked = stored_profile(job.profile_id);
    std::map<std::int64_t, EarTally> ear;
    std::vector<EarAnswer> answers; // `asked`'s own, for the recent medals
    if (const int rc = for_each_ear_answer([&](std::int64_t profile, const EarAnswer& a) {
            ear[profile].add(a);
            if (job.progress.recent && profile == asked) {
                answers.push_back(a);
            }
        });
        rc != SQLITE_OK) {
        return rc;
    }
    std::vector<std::int64_t> ids = thread_profile_ids_;
    if (std::find(ids.begin(), ids.end(), kDefaultProfileId) == ids.end()) {
        ids.push_back(kDefaultProfileId);
    }
    std::sort(ids.begin(), ids.end(), [](std::int64_t a, std::int64_t b) { // default first
        return std::pair(a != kDefaultProfileId, a) < std::pair(b != kDefaultProfileId, b);
    });
    std::vector<std::vector<RunRecord>> runs(ids.size());
    for (ProfiledRun& one : stored) {
        // A run of a profile the table lacks is the default profile's, as everywhere else.
        const auto it = std::find(ids.begin(), ids.end(), one.profile_id);
        const std::size_t at = it == ids.end() ? 0 : static_cast<std::size_t>(it - ids.begin());
        runs[at].push_back(std::move(one.run));
    }
    std::vector<ProfileRuns> household;
    household.reserve(ids.size());
    for (std::size_t i = 0; i < ids.size(); ++i) {
        ProfileRuns one{ids[i], runs[i]};
        one.ear = ear[ids[i]];
        for (const ProgressRequest::Person& person : job.progress.people) {
            if (person.id == ids[i]) {
                one.created_utc_s = person.created_utc_s;
                one.goal_minutes = person.goal_minutes;
            }
        }
        household.push_back(one);
    }
    ProgressView built =
        build_progress_view(household, asked, job.progress.today, job.progress.goal_minutes,
                            MedalOptions{job.progress.utc_offset_s, job.progress.pieces.get()});
    if (job.progress.recent) {
        built.recent_medals.emplace(); // asked for: there, even when empty
        for (const ProfileRuns& one : household) {
            if (one.profile_id == asked) {
                built.recent_medals = recent_medals(one.runs, answers,
                                                    {job.progress.today, job.progress.goal_minutes,
                                                     one.created_utc_s, job.progress.utc_offset_s,
                                                     job.progress.pieces.get(), EarTally{}});
            }
        }
    }
    auto view = std::make_shared<const ProgressView>(std::move(built));
    std::lock_guard lock(mutex_);
    progress_answers_.push_back({job.serial, std::move(view)});
    return SQLITE_OK;
}

} // namespace etude::app
