// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/follow_tempo.hpp"

#include "evaluator_internal.hpp"

#include <algorithm>
#include <cmath>

namespace etude {

namespace {

constexpr std::int64_t seconds_ns(double s) { return static_cast<std::int64_t>(s * 1e9); }
// A frame longer than this moves the tempo no further than one of this length.
constexpr double kMaxStepS = 0.1;

} // namespace

double follow_target_percent(double late_s) {
    const double f =
        std::clamp((late_s - kFollowGraceS) / (kFollowFullLateS - kFollowGraceS), 0.0, 1.0);
    return 100.0 - f * (100 - kFollowMinPercent);
}

double follow_step_percent(double percent, double late_s, double dt_s) {
    const double target = follow_target_percent(late_s);
    return percent > target ? std::max(target, percent - kFollowEasePerS * dt_s)
                            : std::min(target, percent + kFollowRecoverPerS * dt_s);
}

void FollowPace::apply(const TransportOp& op) {
    if (op.kind != TransportOp::Kind::Move || op.to_s <= op.from_s) {
        return;
    }
    const double span = op.to_s - op.from_s;
    played_s_ += span;
    if (op.eased) {
        eased_s_ += span;
        slowest_percent_ =
            slowest_percent_ > 0 ? std::min(slowest_percent_, op.speed_percent) : op.speed_percent;
    }
}

RunFollow FollowPace::result(int set_percent) const {
    if (played_s_ <= 0.0) {
        return {};
    }
    if (eased_s_ <= 0.0) {
        return {set_percent, 0};
    }
    // A short slow stretch never reads as none, nor an almost whole one as all.
    const int share = static_cast<int>(std::lround(100.0 * eased_s_ / played_s_));
    return {slowest_percent_, std::clamp(share, 1, eased_s_ < played_s_ ? 99 : 100)};
}

void FollowTempo::set_latency_ms(double latency_ms) {
    latency_ns_ = eval_detail::to_ns(eval_detail::sane(latency_ms, -1000.0, 1000.0, 0.0));
}

void FollowTempo::forget_due() {
    due_count_ = 0;
    early_.fill(kNone);
    unanswered_ns_ = kNone;
}

void FollowTempo::forget_notes() {
    forget_due();
    press_count_ = 0;
    waiting_ = false;
}

void FollowTempo::sync(const FlowEvaluator& targets) {
    if (targets.drops() != seen_drops_) {
        seen_drops_ = targets.drops();
        forget_due();
    }
}

void FollowTempo::reset() {
    forget_notes();
    late_s_ = 0.0;
    percent_ = 100.0;
    playing_ = false;
    last_update_ns_ = kNone;
}

void FollowTempo::apply(const TransportOp& op, const FlowEvaluator& targets) {
    using Kind = TransportOp::Kind;
    sync(targets); // before this Move's notes arrive
    switch (op.kind) {
    case Kind::Play:
        reset();
        playing_ = true;
        break;
    case Kind::Pause:
    case Kind::End:
        reset();
        break;
    case Kind::Seek: {
        const bool playing = playing_;
        reset();
        playing_ = playing;
        break;
    }
    case Kind::Wrap: // the song jumps back: the tempo stays as it was
        forget_notes();
        break;
    case Kind::Move: {
        const double span = op.to_s - op.from_s;
        if (span <= 0.0) {
            break;
        }
        const double wall = static_cast<double>(op.end_ns - op.at_ns);
        targets.for_each_target(op.from_s, op.to_s, [&](double start_s, int key) {
            arrive(start_s, key, op.at_ns + std::llround((start_s - op.from_s) / span * wall));
        });
        break;
    }
    case Kind::Hold:
    case Kind::Release:
    case Kind::Click:
        break;
    }
}

void FollowTempo::queue(const Press& p) {
    if (press_count_ < kPresses) {
        presses_[press_count_++] = p;
    }
}

void FollowTempo::apply(const MidiEvent& ev) {
    if (!ev.synthetic && ev.type == MidiEventType::NoteOn && ev.data2 > 0 && ev.data1 < 128) {
        queue({ev.time_ns - latency_ns_, ev.data1});
    }
}

void FollowTempo::apply_unsure(std::int64_t ns) { queue({ns - latency_ns_, -1}); }

void FollowTempo::drop_due(std::size_t index) {
    std::copy(due_.begin() + static_cast<std::ptrdiff_t>(index) + 1,
              due_.begin() + static_cast<std::ptrdiff_t>(due_count_),
              due_.begin() + static_cast<std::ptrdiff_t>(index));
    --due_count_;
}

// A later note was played, so the ones before it were skipped, not late. Notes of its chord stay.
void FollowTempo::drop_older(double start_s) {
    while (due_count_ > 0 && due_[0].start_s < start_s - kChordSeconds) {
        drop_due(0);
    }
}

void FollowTempo::arrive(double start_s, int key, std::int64_t arrival_ns) {
    std::int64_t& early = early_[static_cast<std::size_t>(key & 127)];
    if (early != kNone && arrival_ns - early <= seconds_ns(kFollowEarlyS)) {
        early = kNone;
        late_s_ = 0.0;
        drop_older(start_s);
        return;
    }
    if (due_count_ == kDue) {
        drop_due(0);
    }
    due_[due_count_++] = {start_s, arrival_ns, key};
    if (unanswered_ns_ == kNone) {
        unanswered_ns_ = arrival_ns;
    }
}

void FollowTempo::press(const Press& p) {
    if (unanswered_ns_ != kNone && unanswered_ns_ <= p.ns + seconds_ns(kFollowEarlyS)) {
        unanswered_ns_ = kNone;
    }
    if (p.key < 0) {
        return;
    }
    for (std::size_t i = 0; i < due_count_; ++i) {
        const Due d = due_[i];
        if (d.key == p.key && d.arrival_ns <= p.ns + seconds_ns(kFollowEarlyS)) {
            late_s_ = std::max(0.0, static_cast<double>(p.ns - d.arrival_ns) * 1e-9);
            drop_due(i);
            drop_older(d.start_s);
            return;
        }
    }
    early_[static_cast<std::size_t>(p.key)] = p.ns;
}

FollowDirective FollowTempo::update(std::int64_t now_ns, const FlowEvaluator& targets) {
    sync(targets);
    FollowDirective out;
    const double dt =
        last_update_ns_ == kNone
            ? 0.0
            : std::clamp(static_cast<double>(now_ns - last_update_ns_) * 1e-9, 0.0, kMaxStepS);
    last_update_ns_ = now_ns;
    if (waiting_ && press_count_ > 0) {
        // Any key starts the song again. What went by before the wait is written off.
        out.excuse_from_ns = waiting_since_ns_;
        out.excuse_to_ns = presses_[press_count_ - 1].ns + seconds_ns(kChordSeconds);
        forget_notes();
        late_s_ = 0.0;
    }
    for (std::size_t i = 0; i < press_count_; ++i) {
        press(presses_[i]);
    }
    press_count_ = 0;
    if (playing_ && !waiting_) {
        while (due_count_ > 0 && now_ns - due_[0].arrival_ns >= seconds_ns(kFollowSilenceS)) {
            drop_due(0);
        }
        if (due_count_ == 0) {
            late_s_ = std::max(0.0, late_s_ - kFollowFadePerS * dt);
        }
        double late = late_s_;
        if (due_count_ > 0) {
            late = std::max(late, static_cast<double>(now_ns - due_[0].arrival_ns) * 1e-9);
        }
        percent_ = follow_step_percent(percent_, late, dt);
        if (unanswered_ns_ != kNone && now_ns - unanswered_ns_ >= seconds_ns(kFollowSilenceS)) {
            waiting_ = true;
            holding_ = true;
            waiting_since_ns_ = now_ns - latency_ns_;
            percent_ = kFollowMinPercent;
            out.wait = true;
            out.excuse_from_ns = waiting_since_ns_;
            out.excuse_to_ns = std::numeric_limits<std::int64_t>::max();
        }
    }
    if (holding_ && !waiting_ && playing_) {
        out.release = true;
        holding_ = false;
    }
    out.percent = static_cast<int>(std::lround(percent_));
    return out;
}

} // namespace etude
