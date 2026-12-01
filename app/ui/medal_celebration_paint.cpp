// SPDX-License-Identifier: GPL-3.0-or-later
#include "medal_celebration_paint.hpp"

#include "kit_colour.hpp"
#include "medal_atlas.hpp"
#include "tokens_celebration.hpp"
#include "tokens_popup.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "etude/medals.hpp"

namespace etude::app::ui {

namespace {

constexpr float kPi = 3.14159265f;
constexpr int kDiscPoints = 40;
using Polygon = std::array<ImVec2, kDiscPoints + 4>;

// The part of `in` on the side of the line where dot(p, n) <= limit.
int clip_half(const Polygon& in, int count, ImVec2 n, float limit, Polygon& out) {
    int made = 0;
    for (int i = 0; i < count; ++i) {
        const ImVec2 a = in[static_cast<std::size_t>(i)];
        const ImVec2 b = in[static_cast<std::size_t>((i + 1) % count)];
        const float da = a.x * n.x + a.y * n.y - limit;
        const float db = b.x * n.x + b.y * n.y - limit;
        if (da <= 0.0f && made < static_cast<int>(out.size())) {
            out[static_cast<std::size_t>(made++)] = a;
        }
        if ((da <= 0.0f) != (db <= 0.0f) && made < static_cast<int>(out.size())) {
            const float f = da / (da - db);
            out[static_cast<std::size_t>(made++)] = {a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f};
        }
    }
    return made;
}

} // namespace

CelebrationType celebration_type(const Kit& k, float display_w) {
    using tok::PopupText;
    const int step = tok::wide_step(display_w);
    const bool wide = step > 0;
    return {step,
            k.s(tok::kS3),
            k.s(tok::kS1),
            k.s(tok::popup_type(tok::kCaption, step, PopupText::Detail)),
            k.s(tok::popup_type(tok::kTitle, step, PopupText::Title)),
            k.s(wide ? celebrate_tok::kNameWide : celebrate_tok::kName),
            k.s(wide ? celebrate_tok::kRuleWide : celebrate_tok::kRule),
            k.s(wide ? celebrate_tok::kName : tok::kBody)};
}

ImVec4 tier_colour(int tier) {
    const std::uint32_t c = material_tint(etude::tier_material(tier));
    return {static_cast<float>((c >> 16) & 0xFF) / 255.0f,
            static_cast<float>((c >> 8) & 0xFF) / 255.0f, static_cast<float>(c & 0xFF) / 255.0f,
            1.0f};
}

// Made of thin slices of the disc, so nothing leaves it.
void medal_shine(ImDrawList* dl, ImVec2 centre, float r, int tier, float p, float strength) {
    Polygon disc{};
    for (int i = 0; i < kDiscPoints; ++i) {
        const float a = 2.0f * kPi * static_cast<float>(i) / kDiscPoints;
        disc[static_cast<std::size_t>(i)] = {std::cos(a) * r, std::sin(a) * r};
    }
    constexpr int kSlices = 16;
    const ImVec2 n{0.866f, 0.5f};
    const float half = r * celebrate_tok::kShineHalf;
    const float eased = p * p * (3.0f - 2.0f * p);
    const float mid = -(r + half) + 2.0f * (r + half) * eased;
    const ImDrawListFlags flags = dl->Flags;
    dl->Flags &= ~ImDrawListFlags_AntiAliasedFill; // or the slices' soft edges show as lines
    for (int s = 0; s < kSlices; ++s) {
        const float from = mid - half + 2.0f * half * static_cast<float>(s) / kSlices;
        const float to = from + 2.0f * half / kSlices;
        const float x = (static_cast<float>(s) + 0.5f) * 2.0f / kSlices - 1.0f; // -1..1 across
        const float bell = (1.0f - x * x) * (1.0f - x * x);
        Polygon one{};
        Polygon two{};
        const int a = clip_half(disc, kDiscPoints, n, to, one);
        const int b = clip_half(one, a, {-n.x, -n.y}, -from, two);
        for (int i = 0; i < b; ++i) {
            ImVec2& v = two[static_cast<std::size_t>(i)];
            v = {v.x + centre.x, v.y + centre.y};
        }
        if (b >= 3) {
            const ImVec4 light = mix(tier_colour(tier), {1.0f, 1.0f, 1.0f, 1.0f}, bell);
            dl->AddConvexPolyFilled(two.data(), b, u32(with_alpha(light, strength * bell)));
        }
    }
    dl->Flags = flags;
}

void soft_shadow(ImDrawList* dl, const Box& content, float round, float feather, float strength) {
    // The full part reaches far enough past `content` that its round corners cover the content's
    // own.
    const float grow = round * 0.3f;
    const float hw = content.w() * 0.5f + grow;
    const float hh = content.h() * 0.5f + grow;
    const float r = std::min({round, hw, hh});
    const ImVec2 centre{content.cx(), content.cy()};
    const ImVec2 half{hw - r, hh - r};
    constexpr std::array<float, 5> kShare{1.0f, 0.82f, 0.5f, 0.18f, 0.0f}; // ring by ring
    constexpr int kRings = static_cast<int>(kShare.size());
    constexpr int kAround = 48; // a quarter of them round each corner
    dl->PrimReserve(kAround * 3 + (kRings - 1) * kAround * 6, 1 + kRings * kAround);
    const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
    const unsigned first = dl->_VtxCurrentIdx;
    const ImVec4 dark{col::kScrim.x, col::kScrim.y, col::kScrim.z, 1.0f};
    const auto ink = [&](float share) { return u32(with_alpha(dark, strength * share)); };
    dl->PrimWriteVtx(centre, white, ink(1.0f));
    for (int ring = 0; ring < kRings; ++ring) {
        const float out = r + feather * static_cast<float>(ring) / (kRings - 1);
        for (int i = 0; i < kAround; ++i) {
            const float a = 2.0f * kPi * (static_cast<float>(i) + 0.5f) / kAround;
            const float c = std::cos(a);
            const float s = std::sin(a);
            dl->PrimWriteVtx({centre.x + (c < 0.0f ? -half.x : half.x) + c * out,
                              centre.y + (s < 0.0f ? -half.y : half.y) + s * out},
                             white, ink(kShare[static_cast<std::size_t>(ring)]));
        }
    }
    const auto at = [&](int ring, int i) {
        return static_cast<ImDrawIdx>(first + 1 +
                                      static_cast<unsigned>(ring * kAround + i % kAround));
    };
    for (int i = 0; i < kAround; ++i) {
        dl->PrimWriteIdx(static_cast<ImDrawIdx>(first));
        dl->PrimWriteIdx(at(0, i));
        dl->PrimWriteIdx(at(0, i + 1));
        for (int ring = 0; ring + 1 < kRings; ++ring) {
            for (const ImDrawIdx v : {at(ring, i), at(ring + 1, i), at(ring + 1, i + 1),
                                      at(ring, i), at(ring + 1, i + 1), at(ring, i + 1)}) {
                dl->PrimWriteIdx(v);
            }
        }
    }
}

float glowing_row(const Kit& k, ImDrawList* dl, ImFont* font, float size, float x0, float x1,
                  float y, LabelAlign align, ImVec4 colour, const char* text) {
    const Box slot{x0, y, x1, y + lines_height(size, 1)};
    const float at_size = label_size(size);
    const char* shown = screen_text(text);
    const ImVec2 pen = label_pen(font, at_size, slot, align, shown);
    const float step = std::max(1.0f, size * celebrate_tok::kTextGlow);
    constexpr std::array<std::array<float, 2>, 8> kRound{{{1.0f, 0.0f},
                                                          {0.7f, 0.7f},
                                                          {0.0f, 1.0f},
                                                          {-0.7f, 0.7f},
                                                          {-1.0f, 0.0f},
                                                          {-0.7f, -0.7f},
                                                          {0.0f, -1.0f},
                                                          {0.7f, -0.7f}}};
    for (const float reach : {2.0f, 1.0f}) {
        const ImU32 dark = u32({0.0f, 0.0f, 0.0f, reach > 1.0f ? 0.10f : 0.22f});
        for (const std::array<float, 2>& way : kRound) {
            dl->AddText(font, at_size,
                        {pen.x + way[0] * step * reach, pen.y + way[1] * step * reach}, dark,
                        shown);
        }
    }
    label_at(k, dl, font, size, slot, align, colour, text);
    return slot.y1;
}

} // namespace etude::app::ui
