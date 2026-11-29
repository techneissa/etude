// SPDX-License-Identifier: GPL-3.0-or-later
// A second ear for onsets. A soft chord struck while a loud one still rings adds little energy,
// and the ringing chord's beating drowns what it adds to the spectral flux. What it does add is
// partials where there were none: spectral peaks well above anything their bin held lately.
#pragma once

#include "pitch_dsp.hpp"

#include <vector>

namespace etude::pitch_dsp {

class NewPartials {
  public:
    static constexpr int kFrame = 4096; // 85 ms at 48 kHz: partials a tone apart stand alone
    static constexpr int kStep = 512;   // samples from one frame to the next

    explicit NewPartials(int sample_rate);

    // Fill with the latest kFrame samples, then call count_new().
    float* input() { return time_.data(); }

    // The peaks of this frame, up to 6 kHz and above `floor` (a sine's amplitude), that are new:
    // half as loud again as anything their bin held 43 to 340 ms ago (a decaying or beating
    // partial was about as loud within that time). 0 until enough frames are remembered.
    int count_new(float floor);

    void reset();

  private:
    int bins_; // up to 6 kHz
    RealFft fft_{kFrame};
    std::vector<float> time_ = std::vector<float>(kFrame);
    std::vector<float> hann_ = std::vector<float>(kFrame);
    std::vector<kiss_fft_cpx> spec_ = std::vector<kiss_fft_cpx>(kFrame / 2 + 1);
    std::vector<float> past_; // magnitudes of the last frames, a ring of rows of bins_
    std::vector<float> loudest_;
    int frames_ = 0; // remembered since the last reset, counted up to the ring's size
    int next_ = 0;   // the ring row this frame goes to
};

} // namespace etude::pitch_dsp
