// SPDX-License-Identifier: GPL-3.0-or-later
#include "sheet_view.hpp"

#include "sheet_view_internal.hpp"

#include "../gfx.hpp"
#include "../touch_device.hpp"
#include "../ui/sections_ui.hpp"
#include "sheet_name_fit.hpp"

#include "etude/arabic_text.hpp"
#include "etude/color.hpp"
#include "etude/hands_present.hpp"
#include "etude/library.hpp"
#include "etude/note_colours.hpp"
#include "etude/screen_layout.hpp"
#include "etude/section_overview.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace etude::app {

namespace {

// Note name text slots kept (one per name and size) before the cache starts again.
constexpr std::size_t kMaxNameSlots = 512;
// A note head's colour ring (the engraver's `rings` picture, sheet_ring_px wide): the hand not
// practised is drawn fainter, as its notes are; once the note is graded the ring fades out in
// `kRingFadeS`, so only the grade's green or amber is left (at once with reduced effects).
// The least a note's colour must contrast with the paper (WCAG), as a hand's ink or, on dark paper,
// as a head's ring; more with High contrast.
constexpr double kPaperContrast = 3.0;
constexpr double kPaperContrastHigh = 4.5;
// Section marks on the sheet: the paper's section ink for the name, soft tinted fill, crisp left
// bar and a light vertical mark behind each cut barline.
constexpr float kSectionFillAlpha = 0.16f;
constexpr float kSectionBorderAlpha = 0.36f;
constexpr float kSectionAccentAlpha = 0.85f;
constexpr float kCutAlpha = 0.38f;
constexpr float kCutWidthSpaces = 0.24f;
constexpr float kCutReachSpaces = 0.5f;

struct FittedSection {
    std::string line1;
    std::string line2;
    float font_px = 0.0f;
    float accent_w = 0.0f;
    float pad_x = 0.0f;
    float pad_y = 0.0f;
    float line_gap = 0.0f;
};

// `piece` with its Arabic letters shaped as it stands alone: a name cut inside a word shows no
// join across the break.
std::string shaped(std::string_view piece) {
    std::string out;
    shape_arabic_into(piece, out);
    return out;
}

// Fits `src` without dropping characters: single line from `full_px` down to `floor_px`, then
// wrapped onto two lines at `floor_px` (at a space when possible, else a UTF-8 boundary). The
// lines come back shaped.
FittedSection fit_section_label(Text& text, std::string_view src, float full_px, float floor_px,
                                float target_badge_w, float max_system_w) {
    auto chrome = [](float px, float& accent_w, float& pad_x, float& pad_y) {
        accent_w = std::max(2.0f, std::round(px * 0.20f));
        pad_x = std::max(4.0f, std::round(px * 0.35f));
        pad_y = std::max(2.0f, std::round(px * 0.14f));
    };
    const int hi = std::max(1, static_cast<int>(std::lround(full_px)));
    const int lo = std::clamp(static_cast<int>(std::lround(floor_px)), 1, hi);
    const std::string whole = shaped(src);
    for (int px_i = hi; px_i >= lo; --px_i) {
        const float px = static_cast<float>(px_i);
        float accent_w = 0.0f;
        float pad_x = 0.0f;
        float pad_y = 0.0f;
        chrome(px, accent_w, pad_x, pad_y);
        if (text.measure(whole, px, true).x + accent_w + 2.0f * pad_x <= target_badge_w) {
            return {whole, {}, px, accent_w, pad_x, pad_y, 0.0f};
        }
    }
    const float px = static_cast<float>(lo);
    float accent_w = 0.0f;
    float pad_x = 0.0f;
    float pad_y = 0.0f;
    chrome(px, accent_w, pad_x, pad_y);
    const float line_gap = std::max(1.0f, std::round(px * 0.12f));
    const float sys_text_limit = std::max(1.0f, max_system_w - accent_w - 2.0f * pad_x);

    std::size_t best_space = std::string_view::npos;
    float best_space_w = 1e9f;
    for (std::size_t i = 1; i + 1 < src.size(); ++i) {
        if (src[i] != ' ') {
            continue;
        }
        const float w = std::max(text.measure(shaped(src.substr(0, i)), px, true).x,
                                 text.measure(shaped(src.substr(i + 1)), px, true).x);
        if (w < best_space_w) {
            best_space_w = w;
            best_space = i;
        }
    }
    if (best_space != std::string_view::npos && best_space_w <= sys_text_limit) {
        return {shaped(src.substr(0, best_space)),
                shaped(src.substr(best_space + 1)),
                px,
                accent_w,
                pad_x,
                pad_y,
                line_gap};
    }

    std::size_t best_cut = std::string_view::npos;
    float best_cut_w = 1e9f;
    for (std::size_t i = 1; i < src.size(); ++i) {
        if ((static_cast<unsigned char>(src[i]) & 0xC0u) == 0x80u) {
            continue;
        }
        const float w = std::max(text.measure(shaped(src.substr(0, i)), px, true).x,
                                 text.measure(shaped(src.substr(i)), px, true).x);
        if (w < best_cut_w) {
            best_cut_w = w;
            best_cut = i;
        }
    }
    if (best_cut != std::string_view::npos) {
        return {shaped(src.substr(0, best_cut)),
                shaped(src.substr(best_cut)),
                px,
                accent_w,
                pad_x,
                pad_y,
                line_gap};
    }
    return {whole, {}, px, accent_w, pad_x, pad_y, 0.0f};
}

// `colour` as chosen, made darker (or lighter) only where it would be faint on the paper.
SDL_FColor on_paper(RGBA colour, const SDL_FColor& paper, bool high_contrast) {
    const auto byte = [](float v) { return static_cast<std::uint8_t>(std::lround(v * 255.0f)); };
    colour.a = 255;
    const RGBA c = lift_to_contrast(colour, {byte(paper.r), byte(paper.g), byte(paper.b), 255},
                                    high_contrast ? kPaperContrastHigh : kPaperContrast);
    return {static_cast<float>(c.r) / 255.0f, static_cast<float>(c.g) / 255.0f,
            static_cast<float>(c.b) / 255.0f, 1.0f};
}

} // namespace

void SheetView::set_helps(const LookSettings& look, float px_per_mm) {
    // Only notes what changed: the names and colours are made when a score shows that needs them
    // (ready_helps), so a look changed on the settings pages costs nothing here.
    if (helps_primed_ && look == helps_look_ && px_per_mm == px_per_mm_) {
        return;
    }
    naming_dirty_ = naming_dirty_ || !helps_primed_ || look.sheet_naming != helps_look_.sheet_naming ||
                    look.sheet_chords != helps_look_.sheet_chords ||
                    look.names_show_octave != helps_look_.names_show_octave ||
                    look.names_spelling != helps_look_.names_spelling ||
                    look.octave_numbering != helps_look_.octave_numbering;
    colours_dirty_ = true;
    if (!helps_primed_ || px_per_mm != px_per_mm_ || look.names_on_sheet != helps_look_.names_on_sheet) {
        ++names_serial_;
    }
    if (!helps_primed_ || px_per_mm != px_per_mm_ ||
        look.sections_on_sheet != helps_look_.sections_on_sheet) {
        ++sections_serial_;
    }
    helps_look_ = look;
    px_per_mm_ = px_per_mm;
    names_on_ = look.names_on_sheet;
    colours_on_ = look.sheet_note_colours && look.sheet_colour_by == SheetColourBy::Note;
    sections_on_ = look.sections_on_sheet;
    fade_played_ = look.sheet_played_fade;
    inks_ = look.sheet_paper == SheetPaper::Dark ? &kDarkInks : &kLightInks;
    hand_ink_.fill(inks_->ink);
    if (look.sheet_note_colours && look.sheet_colour_by == SheetColourBy::Hand) {
        hand_ink_[1] = on_paper(look.right_color, inks_->paper, look.high_contrast);
        hand_ink_[2] = on_paper(look.left_color, inks_->paper, look.high_contrast);
    }
    helps_primed_ = true;
}

void SheetView::set_sections(const SongSections& sections, std::uint32_t revision) {
    if (sections_primed_ && revision == sections_revision_) {
        return;
    }
    sections_primed_ = true;
    sections_revision_ = revision;
    sections_ = sections.sections;
    section_texts_.clear();
    section_texts_.reserve(sections_.size());
    for (const Section& s : sections_) {
        join_split_letters_into(section_label(s), section_texts_.emplace_back());
    }
    ++sections_serial_;
}

void SheetView::ready_helps() {
    if (names_on_ && naming_dirty_) {
        names_.make(helps_look_, text_); // letters or Do Re Mi by the sheet's own choice
        name_slots_.clear();
        symbols_.clear();
        naming_dirty_ = false;
        ++names_serial_;
    }
    if (colours_on_ && colours_dirty_) {
        // The colours Colour by Note gives the blocks, High contrast included.
        LookSettings by_note = helps_look_;
        by_note.color_scheme = ColorScheme::ByPitchClass;
        const NoteColourTable table(by_note);
        // A black key's darker shade would be faint on dark paper.
        const bool dark = helps_look_.sheet_paper == SheetPaper::Dark;
        for (int p = 0; p < 128; ++p) {
            const RGBA c = table.colour(p, 100, Hand::Right);
            note_colour_[static_cast<std::size_t>(p)] =
                dark ? on_paper(c, inks_->paper, helps_look_.high_contrast)
                     : SDL_FColor{static_cast<float>(c.r) / 255.0f, static_cast<float>(c.g) / 255.0f,
                                  static_cast<float>(c.b) / 255.0f, 1.0f};
        }
        colours_dirty_ = false;
    }
}

void SheetView::place_names(Engraving& e) {
    e.names_serial = names_serial_;
    e.sections_serial = 0; // section badges stay clear of the note names placed here
    e.names.assign(e.layout.systems.size(), SheetNames{});
    // The totals are this engraving's, none with names off.
    if (!names_on_) {
        return;
    }
    unit_width_of_mark_.assign(e.layout.marks.size(), 0.0f);
    for (std::size_t m = 0; m < e.layout.marks.size(); ++m) {
        const SheetMark& mk = e.layout.marks[m];
        if (mk.kind == SheetMarkKind::Note && mk.pitch >= 0 && mk.pitch < 128) {
            unit_width_of_mark_[m] = names_.unit_width[static_cast<std::size_t>(mk.pitch)];
        }
    }
    const bool chords = helps_look_.sheet_chords == SheetChords::Symbols;
    const bool flats = helps_look_.names_spelling == NameSpelling::Flats; // settled by the key
    if (name_slots_.size() > kMaxNameSlots) {
        name_slots_.clear(); // made again below for this engraving's names
    }
    for (std::size_t s = 0; s < e.layout.systems.size(); ++s) {
        const SheetSystem& sys = e.layout.systems[s];
        // The names' size on the screen, in the picture drawn at the system's scale (draw()); the
        // slot round the system, in its picture: the staves sit in the middle of it.
        const float scale = name_width_px_ > 0.0f
                                ? sheet_system_scale(sys, e.options.width_px, name_width_px_, name_slot_px_, name_margin_px_)
                                : 1.0f;
        SheetNameStyle st = sheet_name_style(e.options.staff_space_px, scale, px_per_mm_, names_);
        const float half = name_slot_px_ * 0.5f / std::max(0.01f, scale);
        const float mid = (sys.staff_top + sys.staff_bottom) * 0.5f;
        st.top_limit = half > 0.0f ? mid - half : -1e9f;
        st.bottom_limit = half > 0.0f ? mid + half : 1e9f;
        sheet_name_columns(e.layout, static_cast<int>(s), unit_width_of_mark_, chords, name_columns_);
        symbols_.name_columns(name_columns_, flats, names_.line_em, text_);
        SheetNames& out = e.names[s];
        place_sheet_names(e.layout, static_cast<int>(s), name_columns_, unit_width_of_mark_, st, out);
        // Every name's text made now, at the size it draws at, so drawing never makes one.
        for (const SheetName& n : out.names) {
            name_slot(e, n, std::round(n.size * scale / names_.line_em));
        }
    }
}

void SheetView::draw_rings(const Engraving& e, const Picture& pic, int system, float x, float y,
                           float scale) {
    if (pic.rings == nullptr) {
        return;
    }
    const auto& marks = e.marks_of_system[static_cast<std::size_t>(system)];
    const float tw = static_cast<float>(pic.width);
    const float th = static_cast<float>(pic.height);
    const float r = sheet_ring_px(e.options.staff_space_px) + 1.0f; // the ring and its soft edge
    std::size_t q = 0;
    for (const std::uint32_t m : marks) {
        const SheetMark& mk = e.layout.marks[m];
        if (mk.kind != SheetMarkKind::Note || mk.pitch < 0 || mk.pitch > 127 || mk.head.empty() ||
            q * 4 + 4 > vertices_.size() || ring_alpha_[m] <= 0.0f) {
            continue;
        }
        const float x0 = std::max(0.0f, mk.head.x - r);
        const float y0 = std::max(0.0f, mk.head.y - r);
        const float x1 = std::min(tw, mk.head.right() + r);
        const float y1 = std::min(th, mk.head.bottom() + r);
        SDL_FColor c = note_colour_[static_cast<std::size_t>(mk.pitch)];
        c.a = ring_alpha_[m] * (mark_colour_[m] == kOtherHand ? kOtherHandAlpha : 1.0f);
        SDL_Vertex* v = &vertices_[q * 4];
        v[0] = {{x + x0 * scale, y + y0 * scale}, c, {x0 / tw, y0 / th}};
        v[1] = {{x + x1 * scale, y + y0 * scale}, c, {x1 / tw, y0 / th}};
        v[2] = {{x + x1 * scale, y + y1 * scale}, c, {x1 / tw, y1 / th}};
        v[3] = {{x + x0 * scale, y + y1 * scale}, c, {x0 / tw, y1 / th}};
        ++q;
    }
    if (q > 0) {
        gfx::geometry(renderer_, pic.rings, vertices_.data(), static_cast<int>(q * 4),
                      indices_.data(), static_cast<int>(q * 6));
    }
}

TextSlot* SheetView::name_slot(const Engraving& e, const SheetName& n, float px) {
    std::uint32_t id = 0;
    const std::string* text = nullptr;
    if (n.kind == SheetNameKind::Note && n.mark < e.layout.marks.size()) {
        id = static_cast<std::uint32_t>(e.layout.marks[n.mark].pitch);
        text = &names_.text[id];
    } else if (n.kind == SheetNameKind::Symbol && n.symbol >= 0 &&
               static_cast<std::size_t>(n.symbol) < symbols_.text.size()) {
        id = static_cast<std::uint32_t>(n.symbol);
        text = &symbols_.text[id];
    }
    if (text == nullptr || px < 1.0f) {
        return nullptr;
    }
    const int outline = std::max(1, static_cast<int>(std::lround(px * 0.08f)));
    const std::uint32_t key = std::min<std::uint32_t>(static_cast<std::uint32_t>(px), 1023u) | (id << 10) |
                              (static_cast<std::uint32_t>(n.kind) << 30);
    TextSlot& slot = name_slots_[key];
    if (!Text::is_prepared(slot, *text, px, outline)) {
        text_.prepare_exact(slot, *text, px);
        text_.prepare_outline(slot, outline);
    }
    return &slot;
}

void SheetView::draw_names(const Engraving& e, int system, float x, float y, float scale) {
    if (static_cast<std::size_t>(system) >= e.names.size()) {
        return;
    }
    const SheetNames& names = e.names[static_cast<std::size_t>(system)];
    if (names.names.empty()) {
        return;
    }
    for (const SheetName& n : names.names) {
        const float px = std::round(n.size * scale / names_.line_em);
        if (px < 1.0f) {
            continue;
        }
        const std::uint8_t state = mark_colour_[n.mark];
        SDL_FColor ink = fade_played_ && state == kPlayed ? inks_->faded : inks_->ink;
        if (state == kOtherHand) {
            ink.a = kOtherHandAlpha;
        }
        if (n.kind == SheetNameKind::More) {
            // Three quiet dots where names were left out.
            const float dot = std::max(kSheetNameMoreDotMinPx, std::round(n.box.h * scale));
            const float cx = x + (n.box.x + n.box.w * 0.5f) * scale;
            const float top = std::round(y + (n.box.y + n.box.h * 0.5f) * scale - dot * 0.5f);
            const std::array<SDL_FRect, 3> dots{{{std::round(cx - 2.5f * dot), top, dot, dot},
                                                 {std::round(cx - 0.5f * dot), top, dot, dot},
                                                 {std::round(cx + 1.5f * dot), top, dot, dot}}};
            gfx::set_blend(renderer_, SDL_BLENDMODE_BLEND);
            gfx::set_colour(renderer_, ink.r, ink.g, ink.b, ink.a * kSheetNameMoreAlpha);
            gfx::fill_rects(renderer_, dots.data(), static_cast<int>(dots.size()));
            continue;
        }
        TextSlot* found = name_slot(e, n, px);
        if (found == nullptr) {
            continue;
        }
        TextSlot& slot = *found;
        const float top = y + n.box.y * scale + (n.box.h * scale - slot.height) * 0.5f;
        text_.draw_outlined(slot, std::round(x + (n.box.x + n.box.w * 0.5f) * scale),
                            std::round(top), Align::Centre, ink, inks_->paper);
    }
}

void SheetView::place_sections(Engraving& e, int active_run) {
    e.sections_serial = sections_serial_;
    e.sections_run = active_run;
    e.sections_repeat_conflict = false;
    e.sections.assign(e.layout.systems.size(), SystemSections{});
    section_slots_.clear();
    if (!sections_on_ || sections_.empty() || song_ == nullptr) {
        return;
    }
    sheet_section_anchors(e.layout, e.map, song_->song, sections_, active_run, section_anchors_,
                          &e.sections_repeat_conflict);
    if (section_anchors_.empty()) {
        return;
    }
    struct Prepared {
        std::size_t section = 0;
        float accent_w = 0.0f;
        float pad_x = 0.0f;
        float line_gap = 0.0f;
        std::uint32_t slot_index = kNoSectionSlot;
        std::uint32_t slot2_index = kNoSectionSlot;
    };
    std::vector<SheetSectionLabel> labels;
    std::vector<Prepared> prepared;
    std::vector<SheetSectionPlacement> placements;
    std::size_t idx = 0;
    while (idx < section_anchors_.size()) {
        const int s = section_anchors_[idx].system;
        const std::size_t end = [&] {
            std::size_t j = idx;
            while (j < section_anchors_.size() && section_anchors_[j].system == s) {
                ++j;
            }
            return j;
        }();
        if (s < 0 || static_cast<std::size_t>(s) >= e.layout.systems.size()) {
            idx = end;
            continue;
        }
        const SheetSystem& sys = e.layout.systems[static_cast<std::size_t>(s)];
        const float scale = name_width_px_ > 0.0f
                                ? sheet_system_scale(sys, e.options.width_px, name_width_px_,
                                                     name_slot_px_, name_margin_px_)
                                : 1.0f;
        const float safe_scale = std::max(0.01f, scale);
        SheetNameStyle st = sheet_name_style(e.options.staff_space_px, scale, px_per_mm_, names_);
        const float half = name_slot_px_ * 0.5f / safe_scale;
        const float mid = (sys.staff_top + sys.staff_bottom) * 0.5f;
        // System 0 has the paper's top margin directly above its slot; later systems stay inside
        // their own slot so no badge enters the system above.
        const float extra = s == 0 ? name_margin_px_ * 0.75f / safe_scale : 0.0f;
        st.top_limit = half > 0.0f ? mid - half - extra : -1e9f;
        st.bottom_limit = half > 0.0f ? mid + half : 1e9f;
        const float full_px = sheet_name_font_px(e.options.staff_space_px * safe_scale, px_per_mm_);
        const float floor_px = sheet_name_floor_px(full_px, px_per_mm_);
        const float sys_w_px = std::max(1.0f, sys.width * safe_scale);
        const float min_span_px = std::min(sys_w_px, full_px * 6.0f);
        labels.clear();
        prepared.clear();
        SystemSections& sys_out = e.sections[static_cast<std::size_t>(s)];
        for (std::size_t k = idx; k < end; ++k) {
            const SheetSectionAnchor& a = section_anchors_[k];
            if (a.has_cut) {
                sys_out.cuts.push_back({a.section, a.x});
            }
            if (a.section >= section_texts_.size() || section_texts_[a.section].empty()) {
                continue;
            }
            // Room up to the next section badge on this system, or to the system's right edge.
            // Two cuts closer than `min_span_px` (such as two in one bar) look past each other so
            // short words do not break mid-word; place_sheet_sections keeps them apart.
            float next_x = sys.width;
            for (std::size_t m = k + 1; m < end; ++m) {
                const SheetSectionAnchor& nxt = section_anchors_[m];
                if (nxt.section >= section_texts_.size() || section_texts_[nxt.section].empty()) {
                    continue;
                }
                const float span_px = (nxt.x - a.x - st.gap) * safe_scale;
                if (span_px >= min_span_px) {
                    next_x = nxt.x - st.gap;
                    break;
                }
            }
            const float room_px = (next_x - a.x) * safe_scale;
            const float target_badge_w = std::min(sys_w_px, std::max(room_px, min_span_px));
            const FittedSection fit = fit_section_label(text_, section_texts_[a.section], full_px,
                                                        floor_px, target_badge_w, sys_w_px);
            const auto slot_index = static_cast<std::uint32_t>(section_slots_.size());
            TextSlot& slot1 = section_slots_.emplace_back();
            text_.prepare_exact(slot1, fit.line1, fit.font_px, true);
            std::uint32_t slot2_index = kNoSectionSlot;
            float text_w = slot1.width;
            float text_h = slot1.height;
            if (!fit.line2.empty()) {
                slot2_index = static_cast<std::uint32_t>(section_slots_.size());
                TextSlot& slot2 = section_slots_.emplace_back();
                text_.prepare_exact(slot2, fit.line2, fit.font_px, true);
                text_w = std::max(slot1.width, slot2.width);
                text_h = slot1.height + fit.line_gap + slot2.height;
            }
            const float badge_w = (text_w + fit.accent_w + 2.0f * fit.pad_x) / safe_scale;
            const float badge_h = (text_h + 2.0f * fit.pad_y) / safe_scale;
            labels.push_back({a.section, a.x, next_x, badge_w, badge_h});
            prepared.push_back(
                {a.section, fit.accent_w, fit.pad_x, fit.line_gap, slot_index, slot2_index});
        }
        const std::span<const SheetName> note_names =
            static_cast<std::size_t>(s) < e.names.size() ? std::span<const SheetName>(e.names[static_cast<std::size_t>(s)].names)
                                                         : std::span<const SheetName>{};
        place_sheet_sections(e.layout, s, labels, note_names, st, placements);
        for (const SheetSectionPlacement& p : placements) {
            for (const Prepared& meta : prepared) {
                if (meta.section == p.section) {
                    sys_out.badges.push_back({p.section, p.box, meta.accent_w, meta.pad_x,
                                              meta.line_gap, meta.slot_index, meta.slot2_index});
                    break;
                }
            }
        }
        idx = end;
    }
}

void SheetView::draw_section_cuts(const Engraving& e, int system, float x, float y, float scale) {
    if (static_cast<std::size_t>(system) >= e.sections.size()) {
        return;
    }
    const auto& cuts = e.sections[static_cast<std::size_t>(system)].cuts;
    if (cuts.empty()) {
        return;
    }
    const SheetSystem& sys = e.layout.systems[static_cast<std::size_t>(system)];
    const float space = e.options.staff_space_px * scale;
    const float w = std::max(2.0f, std::round(kCutWidthSpaces * space));
    const float top = std::round(y + sys.staff_top * scale - kCutReachSpaces * space);
    const float bottom = std::round(y + sys.staff_bottom * scale + kCutReachSpaces * space);
    gfx::set_blend(renderer_, SDL_BLENDMODE_BLEND);
    for (const SectionCut& cut : cuts) {
        const ImVec4 tint = ui::band_tint(cut.section);
        const float shade = inks_->section_shade;
        gfx::set_colour(renderer_, tint.x * shade, tint.y * shade, tint.z * shade, kCutAlpha);
        const float cx = std::round(x + cut.x * scale - w * 0.5f);
        gfx::fill_rect(renderer_, {cx, top, w, bottom - top});
    }
}

void SheetView::draw_sections(const Engraving& e, int system, float x, float y, float scale) {
    if (static_cast<std::size_t>(system) >= e.sections.size()) {
        return;
    }
    const auto& badges = e.sections[static_cast<std::size_t>(system)].badges;
    if (badges.empty()) {
        return;
    }
    gfx::set_blend(renderer_, SDL_BLENDMODE_BLEND);
    for (const SectionBadge& b : badges) {
        if (b.slot_index >= section_slots_.size()) {
            continue;
        }
        TextSlot& slot = section_slots_[b.slot_index];
        const float bx = std::round(x + b.box.x * scale);
        const float by = std::round(y + b.box.y * scale);
        const float bw = std::round(b.box.w * scale);
        const float bh = std::round(b.box.h * scale);
        const ImVec4 tint = ui::band_tint(b.section);
        const float dr = tint.x * inks_->section_shade;
        const float dg = tint.y * inks_->section_shade;
        const float db = tint.z * inks_->section_shade;
        gfx::set_colour(renderer_, tint.x, tint.y, tint.z, kSectionFillAlpha);
        gfx::fill_rect(renderer_, {bx, by, bw, bh});
        gfx::set_colour(renderer_, dr, dg, db, kSectionBorderAlpha);
        const std::array<SDL_FRect, 3> border{{
            {bx, by, bw, 1.0f},
            {bx, by + bh - 1.0f, bw, 1.0f},
            {bx + bw - 1.0f, by, 1.0f, bh},
        }};
        gfx::fill_rects(renderer_, border.data(), static_cast<int>(border.size()));
        gfx::set_colour(renderer_, dr, dg, db, kSectionAccentAlpha);
        gfx::fill_rect(renderer_, {bx, by, b.accent_w, bh});
        const float tx = std::round(bx + b.accent_w + b.pad_x);
        if (b.slot2_index < section_slots_.size()) {
            TextSlot& slot2 = section_slots_[b.slot2_index];
            const float total_h = slot.height + b.line_gap + slot2.height;
            const float ty1 = std::round(by + (bh - total_h) * 0.5f);
            const float ty2 = std::round(ty1 + slot.height + b.line_gap);
            text_.draw(slot, tx, ty1, Align::Left, inks_->section);
            text_.draw(slot2, tx, ty2, Align::Left, inks_->section);
        } else {
            const float ty = std::round(by + (bh - slot.height) * 0.5f);
            text_.draw(slot, tx, ty, Align::Left, inks_->section);
        }
    }
}

SheetView::~SheetView() {
    drop_upload();
    drop_pictures(front_);
    drop_pictures(back_);
}

} // namespace etude::app
