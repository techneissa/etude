// SPDX-License-Identifier: GPL-3.0-or-later
#include "kit_text.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_hands.hpp"
#include "kit_icon.hpp"
#include "kit_label_stack.hpp"
#include "tokens.hpp"

#include "kit_internal.hpp"

#include "clef_icon.hpp"
#include "crash_layout.hpp" // wrap_report
#include "etude/accidental_text.hpp"
#include "etude/arabic_text.hpp"
#include "etude/library.hpp"
#include "etude/note_style.hpp"
#include "exact_shot.hpp"
#include "font_ink.hpp"
#include "icon_audit.hpp"
#include "icons.hpp"
#include "log_ring.hpp"
#include "pressed_fade.hpp"
#include "sections_port.hpp"
#include "transport.hpp"

#include <imgui_internal.h> // ClearActiveID

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace etude::app::ui {

namespace {

std::unordered_map<std::uint64_t, std::vector<std::string>>& wrap_cache() {
    static std::unordered_map<std::uint64_t, std::vector<std::string>> cache;
    return cache;
}

// The metrics of the labels drawn lately (ink_measure.hpp has the store and its key), so a screen of
// labels that did not change measures none of them again. Every answer is kept: measuring a label
// loads its glyphs, so the sides read below are final, and a letter the font lacks has none for
// good (`sides_known` says so).
LabelMetricsStore& metrics_store() {
    static LabelMetricsStore store;
    return store;
}

// Arabic is shaped, and turned round to be drawn, once for each string and not every frame: both
// answers are kept until there are many (`trim_wrapped_lines`). A kept answer is found without
// allocating.
struct ViewHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view s) const { return std::hash<std::string_view>{}(s); }
};
using KeptText = std::unordered_map<std::string, std::string, ViewHash, std::equal_to<>>;

KeptText& shaped_texts() {
    static KeptText kept;
    return kept;
}

KeptText& drawn_texts() {
    static KeptText kept;
    return kept;
}

// What `make(out)` writes for `text`, made once.
template <class Make>
std::string_view kept_text(KeptText& kept, std::string_view text, const Make& make) {
    if (const auto it = kept.find(text); it != kept.end()) {
        return it->second;
    }
    std::string made;
    make(made);
    return kept.emplace(text, std::move(made)).first->second;
}

// The widths `text_width` kept: direct-mapped like the metrics store (a slot answers only for the
// one key that last wrote it), no allocation.
struct WidthStore {
    struct Slot {
        std::uint64_t key = 0; // 0: empty
        float width = 0.0f;
    };
    static constexpr std::size_t kSlots = 256;
    std::array<Slot, kSlots> slots{};
};

WidthStore& width_store() {
    static WidthStore store;
    return store;
}

} // namespace

std::string_view screen_text(std::string_view text) {
    const bool split = has_split_letters(text);
    const bool unshaped = needs_arabic_shaping(text);
    if (!split && !unshaped && !has_accidental_spelling(text)) {
        return text;
    }
    const auto write = [&](std::string& out) {
        static std::string joined;
        static std::string shaped;
        std::string_view from = text;
        if (split) {
            join_split_letters_into(from, joined);
            from = joined;
        }
        if (unshaped) {
            shape_arabic_into(from, shaped);
            from = shaped;
        }
        accidental_display_text_into(from, out);
    };
    if (unshaped) {
        return kept_text(shaped_texts(), text, write);
    }
    static std::array<std::string, 8> ring;
    static std::size_t next = 0;
    std::string& out = ring[next++ % ring.size()];
    write(out);
    return out;
}

const char* screen_text(const char* text) {
    if (text == nullptr) {
        return text;
    }
    const std::string_view whole(text);
    const std::string_view out = screen_text(whole);
    return out.data() == whole.data() ? text : out.data();
}

std::string_view drawn_order(std::string_view shown) {
    if (!has_right_to_left(shown)) {
        return shown;
    }
    return kept_text(drawn_texts(), shown,
                     [&](std::string& out) { visual_order_into(shown, out); });
}

void put_text(ImDrawList* dl, ImFont* font, float size, ImVec2 at, ImU32 colour,
              std::string_view shown, float wrap) {
    const char* from = shown.data();
    const char* const end = from + shown.size();
    if (!has_right_to_left(shown)) {
        dl->AddText(font, size, at, colour, from, end, wrap);
        return;
    }
    // Line by line, as `AddText` wraps: the break is found in the order written.
    while (from < end) {
        const char* stop = std::find(from, end, '\n');
        if (wrap > 0.0f && stop != from) {
            stop = font->CalcWordWrapPosition(size, from, stop, wrap);
        }
        const std::string_view line = drawn_order({from, static_cast<std::size_t>(stop - from)});
        dl->AddText(font, size, at, colour, line.data(), line.data() + line.size());
        at.y += size;
        from = stop;
        while (wrap > 0.0f && from < end && (*from == ' ' || *from == '\t')) {
            ++from;
        }
        if (from < end && *from == '\n') {
            ++from;
        }
    }
}

float wrapped_height(const Kit& k, float wrap, float size, const char* text) {
    return k.regular->CalcTextSizeA(size, 1.0e6f, wrap, screen_text(text)).y;
}

float wrapped_text(const Kit& k, ImDrawList* dl, ImVec2 at, float wrap, float size, ImVec4 ink,
                   const char* text) {
    put_text(dl, k.regular, size, at, u32(ink), screen_text(std::string_view(text)), wrap);
    return wrapped_height(k, wrap, size, text);
}

ImVec2 text_size(ImFont* font, float size, const char* text) {
    if (!(size > 0.0f)) {
        return {0.0f, 0.0f}; // ImGui asserts on a size of 0 or NaN
    }
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, screen_text(text));
}

float text_width(ImFont* font, float size, const char* text) {
    const std::uint64_t key = label_metrics_key(font, size, screen_text(std::string_view(text)));
    WidthStore::Slot& slot = width_store().slots[key % WidthStore::kSlots];
    if (slot.key != key) {
        slot = {key, text_size(font, size, text).x};
    }
    return slot.width;
}

void text_at(const Kit& k, ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImVec4 colour,
             const char* text) {
    (void)k;
    put_text(dl, font, size, {std::round(pos.x), std::round(pos.y)}, u32(colour),
             screen_text(std::string_view(text)));
}

LabelMetrics label_metrics(ImFont* font, float size, const char* text) {
    LabelMetrics m;
    if (!(size > 0.0f) || text == nullptr) {
        return m;
    }
    text = screen_text(text);
    const std::uint64_t key = label_metrics_key(font, size, text);
    if (const LabelMetrics* kept = metrics_store().find(key)) {
        return *kept;
    }
    const CapBand band = cap_band(font, size);
    m.cap_top = band.top;
    m.baseline = band.bottom;
    const float advance = text_size(font, size, text).x;
    m.ink_right = advance;
    // The first and last letters: their ink, not their advance.
    ImWchar first = 0;
    ImWchar last = 0;
    for (const char* p = text; *p != '\0';) {
        unsigned int cp = 0;
        const int n = ImTextCharFromUtf8(&cp, p, nullptr);
        if (n <= 0) {
            break;
        }
        if (p == text) {
            first = static_cast<ImWchar>(cp);
        }
        last = static_cast<ImWchar>(cp);
        p += n;
    }
    // Their sides are the glyph bitmaps' (rendered no wider than the letter, within a pixel), read
    // from the glyph table. In this ImGui a glyph loads on its first use, and `text_size` above has
    // used every letter of the label, so `FindGlyphNoFallback` answers null only for a letter the
    // font lacks (and always will): that side stays the advance's edge, and the answer is kept all
    // the same, flagged, so such a label is measured once, not each frame.
    ImFontBaked* baked = font->GetFontBaked(size);
    const float scale = size / baked->Size;
    if (const ImFontGlyph* g = first != 0 ? baked->FindGlyphNoFallback(first) : nullptr) {
        m.ink_left = g->X0 * scale;
    } else {
        m.sides_known = first == 0;
    }
    if (const ImFontGlyph* g = last != 0 ? baked->FindGlyphNoFallback(last) : nullptr) {
        m.ink_right = advance - g->AdvanceX * scale + g->X1 * scale;
    } else {
        m.sides_known = m.sides_known && last == 0;
    }
    metrics_store().put(key, m);
    return m;
}

ImVec2 label_pen(ImFont* font, float size, const Box& slot, LabelAlign align, const char* text) {
    const LabelPen pen =
        place_label(label_metrics(font, size, text), slot.x0, slot.x1, slot.cy(), align);
    // Whole points, like every text (`text_at`).
    return {std::round(pen.x), std::round(pen.y)};
}

// The size `label_at` draws a label of `size` at: a whole size, so the baked glyphs are drawn as
// they are (not scaled) and the baseline falls on a pixel row: the label's middle is then within
// the half pixel the rounding of its pen leaves. Display sizes are left as they are (a half pixel
// of a size is lost in them, and the round letters' overshoot grows with the size).
float label_size(float size) {
    constexpr float kRoundBelow = 40.0f;
    return size < kRoundBelow ? std::max(1.0f, std::round(size)) : size;
}

// `text_size` measures `screen_text(text)`, the words `label_at` draws (F# is F♯): the width here is
// the drawn label's, accidentals included.
float label_width(ImFont* font, float size, const char* text) {
    return text_size(font, label_size(size), text).x;
}

void label_at(const Kit& k, ImDrawList* dl, ImFont* font, float size, const Box& slot,
              LabelAlign align, ImVec4 colour, const char* text) {
    (void)k;
    if (text == nullptr || text[0] == '\0' || !(size > 0.0f)) {
        return;
    }
    size = label_size(size);
    // In the order drawn from here: its first and last glyphs are the ones placed by their ink.
    text = drawn_order(screen_text(text)).data();
    const ImVec2 at = label_pen(font, size, slot, align, text);
    if (audit::on()) {
        const ImVec2 ts = text_size(font, size, text);
        const LabelMetrics m = label_metrics(font, size, text);
        // Letters that hang below the baseline: the audit then reads the baseline from the rows.
        bool descenders = false;
        bool standing = false; // a letter or a digit, which stands on the baseline
        for (const char* p = text; *p != '\0'; ++p) {
            descenders = descenders || std::strchr("gjpqy,;()[]{}|Q_@$", *p) != nullptr;
            standing = standing || std::isalnum(static_cast<unsigned char>(*p)) != 0;
        }
        // The flat sign's bowl hangs a little below the baseline in the font (the sharp's does not).
        descenders = descenders || std::string_view(text).find(kFlatSign) != std::string_view::npos;
        // A lone letter with a tail (a key's g): the rows hold no baseline to read, so only its
        // sides are judged.
        standing = standing && !(descenders && text[1] == '\0');
        audit::label(dl, text, {slot.x0, slot.y0}, {slot.x1, slot.y1}, {at.x - 1.0f, at.y},
                     {at.x + ts.x + 1.0f, at.y + ts.y}, {at.x + m.ink_left, at.y + m.cap_top},
                     {at.x + m.ink_right, at.y + m.baseline}, m.baseline - m.cap_top, align,
                     descenders, standing);
    }
    if (audit::labels_hidden()) {
        return;
    }
    dl->AddText(font, size, at, u32(colour), text);
}

void label_stack(const Kit& k, ImDrawList* dl, const Box& slot, const StackLine& top,
                 const StackLine* bottom, StackBands* bands, float extra_gap) {
    const float top_h = text_size(top.font, top.size, top.text).y;
    const LabelMetrics tm = label_metrics(top.font, top.size, top.text);
    const float top_cap = tm.baseline - tm.cap_top;
    if (bottom == nullptr) {
        if (bands != nullptr) {
            *bands = {slot.cy(), slot.cy()};
        }
        label_at(k, dl, top.font, top.size, {slot.x0, slot.cy() - top_h * 0.5f, slot.x1,
                                            slot.cy() + top_h * 0.5f},
                 LabelAlign::Left, top.colour, top.text);
        return;
    }
    // The two lines keep their line spacing (each label_at centres its cap band on its own slot's
    // middle, so the bands' middles are half a line box of each apart); the block, from the top
    // line's capitals to the bottom line's baseline, is centred on the slot.
    const float bottom_h = text_size(bottom->font, bottom->size, bottom->text).y;
    const LabelMetrics bm = label_metrics(bottom->font, bottom->size, bottom->text);
    const float bottom_cap = bm.baseline - bm.cap_top;
    const float apart = (top_h + bottom_h) * 0.5f + extra_gap;
    const float t = slot.cy() - (apart + (bottom_cap - top_cap) * 0.5f) * 0.5f; // top band's middle
    const float b = t + apart;
    if (bands != nullptr) {
        *bands = {t, b};
    }
    label_at(k, dl, top.font, top.size, {slot.x0, t - top_h * 0.5f, slot.x1, t + top_h * 0.5f},
             LabelAlign::Left, top.colour, top.text);
    label_at(k, dl, bottom->font, bottom->size,
             {slot.x0, b - bottom_h * 0.5f, slot.x1, b + bottom_h * 0.5f}, LabelAlign::Left,
             bottom->colour, bottom->text);
}

namespace {

// A face that its words do not fit even at the smallest type is a fault of its layout: the log
// says so once.
void log_too_small(std::uint64_t key, std::size_t bytes, float width, float height) {
    static std::unordered_set<std::uint64_t> logged;
    if (logged.insert(key).second) {
        log_printf("etude: %zu bytes of words do not fit a %.0fx%.0f face at the smallest type\n",
                   bytes, static_cast<double>(width), static_cast<double>(height));
    }
}

} // namespace

void face_label(const Kit& k, ImDrawList* dl, ImFont* font, float size, const Box& box,
                LabelAlign align, ImVec4 colour, std::string_view text) {
    if (text.empty()) {
        return;
    }
    const SteppedLines shown = face_lines(font, size, k.s(tok::kCaption), text, box.w(), box.h());
    label_lines(k, dl, font, shown.size, box, align, colour, *shown.lines);
}

float widest_word(ImFont* font, float size, std::string_view text) {
    size = label_size(size);
    std::string_view rest = screen_text(text);
    float widest = 0.0f;
    while (!rest.empty()) {
        const std::size_t end = std::min(rest.find(' '), rest.size());
        widest = std::max(
            widest, font->CalcTextSizeA(size, FLT_MAX, 0.0f, rest.data(), rest.data() + end).x);
        rest.remove_prefix(std::min(end + 1, rest.size()));
    }
    return widest;
}

float floor_height(const Kit& k, ImFont* top_font, std::string_view top, ImFont* bottom_font,
                   std::string_view bottom, float width) {
    const float size = label_size(k.s(tok::kCaption));
    const std::size_t upper = wrapped_lines(top_font, size, top, width).size();
    const std::size_t lower =
        bottom.empty() ? 0 : wrapped_lines(bottom_font, size, bottom, width).size();
    return upper <= 1 && lower <= 1 ? 0.0f : lines_height(size, upper + lower);
}

void face_stack(const Kit& k, ImDrawList* dl, const Box& box, const StackLine& top,
                const StackLine* bottom) {
    float ts = label_size(top.size);
    float bs = bottom != nullptr ? label_size(bottom->size) : 0.0f;
    const float floor = label_size(k.s(tok::kCaption));
    const float ts_least = std::min(ts, floor);
    const float bs_least = std::min(bs, floor);
    static const std::vector<std::string> kNone;
    const std::vector<std::string>* upper = nullptr;
    const std::vector<std::string>* lower = &kNone;
    bool too_tall = false;
    for (;;) {
        upper = &wrapped_lines(top.font, ts, top.text, box.w());
        if (bottom != nullptr) {
            lower = &wrapped_lines(bottom->font, bs, bottom->text, box.w());
        }
        if (upper->size() <= 1 && lower->size() <= 1) {
            too_tall = false;
            break; // one line each is drawn at its size, whatever the face's height
        }
        too_tall = lines_height(ts, upper->size()) + lines_height(bs, lower->size()) > box.h();
        const bool broken =
            widest_word(top.font, ts, top.text) > box.w() ||
            (bottom != nullptr && widest_word(bottom->font, bs, bottom->text) > box.w());
        if ((!too_tall && !broken) || (ts <= ts_least && bs <= bs_least)) {
            break;
        }
        ts = std::max(ts_least, ts - 1.0f);
        bs = std::max(bs_least, bs - 1.0f);
    }
    if (too_tall) {
        log_too_small(lines_key(top.font, top.size, top.text, box.w(), box.h()),
                      std::strlen(top.text), box.w(), box.h());
    }
    if (upper->size() <= 1 && lower->size() <= 1) {
        // One line each: placed by their capitals, as every two-line face is.
        const StackLine first{top.font, ts, top.colour, top.text};
        const StackLine second = bottom != nullptr
                                     ? StackLine{bottom->font, bs, bottom->colour, bottom->text}
                                     : StackLine{};
        // An empty second line still holds its place, as in `label_stack`.
        label_stack(k, dl, box, first, bottom != nullptr ? &second : nullptr);
        return;
    }
    const float upper_h = lines_height(ts, upper->size());
    const float all = upper_h + lines_height(bs, lower->size());
    const float y = box.cy() - all * 0.5f;
    label_lines(k, dl, top.font, ts, {box.x0, y, box.x1, y + upper_h}, LabelAlign::Left, top.colour,
                *upper);
    if (bottom != nullptr) {
        label_lines(k, dl, bottom->font, bs, {box.x0, y + upper_h, box.x1, y + all},
                    LabelAlign::Left, bottom->colour, *lower);
    }
}

// The Ear card's modes as keys, short upright bars centred as one: one (a note), two side by side
// with the second raised or lowered (an interval up or down), or three level (a chord). False for
// another icon.
static bool draw_ear_glyph(ImDrawList* dl, const char* icon, ImVec2 centre, float size, ImVec4 colour) {
    const bool one = std::strcmp(icon, icon::kEarNote) == 0;
    const bool up = std::strcmp(icon, icon::kEarUp) == 0;
    const bool down = std::strcmp(icon, icon::kEarDown) == 0;
    const bool chord = std::strcmp(icon, icon::kEarChord) == 0;
    if (!one && !up && !down && !chord) {
        return false;
    }
    const float w = size * 0.22f;
    const float h = size * 0.62f;
    const float step = size * 0.34f;  // from one bar's middle to the next one's
    const float shift = size * 0.24f; // how far an interval's second bar is above or below
    const int bars = one ? 1 : chord ? 3 : 2;
    const float rise = up ? -shift : down ? shift : 0.0f;
    for (int i = 0; i < bars; ++i) {
        const float cx =
            centre.x + (static_cast<float>(i) - static_cast<float>(bars - 1) * 0.5f) * step;
        const float cy = centre.y + (static_cast<float>(i) - 0.5f) * rise;
        dl->AddRectFilled({cx - w * 0.5f, cy - h * 0.5f}, {cx + w * 0.5f, cy + h * 0.5f},
                          u32(colour), w * 0.25f);
    }
    return true;
}

// The metronome: the tapering case, its swinging arm and the weight on it. False for another icon.
static bool draw_metronome_glyph(ImDrawList* dl, const char* icon, ImVec2 centre, float size,
                                ImVec4 colour) {
    if (std::strcmp(icon, icon::kMetronome) != 0) {
        return false;
    }
    const float w = std::max(1.5f, size * 0.09f);
    const ImVec2 bl{centre.x - size * 0.36f, centre.y + size * 0.44f};
    const ImVec2 br{centre.x + size * 0.36f, centre.y + size * 0.44f};
    const ImVec2 tr{centre.x + size * 0.15f, centre.y - size * 0.44f};
    const ImVec2 tl{centre.x - size * 0.15f, centre.y - size * 0.44f};
    const ImVec2 body[4] = {bl, br, tr, tl};
    dl->AddPolyline(body, 4, u32(colour), ImDrawFlags_Closed, w);
    const ImVec2 base{centre.x, centre.y + size * 0.28f};
    const ImVec2 tip{centre.x + size * 0.2f, centre.y - size * 0.3f};
    dl->AddLine(base, tip, u32(colour), w);
    dl->AddCircleFilled({base.x + (tip.x - base.x) * 0.55f, base.y + (tip.y - base.y) * 0.55f},
                        std::max(1.8f, size * 0.09f), u32(colour), 12);
    return true;
}

namespace {

// An icon of the icon font (a private-use code point): its ink centred on `centre`, not its line box
// (which sits it too high) and not the glyph's bounds (the bitmap has room on one side that the
// drawing does not use). False when `icon` is not one.
bool draw_font_icon(const Kit& k, ImDrawList* dl, const char* icon, ImVec2 centre, float size,
                    ImVec4 colour) {
    unsigned int cp = 0;
    const int len = ImTextCharFromUtf8(&cp, icon, nullptr);
    if (len > 0 && icon[len] == '\0' && cp >= 0xE000 && cp <= 0xF8FF) {
        // An icon: centre its ink, not its line box (which sits it too high) and not the glyph's
        // bounds (the bitmap has room on one side that the drawing does not use).
        // The pen position, drawn at `size` from the baked size's metrics. A whole pixel: the text
        // is placed on pixels, at a whole size (the baked glyph drawn as it is, not scaled). Rounding
        // to the nearest keeps the ink within half a pixel of the centre on each axis; where that
        // leaves it a hair from the half (the pixels read back cannot tell), the icon is drawn a
        // point larger or smaller, whichever lands it nearest.
        const bool play = std::strcmp(icon, icon::kPlay) == 0;
        struct Placed {
            ImVec2 at;
            float miss = 0.0f; // the larger of the two axes' distance from the centre
            float size = 0.0f;
            bool found = false;
        };
        const auto place = [&](float at_size) {
            Placed out;
            ImFontBaked* baked = k.regular->GetFontBaked(at_size);
            const ImFontGlyph* g = baked->FindGlyphNoFallback(static_cast<ImWchar>(cp));
            if (g == nullptr) {
                return out;
            }
            const GlyphInk ink = glyph_ink(k.regular, baked, g, static_cast<ImWchar>(cp));
            const float scale = at_size / baked->Size;
            // A play triangle sits right of centre by its optical share of its width: the one
            // icon centred off its ink.
            const float optical = play ? kPlayOpticalShare * (ink.r - ink.l) * scale : 0.0f;
            const float want_x = centre.x + optical - (ink.l + ink.r) * 0.5f * scale;
            const float want_y = centre.y - (ink.t + ink.b) * 0.5f * scale;
            out.at = {std::round(want_x), std::round(want_y)};
            out.miss = std::max(std::fabs(out.at.x - want_x), std::fabs(out.at.y - want_y));
            out.size = at_size;
            out.found = true;
            return out;
        };
        // A size the atlas has not baked costs a bake on the frame thread, and which sizes it
        // holds changes with its history (a lost device empties it), so a running app draws the
        // whole size only; a shot and the audit try the neighbours too.
        const bool nudge = exact_shot() || audit::on();
        const float whole = std::max(1.0f, std::round(size));
        Placed best = place(whole);
        if (best.found) {
            constexpr float kNear = 0.42f; // inside the half pixel the audit reads, with room
            for (const float change : {-1.0f, 1.0f}) {
                if (best.miss <= kNear) {
                    break;
                }
                if (!nudge || whole + change < 1.0f) {
                    continue;
                }
                const Placed other = place(whole + change);
                if (other.found && other.miss < best.miss) {
                    best = other;
                }
            }
            dl->AddText(k.regular, best.size, best.at, u32(colour), icon);
            return true;
        }
    }
    return false;
}

} // namespace

void glyph(const Kit& k, ImDrawList* dl, const char* icon, ImVec2 centre, float size,
           ImVec4 colour) {
    if (audit::icons_hidden()) {
        return;
    }
    if (std::strcmp(icon, icon::kLeftHand) == 0 || std::strcmp(icon, icon::kRightHand) == 0) {
        draw_glyph(dl,
                   std::strcmp(icon, icon::kRightHand) == 0 ? MorphGlyph::RightHand
                                                            : MorphGlyph::LeftHand,
                   centre, size, colour);
        return;
    }
    if (std::strcmp(icon, icon::kReplay) == 0) {
        draw_glyph(dl, MorphGlyph::Replay, centre, size, colour);
        return;
    }
    if (std::strcmp(icon, icon::kNote) == 0 || std::strcmp(icon, icon::kNoteDotted) == 0) {
        // A quarter note: a tilted filled head and a stem up its right side; dotted, a dot after the
        // head.
        const ImVec2 head{centre.x - size * 0.12f, centre.y + size * 0.28f};
        const float rx = size * 0.24f;
        const float ry = size * 0.17f;
        const float tilt = -0.42f;
        ImVec2 pts[18];
        for (int i = 0; i < 18; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / 18.0f;
            const float ex = std::cos(a) * rx;
            const float ey = std::sin(a) * ry;
            pts[i] = {head.x + ex * std::cos(tilt) - ey * std::sin(tilt),
                      head.y + ex * std::sin(tilt) + ey * std::cos(tilt)};
        }
        dl->AddConvexPolyFilled(pts, 18, u32(colour));
        const float sx = head.x + rx * 0.88f;
        dl->AddLine({sx, head.y - size * 0.04f}, {sx, centre.y - size * 0.46f}, u32(colour),
                    std::max(1.5f, size * 0.1f));
        if (std::strcmp(icon, icon::kNoteDotted) == 0) {
            dl->AddCircleFilled({head.x + rx + size * 0.3f, head.y}, std::max(1.4f, size * 0.09f),
                                u32(colour), 10);
        }
        return;
    }
    if (draw_ear_glyph(dl, icon, centre, size, colour) ||
        draw_metronome_glyph(dl, icon, centre, size, colour)) {
        return;
    }
    // By content, not by pointer: string literals are not always merged across files.
    if (std::strcmp(icon, icon::kCMarker) == 0) {
        // Drawn, not a font icon: the key's own C marker, a bold C over a short accent line.
        // The C's ink and the line under it are centred together, as one icon.
        // A whole-pixel size, so the C's ink read from its bitmap is the ink drawn.
        const float ts = std::round(size * 0.92f);
        const float line_w = std::max(1.5f, size * 0.09f);
        const float line_dy = size * 0.42f;
        ImFontBaked* baked = k.bold->GetFontBaked(ts);
        if (const ImFontGlyph* g = baked->FindGlyphNoFallback('C')) {
            const GlyphInk ink = glyph_ink(k.bold, baked, g, 'C');
            const float scale = ts / baked->Size;
            // The C sits over the line as designed (pen top `pen_dy` above the line's reference); the
            // ink's top and bottom follow, and the pair moves to the centre.
            const float pen_dy = -text_size(k.bold, ts, "C").y * 0.58f;
            const float top = pen_dy + ink.t * scale;
            const float bottom = std::max(pen_dy + ink.b * scale, line_dy + line_w * 0.5f);
            const float shift = -(top + bottom) * 0.5f;
            dl->AddText(k.bold, ts,
                        {std::round(centre.x - (ink.l + ink.r) * 0.5f * scale),
                         std::round(centre.y + shift + pen_dy)},
                        u32(colour), "C");
            // AddLine draws half a pixel right and down of the points it is given: taken back, so
            // the line is centred under the C.
            const float y = centre.y + shift + line_dy - 0.5f;
            dl->AddLine({centre.x - size * 0.26f - 0.5f, y}, {centre.x + size * 0.26f - 0.5f, y},
                        u32(colour), line_w);
        }
        return;
    }
    if (draw_font_icon(k, dl, icon, centre, size, colour)) {
        return;
    }
    const ImVec2 ts = text_size(k.regular, size, icon);
    dl->AddText(k.regular, size,
                {std::round(centre.x - ts.x * 0.5f), std::round(centre.y - ts.y * 0.5f)},
                u32(colour), icon);
}

float hand_pair_width(float size) { return size * 2.0f; }

void hand_pair(const Kit& k, ImDrawList* dl, ImVec2 centre, float size, ImVec4 colour, bool left,
               bool right) {
    const float step = size;
    if (left) {
        glyph(k, dl, icon::kLeftHand, {centre.x - step * 0.5f, centre.y}, size, colour);
    }
    if (right) {
        glyph(k, dl, icon::kRightHand, {centre.x + step * 0.5f, centre.y}, size, colour);
    }
}

void forget_fonts() {
    forget_font_ink();
    wrap_cache().clear();
    metrics_store().clear();
    width_store() = {};
}

std::uint64_t lines_key(ImFont* font, float size, std::string_view text, float first_w,
                        float rest_w) {
    std::uint64_t key = std::hash<std::string_view>{}(text);
    const auto mix_in = [&key](std::uint64_t v) {
        key ^= v + 0x9e3779b97f4a7c15ULL + (key << 6) + (key >> 2);
    };
    mix_in(reinterpret_cast<std::uintptr_t>(font));
    // Through a signed integer: a width can be negative when a box has no room, and a negative
    // float cast straight to an unsigned integer is undefined.
    const auto bits = [](float v) {
        return static_cast<std::uint64_t>(static_cast<std::int64_t>(v));
    };
    mix_in(bits(size * 64.0f));
    mix_in(bits(first_w * 8.0f));
    mix_in(bits(rest_w * 8.0f));
    return key;
}

const std::vector<std::string>& wrapped_lines(ImFont* font, float size, std::string_view text,
                                              float width, float first_w, std::size_t narrow) {
    const std::uint64_t key = lines_key(font, size, text, first_w > 0.0f ? first_w : width, width) +
                              (first_w > 0.0f ? narrow : 0);
    auto& cache = wrap_cache();
    if (const auto it = cache.find(key); it != cache.end()) {
        return it->second;
    }
    return cache
        .emplace(key, wrap_report(
                          std::string(screen_text(text)), width,
                          [&](const std::string& s) { return label_width(font, size, s.c_str()); },
                          first_w, narrow))
        .first->second;
}

namespace {
// The width of words that need not end in a NUL.
float view_width(ImFont* font, float size, std::string_view shown) {
    return font->CalcTextSizeA(size, FLT_MAX, 0.0f, shown.data(), shown.data() + shown.size()).x;
}
} // namespace

std::size_t wrapped_count(ImFont* font, float size, std::string_view text, float width,
                          float first_w, std::size_t narrow) {
    const std::string_view shown = screen_text(text);
    if (shown.empty()) {
        return 0;
    }
    const float first = first_w > 0.0f ? first_w : width;
    const float at = label_size(size);
    if (shown.find('\n') == std::string_view::npos) {
        if (view_width(font, at, shown) <= first) {
            return 1;
        }
        // Two lines, the usual long title: the break `wrapped_lines` would make, without making it.
        std::size_t brk = std::string_view::npos;
        for (std::size_t space = shown.find(' ');
             space != std::string_view::npos &&
             view_width(font, at, shown.substr(0, space)) <= first;
             space = shown.find(' ', space + 1)) {
            brk = space;
        }
        if (brk != std::string_view::npos) {
            const std::string_view rest = shown.substr(brk + 1);
            const float second = narrow > 1 ? first : width;
            if (!rest.empty() && rest.front() != ' ' && view_width(font, at, rest) <= second) {
                return 2;
            }
        }
    }
    return wrapped_lines(font, size, text, width, first_w, narrow).size();
}

float widest_line(ImFont* font, float size, const std::vector<std::string>& lines) {
    float widest = 0.0f;
    for (const std::string& line : lines) {
        widest = std::max(widest, label_width(font, size, line.c_str()));
    }
    return widest;
}

SteppedLines stepped_lines(ImFont* font, float size, float floor, std::string_view text,
                           float width) {
    const std::string_view shown = screen_text(text);
    float at = label_size(size);
    const float least = std::min(label_size(floor), at);
    while (at > least && view_width(font, at, shown) > width) {
        at = std::max(least, at - 1.0f);
    }
    return {at, &wrapped_lines(font, at, text, width)};
}

SteppedLines face_lines(ImFont* font, float size, float floor, std::string_view text, float width,
                        float height) {
    float at = label_size(size);
    const float least = std::min(label_size(floor), at);
    const std::vector<std::string>* lines = &wrapped_lines(font, at, text, width);
    const auto too_tall = [&] {
        return lines->size() > 1 && lines_ink_height(at, lines->size()) > height;
    };
    while (at > least && lines->size() > 1 && (too_tall() || widest_word(font, at, text) > width)) {
        at = std::max(least, at - 1.0f);
        lines = &wrapped_lines(font, at, text, width);
    }
    if (too_tall()) {
        log_too_small(lines_key(font, size, text, width, height), text.size(), width, height);
    }
    return {at, lines};
}

void trim_wrapped_lines() {
    // Searches, messages and window sizes come and go.
    if (wrap_cache().size() > 4000) {
        wrap_cache().clear();
    }
    for (KeptText* kept : {&shaped_texts(), &drawn_texts()}) {
        if (kept->size() > 4000) {
            kept->clear();
        }
    }
}

void label_lines(const Kit& k, ImDrawList* dl, ImFont* font, float size, const Box& slot,
                 LabelAlign align, ImVec4 colour, const std::vector<std::string>& lines) {
    const float line_h = lines_height(size, 1);
    float y = slot.cy() - lines_height(size, lines.size()) * 0.5f;
    for (const std::string& line : lines) {
        label_at(k, dl, font, size, {slot.x0, y, slot.x1, y + line_h}, align, colour, line.c_str());
        y += line_h;
    }
}

} // namespace etude::app::ui
