// SPDX-License-Identifier: GPL-3.0-or-later
// How a newly earned medal appears, with no ImGui in it: a short fade with a slight scale, then a
// shine that passes over the metal. Every tier is the same calm moment; a higher one has a
// stronger, slower shine, and from Platinum on a second, fainter pass.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace etude::app::ui {

inline constexpr float kCelebrationAppear = 0.3f; // the fade and scale
inline constexpr float kCelebrationFromScale = 0.94f;
inline constexpr float kCelebrationMaxStep = 0.05f; // a frame after a wait must not skip the fade
// The most one frame counts towards closing: an idle screen draws a few a second, a stalled one
// none.
inline constexpr double kCelebrationMaxWait = 0.5;
inline constexpr float kSecondShineAfter = 0.8f; // of the first pass
inline constexpr float kSecondShineStrength = 0.6f;

struct CelebrationShine {
    float seconds = 0.0f;  // one pass
    float strength = 0.0f; // its brightest
    int passes = 1;
};

inline CelebrationShine celebration_shine(int tier) {
    constexpr std::array<CelebrationShine, 8> kShine{{{0.70f, 0.22f, 1},   // Wood
                                                      {0.75f, 0.26f, 1},   // Iron
                                                      {0.80f, 0.30f, 1},   // Bronze
                                                      {0.85f, 0.36f, 1},   // Silver
                                                      {0.95f, 0.44f, 1},   // Gold
                                                      {0.95f, 0.46f, 2},   // Platinum
                                                      {1.05f, 0.52f, 2},   // Diamond
                                                      {1.15f, 0.60f, 2}}}; // Obsidian
    return kShine[static_cast<std::size_t>(std::clamp(tier, 1, 8) - 1)];
}

// How long a tier's moment lasts; after it the medal stands still.
inline float celebration_seconds(int tier) {
    const CelebrationShine s = celebration_shine(tier);
    return kCelebrationAppear +
           s.seconds * (1.0f + kSecondShineAfter * static_cast<float>(s.passes - 1));
}

struct CelebrationPose {
    float fade = 1.0f;  // the medal, the card and the dim behind
    float scale = 1.0f; // the medal, about its disc
    // Each pass 0..1 while it runs, else -1.
    std::array<float, 2> shine{-1.0f, -1.0f};
};

inline CelebrationPose celebration_pose(int tier, float t) {
    CelebrationPose p;
    const float in = std::clamp(t / kCelebrationAppear, 0.0f, 1.0f);
    p.fade = 1.0f - (1.0f - in) * (1.0f - in);
    p.scale = kCelebrationFromScale + (1.0f - kCelebrationFromScale) * p.fade;
    const CelebrationShine s = celebration_shine(tier);
    for (int i = 0; i < s.passes; ++i) {
        const float from =
            kCelebrationAppear + s.seconds * kSecondShineAfter * static_cast<float>(i);
        const float q = (t - from) / s.seconds;
        p.shine[static_cast<std::size_t>(i)] = q > 0.0f && q < 1.0f ? q : -1.0f;
    }
    return p;
}

// The pose a medal stands in with animations off.
inline CelebrationPose celebration_still() { return {}; }

} // namespace etude::app::ui
