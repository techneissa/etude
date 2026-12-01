// SPDX-License-Identifier: GPL-3.0-or-later
// Follow Mode's tempo: the song eases down while the player is late, comes back as they catch up,
// and waits only when they have stopped playing. Pure: times come from the caller's clock, and the
// song is graded as in Flow Mode, each note against the moment the eased clock reached it.
#pragma once

#include "etude/evaluator.hpp"
#include "etude/midi_event.hpp"
#include "etude/run_record.hpp"
#include "etude/transport.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace etude {

// The slowest the song gets, in percent of the set speed.
inline constexpr int kFollowMinPercent = 75;
// This late is still on time: the tempo is not eased.
inline constexpr double kFollowGraceS = 0.10;
// This late, or later, eases all the way.
inline constexpr double kFollowFullLateS = 0.50;
// How fast the tempo moves, in percent of the set speed per second: down in half a second at the
// quickest, back up in two and a half.
inline constexpr double kFollowEasePerS = 50.0;
inline constexpr double kFollowRecoverPerS = 10.0;
// With no note waiting to be played (a rest), the lateness of the last one fades by this many
// seconds each second, so the tempo comes back without a key press.
inline constexpr double kFollowFadePerS = 0.2;
// A note due and nothing played for this long: the song waits. A note unplayed this long is a miss
// and no longer makes the player late.
inline constexpr double kFollowSilenceS = 2.0;
// A key pressed this long before its note reaches the hit line plays that note.
inline constexpr double kFollowEarlyS = 0.30;

// The percent the tempo moves toward for a player `late_s` late.
double follow_target_percent(double late_s);
// `percent` moved toward that target over `dt_s`.
double follow_step_percent(double percent, double late_s, double dt_s);

// What the caller does to the Transport after update(): set_follow_percent(percent), then
// hold() when `wait`, release() when `release`.
struct FollowDirective {
    int percent = 100;
    bool wait = false;
    bool release = false;
    // With `wait` or `release`: presses stamped in [from_ns, to_ns) are the player starting the
    // song again, never wrong notes (FlowEvaluator::excuse_presses).
    std::int64_t excuse_from_ns = 0;
    std::int64_t excuse_to_ns = 0;
};

// Adds up how slow a run's clock went, from the Transport's Moves.
class FollowPace {
  public:
    void apply(const TransportOp& op);
    // What the run keeps; all zero when the clock never moved. `set_percent` is the run's speed,
    // the slowest one when the tempo never eased.
    RunFollow result(int set_percent) const;

  private:
    double played_s_ = 0.0; // song seconds
    double eased_s_ = 0.0;  // of them under the set speed
    int slowest_percent_ = 0;
};

// Watches the notes reach the hit line and the keys that play them, and works out the tempo. Feed
// it what the evaluators get: the Transport's ops, then the player's events; then update(). Nothing
// allocates.
class FollowTempo {
  public:
    FollowTempo() { reset(); }

    // The player's measured lag (FlowOptions::latency_ms), taken off each press.
    void set_latency_ms(double latency_ms);
    // Forgets the player and the tempo. A wait in progress ends, and update() releases the clock
    // once it plays (a release while paused would tell the evaluators it runs).
    void reset();

    // `targets` says which notes a Move reached: the practised notes of the evaluator that grades.
    // When it drops its unplayed notes (FlowEvaluator::drops), so does this.
    void apply(const TransportOp& op, const FlowEvaluator& targets);
    void apply(const MidiEvent& ev);
    // A sound that could not be told apart (the microphone): the player is playing.
    void apply_unsure(std::int64_t ns);
    FollowDirective update(std::int64_t now_ns, const FlowEvaluator& targets);

    bool waiting() const { return waiting_; }

  private:
    static constexpr std::size_t kDue = 32;
    static constexpr std::size_t kPresses = 64;
    static constexpr std::int64_t kNone = std::numeric_limits<std::int64_t>::min();

    struct Due { // a note past the hit line that nothing has played
        double start_s = 0.0;
        std::int64_t arrival_ns = 0;
        int key = 0;
    };
    struct Press {
        std::int64_t ns = 0;
        int key = -1; // -1: an unsure sound
    };

    void arrive(double start_s, int key, std::int64_t arrival_ns);
    void press(const Press& p);
    void forget_notes();
    void forget_due(); // the notes only: a wait in progress goes on
    void sync(const FlowEvaluator& targets);
    void drop_due(std::size_t index);
    void drop_older(double start_s);
    void queue(const Press& p);

    std::array<Due, kDue> due_{}; // oldest first
    std::size_t due_count_ = 0;
    std::array<Press, kPresses> presses_{}; // not yet taken by update()
    std::size_t press_count_ = 0;
    std::array<std::int64_t, 128> early_{}; // per key, a press no note has taken yet
    std::int64_t latency_ns_ = 0;
    std::uint64_t seen_drops_ = 0;       // targets.drops() as last seen
    std::int64_t unanswered_ns_ = kNone; // the first note due since the player last played
    std::int64_t last_update_ns_ = kNone;
    std::int64_t waiting_since_ns_ = 0;
    double late_s_ = 0.0; // how late the latest note played was
    double percent_ = 100.0;
    bool playing_ = false;
    bool waiting_ = false;
    bool holding_ = false; // the clock was told to hold and not yet to release
};

} // namespace etude
