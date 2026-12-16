// SPDX-License-Identifier: GPL-3.0-or-later
// The live sheet music preview on Settings > Sheet music: plays a few bars of the open song (or a
// short built-in piano example when no song is open) on repeat, silently, as practising looks: the
// cursor moves at the song's tempo and the notes it passes count as played. SheetView draws it on
// its own SheetWorker into an offscreen target that ImGui shows unframed, so every
// setting of the page shows at once.
#pragma once

#include "../loaded_song.hpp"
#include "etude/look.hpp"
#include "etude/sections.hpp"

#include <SDL3/SDL_render.h>

#include <cstdint>
#include <memory>

namespace etude::app {

class SheetView;

namespace ui {
struct Kit;
}

class SheetSettingsPreview {
  public:
    explicit SheetSettingsPreview(SDL_Renderer* renderer);
    ~SheetSettingsPreview();
    SheetSettingsPreview(const SheetSettingsPreview&) = delete;
    SheetSettingsPreview& operator=(const SheetSettingsPreview&) = delete;

    // The renderer is being replaced: release textures while the old renderer is alive and adopt
    // the new one on the next draw.
    void drop_renderer();
    void adopt_renderer(SDL_Renderer* renderer);

    // Resets the per-frame drawn flag so behind() and playing() are true only while the page is on
    // screen; a page left and opened again starts its loop afresh.
    void begin_frame() {
        if (!drawn_) {
            loop_began_ns_ = 0;
        }
        drawn_ = false;
    }
    // True when drawn this frame: the loop moves, so the next frame is wanted.
    bool playing() const { return drawn_; }
    // True when drawn this frame and still waiting for the worker's engraving or system picture.
    bool behind() const;

    // Reserves `width` by `height` points at the cursor and draws the live sheet preview when
    // visible (off-screen measurement frames do no engraving or rendering).
    void draw(ui::Kit& k, const LookSettings& look, float width, float height);

  private:
    void ensure_example();
    // `held_` at the picture's size; false when it could not be made.
    bool make_held(int w_px, int h_px);

    SDL_Renderer* renderer_;
    std::unique_ptr<SheetView> view_;
    SDL_Texture* target_ = nullptr;
    int target_w_ = 0;
    int target_h_ = 0;
    // The picture before a new engraving took over, faded out over the new one so a change of
    // names or sizes is not a jump. The old picture also stays up (frozen) while the new
    // engraving is made, so the names and the sizes never change in two steps.
    SDL_Texture* held_ = nullptr;
    int held_w_ = 0;
    int held_h_ = 0;
    bool have_frame_ = false; // target_ holds a finished picture
    bool fading_ = false;
    std::int64_t fade_began_ns_ = 0;
    std::int64_t replacing_since_ns_ = 0; // 0: the engraving shown is the one wanted
    std::uint32_t swaps_seen_ = 0;
    std::shared_ptr<const LoadedSong> example_song_;
    SongSections example_sections_;
    std::uint32_t preview_serial_ = 0;
    bool using_example_ = false;
    std::uint32_t open_serial_ = 0;
    std::uint32_t refused_open_serial_ = 0;
    bool drawn_ = false;
    // The bars played on repeat, in song seconds, since `loop_began_ns_` (0: not playing), set for
    // the score of `loop_serial_`.
    std::int64_t loop_began_ns_ = 0;
    std::uint32_t loop_serial_ = 0;
    double loop_from_s_ = 0.0;
    double loop_to_s_ = 0.0;
};

} // namespace etude::app
