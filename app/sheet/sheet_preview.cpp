// SPDX-License-Identifier: GPL-3.0-or-later
#include "sheet_preview.hpp"

#include "../gfx.hpp"
#include "sheet_upload.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace etude::app {

namespace {

constexpr ImU32 kPaper = IM_COL32(255, 254, 248, 255);
constexpr ImU32 kInk = IM_COL32(0, 0, 0, 255);
constexpr ImU32 kCursor = IM_COL32(42, 111, 240, 200);
// Pictures that come back empty this many times in a row: no sheet music.
constexpr int kMaxFailures = 3;
// A size within this many pixels of the one engraved is not engraved again.
constexpr float kSameWidthPx = 8.0f;
// A new size is engraved once it has held still this long.
constexpr std::chrono::milliseconds kResizeStill{150};
// The systems asked for at a time: the cursor's and the next ones.
constexpr int kAhead = 3;
// Between two systems on the paper, and the cursor's width and reach, in staff spaces.
constexpr float kGapSpaces = 1.5f;
constexpr float kCursorSpaces = 0.5f;
constexpr float kCursorReachSpaces = 1.0f;

ImTextureRef texture_ref(SDL_Texture* t) {
    return ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<std::intptr_t>(t)));
}

} // namespace

SheetPreview::SheetPreview(SDL_Renderer* renderer) : renderer_(renderer) {
    wanted_.reserve(kAhead);
}

SheetPreview::~SheetPreview() { drop_pictures(); }

void SheetPreview::destroy_textures(const Picture& p) {
    for (SDL_Texture* t : {p.base, p.notes}) {
        if (t != nullptr) {
            gfx::destroy_texture(t);
        }
    }
}

void SheetPreview::drop_active_pictures() {
    for (const Picture& p : pictures_) {
        destroy_textures(p);
    }
    pictures_.clear();
    destroy_textures(pending_);
    pending_ = Picture{};
}

void SheetPreview::drop_held() {
    for (const Picture& p : held_.pictures) {
        destroy_textures(p);
    }
    held_ = Held{};
}

void SheetPreview::drop_pictures() {
    drop_active_pictures();
    drop_held();
}

void SheetPreview::clear() {
    drop_pictures();
    song_.reset();
    status_ = Status::None;
    reason_.clear();
    layout_ = {};
    map_ = {};
    ++generation_; // whatever the worker still sends is stale
}

void SheetPreview::want(const std::shared_ptr<const LoadedSong>& song, float width_px,
                        float staff_space_px) {
    if (!song) {
        if (song_) {
            clear();
        }
        return;
    }
    if (song == song_ && std::abs(width_px - options_.width_px) < kSameWidthPx) {
        resize_px_ = -1.0f;
        return;
    }
    if (song == song_) {
        // The pictures at the old size stay up meanwhile.
        const auto now = std::chrono::steady_clock::now();
        if (std::abs(width_px - resize_px_) >= 1.0f) {
            resize_px_ = width_px;
            resize_since_ = now;
            return;
        }
        if (now - resize_since_ < kResizeStill) {
            return;
        }
    }
    resize_px_ = -1.0f;
    const bool same_song = song == song_;
    if (!same_song && status_ == Status::Ready && !pictures_.empty() && song_) {
        // Hold the current score on screen until the new song's first system is ready to draw.
        drop_held();
        held_.song = song_;
        held_.options = options_;
        held_.layout = std::move(layout_);
        held_.map = std::move(map_);
        held_.first_note_s = first_note_s_;
        held_.opening_s = last_opening_s_;
        held_.pictures = std::move(pictures_);
        pictures_.clear();
        destroy_textures(pending_);
        pending_ = Picture{};
    } else {
        drop_active_pictures();
        if (same_song) {
            drop_held();
        }
    }
    ++generation_; // whatever the worker still sends for the last song or size is stale
    song_ = song;
    options_ = {};
    options_.width_px = width_px;
    options_.staff_space_px = staff_space_px;
    if (!same_song) {
        ++serial_;
        first_note_s_ = 0.0;
        bool any = false;
        for (const Note& n : song->song.notes) {
            if (n.drum) {
                continue;
            }
            first_note_s_ = any ? std::min(first_note_s_, n.start_s) : n.start_s;
            any = true;
        }
    }
    int count = 0;
    for (const Note& n : song->song.notes) {
        count += n.drum || n.accompaniment ? 0 : 1;
    }
    layout_ = {};
    map_ = {};
    top_ = 0;
    failures_ = 0;
    reason_.clear();
    if (count > kMaxSheetNotes) {
        drop_held();
        status_ = Status::NoSheet;
        reason_ = "the song is too long for sheet music";
        return;
    }
    status_ = Status::Waiting;
    if (!worker_) {
        worker_ = std::make_unique<SheetWorker>();
    }
    SheetJob job;
    job.generation = ++generation_;
    job.song_serial = serial_;
    job.song = song;
    job.options = options_;
    worker_->engrave(std::move(job));
}

const SheetPreview::Picture* SheetPreview::picture_in(const std::vector<Picture>& list,
                                                      int system) {
    for (const Picture& p : list) {
        if (p.system == system) {
            return &p;
        }
    }
    return nullptr;
}

void SheetPreview::update() {
    if (!worker_) {
        return;
    }
    SheetLayoutReady layout;
    while (worker_->take_layout(layout)) {
        if (layout.generation != generation_) {
            continue;
        }
        if (!layout.ok) {
            drop_held();
            status_ = Status::NoSheet;
            reason_ = layout.reason;
            continue;
        }
        layout_ = std::move(layout.layout);
        map_ = std::move(layout.map);
        status_ = Status::Ready;
        pictures_.reserve(layout_.systems.size());
        if (layout_.systems.empty()) {
            drop_held();
        } else if (holding()) {
            // Wait until every system that fits in the preview box (up to kAhead) is uploaded so
            // the new score swaps in whole rather than one system at a time.
            const float space = options_.staff_space_px * last_scale_;
            float y = space * kGapSpaces * 0.5f;
            int fit = 0;
            const int limit =
                std::min<int>(static_cast<int>(layout_.systems.size()), top_ + kAhead);
            for (int s = top_; s < limit; ++s) {
                const float h = layout_.systems[static_cast<std::size_t>(s)].height * last_scale_;
                if (fit > 0 && (y >= last_height_ || y + h > last_height_)) {
                    break;
                }
                ++fit;
                y += h + space * kGapSpaces;
            }
            held_need_ = std::max(1, fit);
        }
    }
    upload_texture();
    if (status_ != Status::Ready) {
        return;
    }
    // Pictures well behind the cursor go (a long song would keep hundreds); a loop back to the
    // start asks for its first ones again.
    for (std::size_t i = 0; i < pictures_.size();) {
        if (pictures_[i].system < top_ - 1 || pictures_[i].system > top_ + 2 * kAhead) {
            destroy_textures(pictures_[i]);
            pictures_[i] = pictures_.back();
            pictures_.pop_back();
        } else {
            ++i;
        }
    }
    // The cursor's system and the next ones, those not made yet.
    wanted_.clear();
    const int systems = static_cast<int>(layout_.systems.size());
    for (int s = top_; s < std::min(systems, top_ + kAhead); ++s) {
        if (s != pending_.system && picture_of(s) == nullptr) {
            wanted_.push_back(s);
        }
    }
    worker_->want_pictures(generation_, wanted_);
}

// One texture a frame (upload_next_texture): a system shows once it has both.
void SheetPreview::upload_texture() {
    if (pending_.system < 0) {
        if (!worker_->take_picture(upload_) || upload_.generation != generation_ ||
            status_ != Status::Ready || picture_of(upload_.system) != nullptr) {
            return;
        }
        if (upload_.picture.width <= 0 || upload_.picture.height <= 0) {
            if (++failures_ >= kMaxFailures) {
                drop_held();
                status_ = Status::NoSheet;
                reason_ = "the score could not be drawn";
            }
            return;
        }
        pending_.system = upload_.system;
        pending_.width = upload_.picture.width;
        pending_.height = upload_.picture.height;
        made_ = 0;
    }
    const std::array<SDL_Texture**, 2> textures{&pending_.base, &pending_.notes};
    switch (upload_next_texture(renderer_, upload_.picture, textures, made_)) {
    case SheetUploadStep::More:
        return;
    case SheetUploadStep::Failed:
        destroy_textures(pending_);
        ++failures_;
        break;
    case SheetUploadStep::Done:
        failures_ = 0;
        pictures_.push_back(pending_);
        if (!held_.pictures.empty()) {
            bool ready = true;
            for (int s = top_; s < top_ + held_need_; ++s) {
                if (picture_of(s) == nullptr) {
                    ready = false;
                    break;
                }
            }
            if (ready) {
                drop_held();
            }
        }
        break;
    }
    pending_ = Picture{};
    upload_.picture = SystemPicture{}; // the pixels are on the GPU now, or not wanted
}

void SheetPreview::draw_score(ImDrawList* dl, ImVec2 a, ImVec2 b, const LoadedSong& song,
                              const EngraveOptions& options, const SheetLayout& layout,
                              const SheetMap& map, double first_note_s,
                              const std::vector<Picture>& pictures, double opening_s, float scale,
                              int* out_top) {
    const double tick = song.song.tempo.tick_at(first_note_s + opening_s);
    const SheetCursor cursor = sheet_cursor_at(map, tick);
    const int top = std::max(0, cursor.system);
    if (out_top != nullptr) {
        *out_top = top;
    }
    const float space = options.staff_space_px * scale;
    const float pad_x = std::max(0.0f, ((b.x - a.x) - options.width_px * scale) * 0.5f);
    const float x = a.x + pad_x;
    float y = a.y + space * kGapSpaces * 0.5f;
    dl->PushClipRect(a, b, true);
    for (int s = top; s < static_cast<int>(layout.systems.size()); ++s) {
        const SheetSystem& sys = layout.systems[static_cast<std::size_t>(s)];
        const float h = sys.height * scale;
        if (y >= b.y || (s > top && y + h > b.y)) {
            break;
        }
        if (const Picture* p = picture_in(pictures, s)) {
            const ImVec2 lo{x, y};
            const ImVec2 hi{x + static_cast<float>(p->width) * scale,
                            y + static_cast<float>(p->height) * scale};
            dl->AddImage(texture_ref(p->base), lo, hi, {0.0f, 0.0f}, {1.0f, 1.0f}, kInk);
            dl->AddImage(texture_ref(p->notes), lo, hi, {0.0f, 0.0f}, {1.0f, 1.0f}, kInk);
        }
        if (s == cursor.system) {
            const float cx = x + cursor.x * scale;
            const float reach = space * kCursorReachSpaces;
            dl->AddRectFilled({cx - space * kCursorSpaces * 0.5f, y + sys.staff_top * scale - reach},
                              {cx + space * kCursorSpaces * 0.5f,
                               y + sys.staff_bottom * scale + reach},
                              kCursor, space * kCursorSpaces * 0.5f);
        }
        y += h + space * kGapSpaces;
    }
    dl->PopClipRect();
}

void SheetPreview::draw(ImDrawList* dl, ImVec2 a, ImVec2 b, double opening_s, float rounding,
                        float scale) {
    last_height_ = b.y - a.y;
    last_scale_ = scale;
    dl->AddRectFilled(a, b, kPaper, rounding);
    if (holding() && held_.song && !held_.layout.systems.empty()) {
        draw_score(dl, a, b, *held_.song, held_.options, held_.layout, held_.map,
                   held_.first_note_s, held_.pictures, held_.opening_s, scale, nullptr);
        return;
    }
    if (status_ != Status::Ready || !song_ || layout_.systems.empty()) {
        return;
    }
    last_opening_s_ = opening_s;
    draw_score(dl, a, b, *song_, options_, layout_, map_, first_note_s_, pictures_, opening_s,
               scale, &top_);
}

} // namespace etude::app
