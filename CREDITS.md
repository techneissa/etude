# Credits

Etude is free software under the GPL-3.0-or-later; see [LICENSE](LICENSE). It is built on the work below.

## Libraries

| Library | Licence |
| --- | --- |
| [SDL3](https://libsdl.org) | zlib |
| SDL3_ttf | zlib |
| [FreeType](https://freetype.org) | FTL or GPL-2.0-or-later |
| [libremidi](https://github.com/celtera/libremidi) | BSD-2-Clause |
| [Dear ImGui](https://github.com/ocornut/imgui) | MIT |
| [pugixml](https://pugixml.org) | MIT |
| [miniz](https://github.com/richgel999/miniz) | MIT |
| [cpp-httplib](https://github.com/yhirose/cpp-httplib) | MIT |
| [QR Code generator](https://github.com/nayuki/QR-Code-generator) | MIT, Project Nayuki |
| [SQLite](https://sqlite.org) | public domain |
| [TinySoundFont](https://github.com/schellingb/TinySoundFont) | MIT |
| [doctest](https://github.com/doctest/doctest) | MIT |
| [Verovio](https://www.verovio.org) (sheet music engraving) | LGPL-3.0, RISM Digital Center; with libmei, pugixml and jsonxx, MIT |
| [lunasvg](https://github.com/sammycage/lunasvg) | MIT |
| plutovg | MIT; plutovg's rasteriser derives from FreeType's, under the FTL |
| [KISS FFT](https://github.com/mborgerding/kissfft) | BSD-3-Clause |
| [Monocypher](https://monocypher.org) | BSD-2-Clause or CC0 |

The licence texts are in [`third_party/licences`](third_party/licences) and, for the fonts and icons, [`third_party/font-licences`](third_party/font-licences); every release carries both.

Sheet music is engraved by Verovio in the Bravura music font, drawn by lunasvg and plutovg. Since Verovio is LGPL-3.0, a binary that includes it is conveyed under the GPL-3.0.

## Fonts and icons

| Font or icon set | Licence |
| --- | --- |
| [Bravura](https://github.com/steinbergmedia/bravura) music font, whose treble clef is also the app icon | OFL, Steinberg Media Technologies GmbH |
| [Atkinson Hyperlegible](https://brailleinstitute.org/freefont), the app's font | OFL, Braille Institute |
| [Noto Music](https://fonts.google.com/noto/specimen/Noto+Music), the flat and sharp signs | OFL |
| [M PLUS 1p](https://fonts.google.com/specimen/M+PLUS+1p), Greek, Cyrillic and Japanese letters | OFL, The M+ Project Authors |
| [Noto Naskh Arabic](https://fonts.google.com/noto/specimen/Noto+Naskh+Arabic), Arabic letters | OFL, The Noto Project Authors |
| [Lucide](https://lucide.dev) icons, also the small icons in the README (`docs-public/icons`, from Lucide 1.55.0) | ISC |
| The hands | drawn in-house |
| The icons that change state morph with a C++ port of the technique of [morphicons](https://github.com/guillermolg00/morphicons) | MIT, Copyright (c) 2026 Guillermo |

## Logos

Shown to name and link to their owners; none is covered by Etude's GPL licence. Files, sources and
terms: [`app/assets/brands/README.md`](app/assets/brands/README.md).

| Logo | Terms |
| --- | --- |
| [Mutopia Project](https://www.mutopiaproject.org): "MutopiaProject logo" by Glen Larsen, from https://www.mutopiaproject.org/images/mutopia-logo.svg | [CC BY-NC-SA 3.0](http://creativecommons.org/licenses/by-nc-sa/3.0/), unchanged |
| [OpenScore](https://github.com/OpenScore), from the picture of its GitHub account | logo of OpenScore, used only to name and link to the source; no stated licence |
| [DCMLab](https://github.com/DCMLab), from the picture of its GitHub account | logo of DCMLab, used only to name and link to the source; no stated licence |
| [HymnWiki](https://www.hymnwiki.org), from https://www.hymnwiki.org/wiki/hymnwiki.png | logo of HymnWiki, used only to name and link to the source; no stated licence |
| [The Session](https://thesession.org), from https://thesession.org/apple-touch-icon.png | logo of The Session, used only to name and link to the site; no stated licence |
| [IMSLP](https://imslp.org), from https://imslp.org/imslp.png | logo of IMSLP, used only to name and link to the site; no stated licence |
| [CPDL](https://www.cpdl.org): "CPDL logo" by Susan Partlan, from https://commons.wikimedia.org/wiki/File:CPDL_logo.png | [CC BY-SA 3.0](http://creativecommons.org/licenses/by-sa/3.0/), unchanged |
| [MuseScore.com](https://musescore.com), from https://commons.wikimedia.org/wiki/File:MuseScore_Logo_2024.svg | marked public domain; a trademark of its owner, used only to name and link to the site |
| GitHub, Buy Me a Coffee | each brand's own terms for its mark |

## Music and sound

| Music or sound | Licence |
| --- | --- |
| Learn melodies transcribed by Etude from public-domain tunes | CC0 |
| Learn melodies from the [Mutopia Project](https://www.mutopiaproject.org), some cut, split into hands or transposed by Etude | public domain |
| Learn melodies from [HymnWiki](https://www.hymnwiki.org) | public domain |
| Piano sound: [FluidR3_GM](https://musescore.org/en/handbook/3/soundfonts-and-sfz-files#list) | MIT, Frank Wen |

Each melody's source and licence is listed in [`app/assets/melodies/manifest.txt`](app/assets/melodies/manifest.txt).
