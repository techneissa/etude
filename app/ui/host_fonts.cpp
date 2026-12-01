// SPDX-License-Identifier: GPL-3.0-or-later
#include "host_fonts.hpp"

#include "../music_font.hpp"
#include "kit_core.hpp"
#include "kit_text.hpp"

#include <SDL3/SDL_render.h>
#include <imgui.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <span>

namespace etude::app {

// Generated from the font files by cmake/EmbedFile.cmake.
std::span<const unsigned char> embedded_font();
std::span<const unsigned char> embedded_font_regular();
std::span<const unsigned char> embedded_icons();
std::span<const unsigned char> embedded_font_script();
std::span<const unsigned char> embedded_font_arabic();

namespace ui {

void add_ui_fonts(Kit& kit) {
    ImGuiIO& io = ImGui::GetIO();
    // Glyphs are rasterised as they are first drawn and the atlas grows for them. ImGui lets it
    // reach 8192 a side; it stays within what the renderer takes, and never over 4096, which the
    // Pi's GPU takes. A full atlas drops the glyphs no longer drawn.
    constexpr std::int64_t kAtlasMaxPx = 4096;
    const std::int64_t gpu_px = SDL_GetNumberProperty(SDL_GetRendererProperties(kit.renderer),
                                                      SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 0);
    const std::int64_t most_px =
        gpu_px > 0 ? std::min<std::int64_t>(gpu_px, kAtlasMaxPx) : kAtlasMaxPx;
    const auto side = static_cast<int>(std::bit_floor(static_cast<std::uint32_t>(most_px)));
    io.Fonts->TexMaxWidth = side;
    io.Fonts->TexMaxHeight = side;
    // Whatever was measured so far was measured in other fonts (or none): the kit's stores of
    // widths, ink and fitted lines start again here and once more when the fonts are all in.
    forget_fonts();
    // Each text font gets the icon font merged in, so a string can mix words and icons, and the
    // music font for the two signs Atkinson lacks: ♭ (U+266D) and ♯ (U+266F), written by every
    // note, chord and key name. Each is its own source so each can be drawn at the size that stands
    // it beside Atkinson's capitals: the flat is small in its font, the sharp tall. Last come the
    // fonts for song names: the script font for Greek, Cyrillic and Japanese, then the Arabic one.
    // Atkinson's own four Greek letters are left out, so a Greek word is in one face.
    static const ImWchar kGreek[] = {0x0370, 0x03FF, 0};
    // The ranges the music font does not give: everything but the one sign.
    static const ImWchar kNotFlat[] = {1, 0x266C, 0x266E, 0xFFFF, 0};
    static const ImWchar kNotSharp[] = {1, 0x266E, 0x2670, 0xFFFF, 0};
    // The sharp hangs a quarter em below the baseline in its font: lifted so it stands on it. A
    // glyph offset is in pixels at the first source's `SizePixels` and scales with the size drawn,
    // so the text font names a reference size (every size is pushed explicitly).
    constexpr float kReferencePx = 16.0f;
    constexpr float kSharpLiftPx = 3.2f;
    constexpr float kSignWeight = 1.2f;
    // The script font's capitals and small letters (0.73, 0.52 of its em) stand beside Atkinson's
    // (0.67, 0.50) at 0.93 of the text's em. ImGui sizes a font by its line, 1.395 em in the script
    // font and 1.24 in Atkinson, and puts it on Atkinson's baseline.
    constexpr float kScriptScale = 0.93f * 1.395f / 1.24f;
    // The same for the Arabic font, drawn at 1.12 of the text's em: Naskh's low letters are small
    // beside Atkinson's. Its line is 1.703 em.
    constexpr float kArabicScale = 1.12f * 1.703f / 1.24f;
    const auto add = [&io](std::span<const unsigned char> data, bool merge,
                           const ImWchar* exclude = nullptr, float scale = 1.0f,
                           float lift_px = 0.0f) {
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false; // the bytes are compiled into the program
        cfg.MergeMode = merge;
        cfg.GlyphExcludeRanges = exclude;
        cfg.ExtraSizeScale = scale;
        cfg.GlyphOffset.y = -lift_px;
        if (merge && exclude != nullptr) { // a sign
            // The signs are thin strokes: no oversampling (it smears them sideways) and a little
            // more weight.
            cfg.OversampleH = 1;
            cfg.OversampleV = 1;
            cfg.RasterizerMultiply = kSignWeight;
        }
        return io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data.data()),
                                              static_cast<int>(data.size()),
                                              merge && lift_px == 0.0f ? 0.0f : kReferencePx, &cfg);
    };
    const auto add_text = [&add](std::span<const unsigned char> data) {
        ImFont* font = add(data, false, kGreek);
        add(embedded_icons(), true);
        add(music_font(), true, kNotFlat, kFlatSignScale);
        add(music_font(), true, kNotSharp, kSharpSignScale, kSharpLiftPx);
        add(embedded_font_script(), true, nullptr, kScriptScale);
        add(embedded_font_arabic(), true, nullptr, kArabicScale);
        return font;
    };
    kit.regular = add_text(embedded_font_regular());
    kit.bold = add_text(embedded_font());
    // The music font alone, with the three signs the title medals' emblems use: the quarter note, the
    // beamed eighth notes and the treble clef (drawn by ui/medal_emblem.cpp).
    static const ImWchar kEmblemGlyphs[] = {0x2669, 0x2669, 0x266B, 0x266B, 0x1D11E, 0x1D11E, 0};
    ImFontConfig emblem;
    emblem.FontDataOwnedByAtlas = false;
    emblem.GlyphRanges = kEmblemGlyphs;
    emblem.OversampleH = 1;
    emblem.OversampleV = 1;
    const std::span<const unsigned char> music = music_font();
    kit.music = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(music.data()),
                                                      static_cast<int>(music.size()), kReferencePx, &emblem);
    forget_fonts();
}

} // namespace ui
} // namespace etude::app
