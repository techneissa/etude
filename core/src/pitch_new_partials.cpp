// SPDX-License-Identifier: GPL-3.0-or-later
#include "pitch_new_partials.hpp"

#include <algorithm>
#include <cmath>

namespace etude::pitch_dsp {

namespace {

// The frames a new one is compared with: from kSkip steps back (43 ms, so the strike itself is
// not among them) to kPast - 1 steps back (340 ms, longer than a slow beat's rise).
constexpr int kSkip = 4;
constexpr int kPast = 33;
constexpr int kEnough = 10; // fewer than this to compare with and nothing counts as new
constexpr float kRise = 1.5f;
constexpr float kTopHz = 6000.0f;

} // namespace

NewPartials::NewPartials(int sample_rate)
    : bins_(std::min(kFrame / 2,
                     static_cast<int>(kTopHz * kFrame / static_cast<float>(sample_rate))) +
            1),
      past_(static_cast<size_t>(kPast * bins_), 0.0f), loudest_(static_cast<size_t>(bins_), 0.0f) {
    for (int i = 0; i < kFrame; ++i) {
        hann_[static_cast<size_t>(i)] =
            static_cast<float>(0.5 - 0.5 * std::cos(6.283185307179586 * i / (kFrame - 1)));
    }
}

int NewPartials::count_new(float floor) {
    for (int i = 0; i < kFrame; ++i) {
        time_[static_cast<size_t>(i)] *= hann_[static_cast<size_t>(i)];
    }
    fft_.forward(kFrame, time_.data(), spec_.data());
    float* now = past_.data() + next_ * bins_;
    const float scale = 4.0f / static_cast<float>(kFrame); // sine amplitude, Hann
    for (int k = 0; k < bins_; ++k) {
        const auto& c = spec_[static_cast<size_t>(k)];
        now[k] = std::sqrt(c.r * c.r + c.i * c.i) * scale;
    }
    int count = 0;
    if (frames_ >= kSkip + kEnough - 1) {
        std::fill(loudest_.begin(), loudest_.end(), 0.0f);
        for (int back = kSkip; back <= std::min(frames_, kPast - 1); ++back) {
            const float* row = past_.data() + (next_ - back + kPast) % kPast * bins_;
            for (int k = 0; k < bins_; ++k) {
                loudest_[static_cast<size_t>(k)] =
                    std::max(loudest_[static_cast<size_t>(k)], row[k]);
            }
        }
        for (int k = 2; k + 1 < bins_; ++k) {
            if (now[k] > floor && now[k] >= now[k - 1] && now[k] > now[k + 1] &&
                now[k] > kRise * (loudest_[static_cast<size_t>(k)] + 0.5f * floor)) {
                ++count;
            }
        }
    }
    next_ = (next_ + 1) % kPast;
    frames_ = std::min(frames_ + 1, kPast);
    return count;
}

void NewPartials::reset() {
    // The rows are read only as far back as frames_, so they need no clearing.
    frames_ = 0;
    next_ = 0;
}

} // namespace etude::pitch_dsp
