// SPDX-License-Identifier: GPL-3.0-or-later
#include <doctest/doctest.h>

#include "etude/touch_gesture.hpp"

#include <vector>

namespace {

using namespace etude;

struct SwipeRig {
    GestureRecognizer rec;
    EdgeSwipeTracker tracker;
    EdgeSwipeArea area;

    SwipeRig() {
        GestureRecognizer::Config cfg;
        cfg.drag_threshold = kTouchSlopPt;
        cfg.long_press = false;
        rec.set_config(cfg);
        area.enabled = true;
        area.left = 0.0f;
        area.top = 50.0f;
        area.bottom = 0.0f;
        area.unit = 1.0f;
    }

    std::vector<EdgeSwipe> drain() {
        std::vector<EdgeSwipe> out;
        for (const GestureRecognizer::Event& e : rec.events()) {
            const EdgeSwipe s = tracker.on_event(e, area);
            if (s != EdgeSwipe::None) {
                out.push_back(s);
            }
        }
        rec.clear_events();
        return out;
    }

    bool has(const std::vector<EdgeSwipe>& v, EdgeSwipe want) {
        for (const EdgeSwipe s : v) {
            if (s == want) {
                return true;
            }
        }
        return false;
    }
};

} // namespace

TEST_CASE("EdgeSwipe: fires on a rightward swipe from the left edge and tracks offset") {
    SwipeRig rig;
    rig.rec.down(1, 5.0f, 200.0f, 0.0, false);
    CHECK(rig.drain().empty());
    CHECK_FALSE(rig.tracker.active());

    rig.rec.move(1, 30.0f, 202.0f, 0.05);
    auto ev = rig.drain();
    CHECK(rig.has(ev, EdgeSwipe::Claim));
    CHECK(rig.tracker.active());
    CHECK(rig.tracker.offset() == 0.0f);

    rig.rec.move(1, 90.0f, 204.0f, 0.10);
    ev = rig.drain();
    CHECK(rig.has(ev, EdgeSwipe::Move));
    CHECK(rig.tracker.offset() == doctest::Approx(60.0f));

    rig.rec.up(1, 110.0f, 204.0f, 0.14);
    ev = rig.drain();
    CHECK(rig.has(ev, EdgeSwipe::Fire));
    CHECK_FALSE(rig.tracker.active());
    CHECK(rig.tracker.offset() == 0.0f);
}

TEST_CASE("EdgeSwipe: rejects short, slow, vertical, out-of-zone, disabled and blocked touches") {
    struct Case {
        const char* name;
        bool enabled;
        bool blocked;
        float start_x;
        float start_y;
        float bottom;
        float dx;
        float dy;
        double duration_s;
        bool expect_claim;
        bool expect_fire;
    };
    const Case cases[] = {
        {"exactly at zone, travel and speed fires", true, false, kEdgeSwipeZonePt, 200.0f, 0.0f,
         kEdgeSwipeTravelPt, 0.0f, 0.20, true, true},
        {"just past zone does not start", true, false, kEdgeSwipeZonePt + 1.0f, 200.0f, 0.0f,
         120.0f, 0.0f, 0.20, false, false},
        {"short swipe cancels", true, false, 4.0f, 200.0f, 0.0f, kEdgeSwipeTravelPt - 1.0f, 0.0f,
         0.10, true, false},
        {"slow drag cancels", true, false, 4.0f, 200.0f, 0.0f, 120.0f, 0.0f, 2.0, true, false},
        {"vertical drag never claims", true, false, 4.0f, 200.0f, 0.0f, 10.0f, 120.0f, 0.15, false,
         false},
        {"steep diagonal never claims", true, false, 4.0f, 200.0f, 0.0f, 30.0f, 30.0f, 0.15, false,
         false},
        {"above top row never starts", true, false, 4.0f, 49.0f, 0.0f, 120.0f, 0.0f, 0.15, false,
         false},
        {"on screen keys below bottom never starts", true, false, 4.0f, 400.0f, 400.0f, 120.0f,
         0.0f, 0.15, false, false},
        {"disabled with no page open", false, false, 4.0f, 200.0f, 0.0f, 120.0f, 0.0f, 0.15, false,
         false},
        {"blocked on sideways control", true, true, 4.0f, 200.0f, 0.0f, 120.0f, 0.0f, 0.15, false,
         false},
    };
    for (const Case& c : cases) {
        CAPTURE(c.name);
        SwipeRig rig;
        rig.area.enabled = c.enabled;
        rig.area.blocked = c.blocked;
        rig.area.bottom = c.bottom;
        rig.rec.down(1, c.start_x, c.start_y, 0.0, false);
        rig.drain();
        constexpr int kSteps = 6;
        bool claimed = false;
        bool fired = false;
        bool cancelled = false;
        for (int i = 1; i <= kSteps; ++i) {
            const float f = static_cast<float>(i) / static_cast<float>(kSteps);
            rig.rec.move(1, c.start_x + c.dx * f, c.start_y + c.dy * f, c.duration_s * f);
            for (const EdgeSwipe s : rig.drain()) {
                claimed = claimed || s == EdgeSwipe::Claim;
                fired = fired || s == EdgeSwipe::Fire;
                cancelled = cancelled || s == EdgeSwipe::Cancel;
            }
        }
        rig.rec.up(1, c.start_x + c.dx, c.start_y + c.dy, c.duration_s);
        for (const EdgeSwipe s : rig.drain()) {
            fired = fired || s == EdgeSwipe::Fire;
            cancelled = cancelled || s == EdgeSwipe::Cancel;
        }
        CHECK(claimed == c.expect_claim);
        CHECK(fired == c.expect_fire);
        if (c.expect_claim && !c.expect_fire) {
            CHECK(cancelled);
        }
    }
}

TEST_CASE("EdgeSwipe: second finger cancels an active swipe without firing") {
    SwipeRig rig;
    rig.rec.down(1, 4.0f, 200.0f, 0.0, false);
    rig.drain();
    rig.rec.move(1, 100.0f, 200.0f, 0.08);
    auto ev = rig.drain();
    CHECK(rig.has(ev, EdgeSwipe::Claim));
    CHECK(rig.tracker.active());

    // A second finger lands after the first already passed the travel threshold.
    rig.rec.down(2, 300.0f, 200.0f, 0.10, true);
    ev = rig.drain();
    CHECK(rig.has(ev, EdgeSwipe::Cancel));
    CHECK_FALSE(rig.has(ev, EdgeSwipe::Fire));
    CHECK_FALSE(rig.tracker.active());
}

TEST_CASE("EdgeSwipe: lost lift does not block the next swipe") {
    SwipeRig rig;
    // First finger starts a swipe and never sends up().
    rig.rec.down(1, 4.0f, 200.0f, 0.0, false);
    rig.drain();
    rig.rec.move(1, 50.0f, 200.0f, 0.05);
    CHECK(rig.has(rig.drain(), EdgeSwipe::Claim));
    CHECK(rig.tracker.active());

    // Next lone touch arrives (other_fingers_down = false): drops the stale touch and fires
    // cleanly.
    rig.rec.down(2, 4.0f, 200.0f, 1.0, false);
    CHECK(rig.has(rig.drain(), EdgeSwipe::Cancel));
    CHECK_FALSE(rig.tracker.active());

    rig.rec.move(2, 40.0f, 200.0f, 1.05);
    CHECK(rig.has(rig.drain(), EdgeSwipe::Claim));
    rig.rec.up(2, 110.0f, 200.0f, 1.12);
    CHECK(rig.has(rig.drain(), EdgeSwipe::Fire));
}

TEST_CASE("EdgeSwipe: scales zone, travel and speed with unit") {
    SwipeRig rig;
    rig.area.unit = 1.5f;

    // Zone: past 1.0x zone but inside 1.5x zone claims and fires; past 1.5x zone never claims.
    const float mid_zone_x = kEdgeSwipeZonePt * 1.25f;
    rig.rec.down(1, mid_zone_x, 200.0f, 0.0, false);
    rig.drain();
    rig.rec.move(1, mid_zone_x + 40.0f, 200.0f, 0.05);
    CHECK(rig.has(rig.drain(), EdgeSwipe::Claim));
    rig.rec.move(1, mid_zone_x + kEdgeSwipeTravelPt * 1.1f, 200.0f, 0.10);
    rig.drain();
    rig.rec.up(1, mid_zone_x + kEdgeSwipeTravelPt * 1.6f, 200.0f, 0.15);
    CHECK(rig.has(rig.drain(), EdgeSwipe::Fire));

    const float past_zone_x = kEdgeSwipeZonePt * 1.5f + 1.0f;
    rig.rec.down(2, past_zone_x, 200.0f, 0.5, false);
    rig.drain();
    rig.rec.move(2, past_zone_x + 120.0f, 200.0f, 0.58);
    CHECK(rig.drain().empty());
    rig.rec.up(2, past_zone_x + 160.0f, 200.0f, 0.62);
    CHECK(rig.drain().empty());

    // Travel: unscaled travel (kEdgeSwipeTravelPt) is too short at unit 1.5 and cancels.
    rig.rec.down(3, 6.0f, 200.0f, 1.0, false);
    rig.drain();
    rig.rec.move(3, 6.0f + kEdgeSwipeTravelPt, 200.0f, 1.08);
    CHECK(rig.has(rig.drain(), EdgeSwipe::Claim));
    rig.rec.up(3, 6.0f + kEdgeSwipeTravelPt, 200.0f, 1.12);
    auto ev = rig.drain();
    CHECK(rig.has(ev, EdgeSwipe::Cancel));
    CHECK_FALSE(rig.has(ev, EdgeSwipe::Fire));

    // Speed: past 1.0x min speed (1.2x) but below 1.5x min speed cancels; above 1.5x fires.
    const float dist = kEdgeSwipeTravelPt * 1.6f;
    const double slow_dt = static_cast<double>(dist) / static_cast<double>(kEdgeSwipeMinSpeedPt * 1.2f);
    rig.rec.down(4, 6.0f, 200.0f, 2.0, false);
    rig.drain();
    for (int i = 1; i <= 6; ++i) {
        const float f = static_cast<float>(i) / 6.0f;
        rig.rec.move(4, 6.0f + dist * f, 200.0f, 2.0 + slow_dt * f);
        rig.drain();
    }
    rig.rec.up(4, 6.0f + dist, 200.0f, 2.0 + slow_dt);
    ev = rig.drain();
    CHECK(rig.has(ev, EdgeSwipe::Cancel));
    CHECK_FALSE(rig.has(ev, EdgeSwipe::Fire));
}
