// SPDX-License-Identifier: GPL-3.0-or-later
// The pictures of the About page: etude's own icon in each of its colours, the two brand marks
// beside its links (the GitHub mark and the Buy Me a Coffee cup) and the logos of the song sources
// and of the sites on Find Songs on the Web (all in app/assets/brands/). Each is decoded once, made as large as the pixels it covers (so it
// is as sharp as the text beside it) into a texture. The GitHub mark is one colour and takes the
// colour it is drawn in; the others are drawn as published.
#pragma once

#include "face_layout.hpp"

#include "etude/icon_colour.hpp"

#include <imgui.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace etude::app::ui {

struct Kit;

enum class Brand : std::uint8_t { GitHub, BuyMeACoffee };

enum class SourceLogo : std::uint8_t {
    Mutopia,
    OpenScore,
    Dcml,
    HymnWiki,
    Session,
    Imslp,
    Cpdl,
    MuseScore
};
inline constexpr std::size_t kSourceLogoCount = 8;

// Where a source's logo is drawn: each place keeps its own texture, since each is a different size.
enum class LogoSlot : std::uint8_t { Row, List, Head };

// Where an app icon is drawn: each place keeps its own texture, since each is a different size.
enum class IconSlot : std::uint8_t { Header, Swatch };

// Area-average downscale of ARGB pixels (alpha-weighted) from `sw` x `sh` to `dw` x `dh`, both
// smaller than the source; a larger target returns the source unchanged. Pure, so a test holds it.
std::vector<std::uint32_t> downscale_argb(const std::vector<std::uint32_t>& src, int sw, int sh,
                                          int dw, int dh);

// Draws `brand` in the square `side` points across, centred on `centre`. `tint` colours the GitHub
// mark only. Nothing is drawn while the icon audit leaves icons out.
void draw_brand(const Kit& k, ImDrawList* dl, Brand brand, ImVec2 centre, float side, ImVec4 tint);
// Draws the app icon in `colour` in the square `side` points across, centred on `centre`, `alpha`
// opaque. Nothing is drawn while the icon audit leaves icons out.
void draw_app_icon(const Kit& k, ImDrawList* dl, etude::IconColour colour, IconSlot slot,
                   ImVec2 centre, float side, float alpha = 1.0f);
// Draws `logo` as large as `box` holds it, keeping its shape, centred. Most are made for a light
// page: the caller puts a white plate behind those (the SVG wordmarks,
// Mutopia's and MuseScore's, are rendered on white themselves). False
// when its file cannot be read (nothing is drawn then); true while the icon audit leaves icons out.
bool draw_source_logo(const Kit& k, ImDrawList* dl, SourceLogo logo, const Box& box, LogoSlot slot);
// Frees the cached textures; call while the renderer is alive.
void release_brands();

} // namespace etude::app::ui
