// SPDX-License-Identifier: GPL-3.0-or-later
// A drawn system of a score on its way to the screen, for the sheet view and the library's
// preview.
#pragma once

#include "../frame_log.hpp"
#include "../gfx.hpp"
#include "../loop_wake.hpp"
#include "sheet_engraver.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace etude::app {

enum class SheetUploadStep : std::uint8_t { More, Done, Failed };

// Makes and fills the next of a system's textures, one a call: all of them in one frame would be a
// long frame. `places` takes them in SystemPicture's order (base, notes, rings; two places for a
// score drawn without rings) and `made` counts those done. Failed: this one could not be made, and
// the earlier ones are the caller's to destroy.
inline SheetUploadStep upload_next_texture(SDL_Renderer* renderer, const SystemPicture& drawn,
                                           std::span<SDL_Texture** const> places, int& made) {
    const FrameDetailScope timing(FrameDetail::Texture);
    const std::array<const std::vector<std::uint8_t>*, 3> pixels{&drawn.base, &drawn.notes,
                                                                 &drawn.rings};
    const auto i = static_cast<std::size_t>(made);
    SDL_Texture* t = gfx::create_texture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                         drawn.width, drawn.height);
    if (t == nullptr) {
        return SheetUploadStep::Failed;
    }
    *places[i] = t;
    if (pixels[i]->size() == drawn.notes.size()) {
        gfx::update_texture(t, pixels[i]->data(), drawn.width * 4);
    }
    gfx::set_texture_blend(t, SDL_BLENDMODE_BLEND);
    gfx::set_texture_linear(t);
    if (++made < static_cast<int>(places.size())) {
        wake_loop(WakeSource::Sheet); // a still screen draws the next frame all the same
        return SheetUploadStep::More;
    }
    return SheetUploadStep::Done;
}

} // namespace etude::app
