// SPDX-License-Identifier: GPL-3.0-or-later
#include "library_screen.hpp"

#include "library_screen_shared.hpp"

#include "../sheet/sheet_preview.hpp"
#include "about_port.hpp"
#include "icon_audit.hpp"
#include "icons.hpp"
#include "kit_buttons.hpp"
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_scroll.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "kit_tip.hpp"
#include "preview.hpp"
#include "settings_catalogue.hpp"
#include "tokens.hpp"
#include "tokens_library.hpp"

#include "etude/level_stars.hpp"
#include "etude/tap_rule.hpp"
#include "etude/unit_format.hpp"

#include <imgui_internal.h> // BringWindowToDisplayFront, the IME request

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string_view>
#include <unordered_map>

namespace etude::app::ui {

using namespace lib_shared;

void LibraryScreen::draw_get_details(Kit& k, UiModel& model, LibraryPort& port, const Box& area) {
    const CatalogueSnapshot* snap = port.catalogue_songs();
    if (snap == nullptr || get_entry_ >= snap->entries.size()) {
        over_ = Over::None;
        return;
    }
    if (!previewing_) {
        previewing_ = true;
        port.request_catalogue_preview(get_entry_);
    }
    const etude::CatalogueEntry& e = snap->entries[get_entry_];
    const CatalogueInfo& info = catalogue_info(e.source);
    // The card is the preview: large, growing with the window.
    const float margin = k.s(lib_tok::kSidePad);
    const float w = std::min(area.w() - 2.0f * margin,
                             std::max(k.s(lib_tok::kDetailsW), area.w() * lib_tok::kGetCardShareW));
    const float h = std::min(area.h() - 2.0f * margin,
                             std::max(k.s(lib_tok::kDetailsH), area.h() * lib_tok::kGetCardShareH));
    // On whole pixels, so the icons on it sit centred.
    const float x = std::floor(area.cx() - w * 0.5f);
    const float y = std::floor(area.y0 + std::max(margin, (area.h() - h) * 0.5f));
    const float pad = k.s(tok::kS4);
    const float hit = k.s(tok::kHit);
    const float gap = k.s(tok::kS2);
    const float title_size = k.s(tok::kTitle);
    const float label = k.s(tok::kLabel);
    const float caption = k.s(tok::kCaption);
    const float radius = k.s(tok::kRadiusSheet);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    sheet_card(k, dl, {x, y}, {x + w, y + h}, radius, kScreenBg);
    k.toast_avoid({x, y, w, h});

    // The bands the preview leaves clear: the title's at the top (the notes start under it), the
    // controls' above the keys (the notes reach it as they reach the keys).
    trim_wrapped_lines(); // no line from it is held here
    const std::vector<std::string>& lines = wrapped_lines(
        k.bold, title_size, e.title, w - 2.0f * pad - hit, w - 2.0f * pad - hit - gap);
    by_line_.assign(e.composer.empty() ? std::string_view("Composer not known")
                                       : std::string_view(e.composer));
    if (!e.detail.empty()) {
        by_line_ += " \xC2\xB7 ";
        by_line_ += e.detail;
    }
    const std::vector<std::string>& by_lines =
        wrapped_lines(k.regular, label, by_line_, w - 2.0f * pad - hit);
    from_line_.assign("From ");
    from_line_ += info.name;
    from_line_ += " \xC2\xB7 ";
    from_line_ += e.licence;
    const std::vector<std::string>& from_lines =
        wrapped_lines(k.regular, caption, from_line_, w - 2.0f * pad);
    // The credit is shown whole, on as many lines as it needs.
    credit_line_.clear();
    if (!e.credit.empty()) {
        credit_line_ = "Credit: ";
        credit_line_ += e.credit;
    }
    const std::string& credit = credit_line_;
    const float credit_h =
        credit.empty()
            ? 0.0f
            : wrapped_height(k, w - 2.0f * pad, caption, credit.c_str()) + caption * 0.4f;
    const float top_band = pad + title_size * 1.25f * static_cast<float>(lines.size()) +
                           label * 1.4f * static_cast<float>(by_lines.size()) +
                           caption * 1.4f * static_cast<float>(from_lines.size()) + credit_h + gap;
    const float bottom_band = hit + 2.0f * gap;
    const ImVec2 pa{x, y + top_band};
    const ImVec2 pb{x + w, y + h};

    // The preview: falling notes over the keys, or the sheet music; a line while the song comes.
    const CatalogueFile file = port.catalogue_file(get_entry_);
    const SongOpening* opening = port.preview();
    float band_top = pb.y - bottom_band;
    const auto centred = [&](std::string_view line, ImVec4 colour) {
        label_lines(k, dl, k.regular, label, {x + pad, pa.y, x + w - pad, band_top},
                    LabelAlign::Centre, colour,
                    wrapped_lines(k.regular, label, line, w - 2.0f * pad));
    };
    if (opening == nullptr || k.library_preview == nullptr) {
        FitText waiting;
        if (file_busy(file)) {
            if (file.progress > 0.0f) {
                waiting.format("Fetching the song\xE2\x80\xA6 %d%%",
                               static_cast<int>(std::lround(file.progress * 100.0f)));
            } else {
                waiting.assign("Fetching the song\xE2\x80\xA6");
            }
        } else if (file.state == CatalogueFile::State::Failed) {
            waiting.assign(port.catalogue_file_reason(get_entry_));
        } else if (port.preview_failed()) {
            waiting.assign("No notes to show");
        } else {
            waiting.assign("Loading preview\xE2\x80\xA6");
        }
        centred(waiting.view(), col::kText2);
    } else {
        LivePreview& lp = *k.library_preview;
        lp.set_opening(opening, port.preview_keys(), port.preview_serial());
        if (preview_sheet_ && k.library_sheet != nullptr) {
            const double t = lp.run_opening(k.now);
            SheetPreview& sheet = *k.library_sheet;
            const ImVec2 sa{x + pad, pa.y};
            const ImVec2 sb{x + w - pad, band_top};
            const float space = std::clamp((sb.y - sa.y) / lib_tok::kPreviewSheetSpaces,
                                           k.s(lib_tok::kPreviewSheetLeastSpace),
                                           k.s(lib_tok::kPreviewSheetMostSpace));
            sheet.want(port.preview_song(), (sb.x - sa.x - 2.0f * gap) * k.fb_scale,
                       space * k.fb_scale);
            sheet.update();
            audit::live(sa, sb);
            sheet.draw(dl, sa, sb, t, k.s(tok::kRadiusMd), 1.0f / k.fb_scale);
            if (sheet.status() == SheetPreview::Status::NoSheet) {
                FitText why;
                why.format("No sheet music: %.*s", static_cast<int>(sheet.reason().size()),
                           sheet.reason().data());
                centred(why.view(), ImVec4{0.25f, 0.25f, 0.28f, 1.0f});
            } else if (sheet.status() != SheetPreview::Status::Ready) {
                centred("Engraving the score\xE2\x80\xA6", ImVec4{0.25f, 0.25f, 0.28f, 1.0f});
            }
        } else {
            band_top = lp.draw_banded(k, model.look, pa, pb, bottom_band, radius);
        }
        for (const LivePreview::Struck& s : lp.struck()) {
            if (preview_sound_ || s.velocity == 0) {
                port.preview_note(s.key, s.velocity);
            }
        }
        lp.clear_struck();
    }
    // Soft shades behind the words and the controls, fading into the preview.
    {
        const ImU32 dark = u32(ImVec4{kScreenBg.x, kScreenBg.y, kScreenBg.z, 0.9f});
        const ImU32 clear = u32(ImVec4{kScreenBg.x, kScreenBg.y, kScreenBg.z, 0.0f});
        const float fade = k.s(tok::kS4);
        if (!preview_sheet_) {
            dl->AddRectFilledMultiColor({x + radius * 0.5f, pa.y},
                                        {x + w - radius * 0.5f, pa.y + fade}, dark, dark, clear,
                                        clear);
        }
        dl->AddRectFilledMultiColor({x, band_top}, {x + w, band_top + bottom_band * 0.5f}, clear,
                                    clear, dark, dark);
        dl->AddRectFilled({x, band_top + bottom_band * 0.5f}, {x + w, band_top + bottom_band}, dark);
    }

    // The top: the title, the composer, where it is from and its licence (and the credit); close.
    float cy = y + pad;
    const float tx = x + pad;
    const float text_r = x + w - pad;
    for (const std::string& line : lines) {
        label_at(k, dl, k.bold, title_size, {tx, cy, text_r - hit, cy + title_size * 1.25f},
                 LabelAlign::Left, col::kText, line.c_str());
        cy += title_size * 1.25f;
    }
    {
        for (const std::string& line : by_lines) {
            label_at(k, dl, k.regular, label, {tx, cy, text_r - hit, cy + label * 1.4f},
                     LabelAlign::Left, col::kText2, line.c_str());
            cy += label * 1.4f;
        }
        for (const std::string& line : from_lines) {
            label_at(k, dl, k.regular, caption, {tx, cy, text_r, cy + caption * 1.4f},
                     LabelAlign::Left, col::kText3, line.c_str());
            cy += caption * 1.4f;
        }
        if (!credit.empty()) {
            wrapped_text(k, dl, {tx, cy + caption * 0.2f}, w - 2.0f * pad, caption, col::kText3,
                         credit.c_str());
        }
    }
    if (round_button(k, "##get-close", icon::kClose,
                     {x + w - gap - hit * 0.5f, y + gap + hit * 0.5f}, false, Idle::Fill)) {
        over_ = Over::None;
        return;
    }

    // The band above the keys: Download (its progress, a cancel, a retry) or Play once the song is
    // in the library, and Credits, at the left; the sound and the sheet music at the right.
    const float by = band_top + gap;
    const float right_x = x + w - pad;
    const ImVec2 sheet_c{right_x - hit * 0.5f, by + hit * 0.5f};
    const ImVec2 sound_c{sheet_c.x - hit - gap, sheet_c.y};
    if (round_button(k, "##details-sheet", lib_icon::kSheet, sheet_c, preview_sheet_, Idle::Fill)) {
        preview_sheet_ = !preview_sheet_;
    }
    long_press_tip(k, preview_sheet_ ? "Falling notes" : "Sheet music");
    if (round_button(k, "##details-sound", preview_sound_ ? icon::kSoundBoth : icon::kMute, sound_c,
                     preview_sound_, Idle::Fill)) {
        preview_sound_ = !preview_sound_;
        if (!preview_sound_ && k.library_preview != nullptr) {
            const std::bitset<128>& on = k.library_preview->sounding();
            for (std::size_t key = 0; key < on.size(); ++key) {
                if (on.test(key)) {
                    port.preview_note(static_cast<std::uint8_t>(key), 0);
                }
            }
        }
    }
    long_press_tip(k, preview_sound_ ? "Sound off" : "Sound on");
    const float controls_right = sound_c.x - hit * 0.5f - gap;
    {
        const std::optional<std::size_t> have = port.downloaded_song(get_entry_);
        const bool busy = file_busy(file) && file.keep;
        const bool failed = file.state == CatalogueFile::State::Failed;
        const bool adding = !have && file.state == CatalogueFile::State::Kept;
        FitText words;
        const char* glyph_text = icon::kLoad;
        if (have) {
            words.assign("Play");
            glyph_text = icon::kPlay;
        } else if (busy) {
            if (file.progress >= 0.0f) {
                words.format("Cancel %d%%", static_cast<int>(std::lround(file.progress * 100.0f)));
            } else {
                words.assign("Cancel");
            }
            glyph_text = icon::kClose;
        } else if (adding) {
            words.assign("Adding\xE2\x80\xA6");
        } else if (failed && file.keep) {
            words.assign("Try again");
            glyph_text = icon::kReset;
        } else {
            words.assign("Download");
        }
        const float bw = std::min(controls_right - tx,
                                  std::max(k.s(lib_tok::kPopoverW) * 0.5f,
                                           chip_width(k, glyph_text, words.view(), nullptr) +
                                               2.0f * k.s(tok::kS3)));
        if (action_button(k, "##get-download", glyph_text, words.c_str(), {tx, by}, {bw, hit},
                          !adding && (have || !file.unreadable), !busy)) {
            if (have) {
                port.open(*have);
                over_ = Over::None;
                return;
            }
            if (busy) {
                port.cancel_download(get_entry_);
            } else {
                port.download(get_entry_);
            }
        }
        if (busy) {
            const float bar = k.s(lib_tok::kGetProgress);
            const float r = k.s(tok::kRadiusControl);
            dl->AddRectFilled({tx + r, by + hit - bar}, {tx + bw - r, by + hit}, u32(kTrack),
                              bar * 0.5f);
            if (file.progress > 0.0f) {
                dl->AddRectFilled(
                    {tx + r, by + hit - bar},
                    {tx + r + (bw - 2.0f * r) * std::min(file.progress, 1.0f), by + hit},
                    u32(col::kAccent), bar * 0.5f);
            }
        }
        float bx = tx + bw + gap;
        // Credits: in words where they fit, else its icon.
        const float cw_words = chip_width(k, lib_icon::kInfo, "Credits", nullptr);
        const bool words_fit = bx + cw_words <= controls_right;
        const float cw = words_fit ? cw_words : hit;
        if (bx + cw <= controls_right) {
            if (text_chip(k, "##get-about", lib_icon::kInfo, words_fit ? "Credits" : "", nullptr,
                          {bx, by}, cw, false)) {
                credits_back_ = Over::Get;
                over_ = Over::Credits;
                return;
            }
            long_press_tip(k, "Credits");
            bx += cw + gap;
        }
        // An unreadable score's reason already stands where its preview would.
        if (failed && !file.unreadable && bx < controls_right) {
            // Beside the buttons, in their row's height: stepped down before it wraps.
            const SteppedLines why =
                stepped_lines(k.regular, caption, k.s(tok::kMark),
                              port.catalogue_file_reason(get_entry_), controls_right - bx);
            label_lines(k, dl, k.regular, why.size, {bx, by, controls_right, by + hit},
                        LabelAlign::Left, col::kWarning, *why.lines);
        }
    }
}

void LibraryScreen::draw_credits(Kit& k, UiModel& model, LibraryPort& port, const Box& area) {
    const float margin = k.s(lib_tok::kSidePad);
    const float w = std::min(k.s(lib_tok::kCreditsW), area.w() - 2.0f * margin);
    const float pad = k.s(tok::kS5);
    const float hit = k.s(tok::kHit);
    const float gap = k.s(tok::kS2);
    const float body = k.s(tok::kBody);
    const float label = k.s(tok::kLabel);
    const float caption = k.s(tok::kCaption);
    const float inner = w - 2.0f * pad;
    // Each catalogue: its name and how it stands, its licence and credit, what it is, each on as
    // many lines as it needs.
    const auto licence_line = [](const CatalogueInfo& info) {
        FitText lic;
        lic.assign(info.licence);
        if (!info.credit.empty()) {
            lic.append(" \xC2\xB7 Credit: ");
            lic.append(info.credit);
        }
        return lic;
    };
    const auto licence_h = [&](const CatalogueInfo& info) {
        return wrapped_height(k, inner, label, licence_line(info).c_str()) + label * 0.4f;
    };
    const auto about_h = [&](const CatalogueInfo& info) {
        return wrapped_height(k, inner, caption, info.about.data()) + caption * 0.4f;
    };
    // The name's tag and, beside it, how the catalogue stands, on as many lines as it takes.
    const auto tag_name = [&](const CatalogueInfo& info) -> const std::vector<std::string>& {
        return wrapped_lines(k.regular, caption, info.name,
                             inner - 2.0f * k.s(lib_tok::kGetTagPadX));
    };
    const auto status_lines = [&](const CatalogueInfo& info) -> const std::vector<std::string>& {
        const CatalogueIndexState& st = port.catalogue_state(info.id);
        FitText made;
        std::string_view words;
        switch (st.kind) {
        case CatalogueIndexState::Kind::Ready:
            made.format("%zu songs", st.songs);
            words = made.view();
            break;
        case CatalogueIndexState::Kind::Fetching:
            made.format("Reading its listing\xE2\x80\xA6 %zu", st.songs);
            words = made.view();
            break;
        case CatalogueIndexState::Kind::Failed:
            words = st.reason;
            break;
        case CatalogueIndexState::Kind::Reading:
            words = "Reading\xE2\x80\xA6";
            break;
        case CatalogueIndexState::Kind::None:
            words = model.app.get_songs_online ? "Not read yet" : "Offline";
            break;
        }
        const float room = inner - source_tag_size(k, tag_name(info)).x - k.s(tok::kS3);
        return wrapped_lines(k.regular, caption, words, room);
    };
    const auto head_h = [&](const CatalogueInfo& info) {
        const std::size_t more = std::max<std::size_t>(status_lines(info).size(), 1) - 1;
        return body * 1.4f + lines_height(caption, more);
    };
    const auto block_h = [&](const CatalogueInfo& info) {
        return head_h(info) + licence_h(info) + about_h(info) + k.s(tok::kS4);
    };
    trim_wrapped_lines();
    float blocks = 0.0f;
    for (const CatalogueInfo& info : catalogue_infos()) {
        blocks += info.enabled ? block_h(info) : 0.0f;
    }
    // After the catalogues: "Support them", then the online switch and what it does.
    const char* note = model.app.get_songs_online
                           ? "On: the app reaches these sites alone, when you search"
                           : "Off: nothing is fetched; saved listings are still searched";
    const float note_h =
        caption * 1.6f + lines_height(caption, wrapped_count(k.regular, caption, note, inner) - 1);
    const float content = hit + gap + blocks + 2.0f * hit + gap + note_h;
    const float h = std::min(area.h() - 2.0f * margin, content + 2.0f * pad);
    // On whole pixels, so the icons on it sit centred.
    const float x = std::floor(area.cx() - w * 0.5f);
    const float y = std::floor(area.y0 + std::max(margin, (area.h() - h) * 0.5f));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    sheet_card(k, dl, {x, y}, {x + w, y + h}, k.s(tok::kRadiusSheet), col::kSurface);
    k.toast_avoid({x, y, w, h});
    const float title_size = k.s(tok::kTitle);
    label_at(k, dl, k.bold, title_size, {x + pad, y + pad - gap, x + w - hit, y + pad - gap + hit},
             LabelAlign::Left, col::kText, "Free song catalogues");
    if (round_button(k, "##credits-close", icon::kClose,
                     {x + w - k.s(tok::kS2) - hit * 0.5f, y + k.s(tok::kS2) + hit * 0.5f}, false,
                     Idle::Fill)) {
        over_ = credits_back_;
        return;
    }
    // What does not fit scrolls.
    const float top = y + pad + hit;
    ImGui::SetCursorScreenPos({x, top});
    ImGui::BeginChild("##credits-list", {w, y + h - pad * 0.5f - top}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    ImDrawList* cdl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();
    const float scroll = ImGui::GetScrollY();
    float cy = origin.y + gap - scroll;
    const float tx = origin.x + pad;
    for (const CatalogueInfo& info : catalogue_infos()) {
        if (!info.enabled) {
            continue;
        }
        const std::vector<std::string>& name = tag_name(info);
        const ImVec2 tag = source_tag_size(k, name);
        const Box name_line{tx, cy, tx + inner, cy + body * 1.4f};
        source_tag(k, cdl, {tx, std::round(name_line.cy() - tag.y * 0.5f)}, name, info.id);
        const bool failed = port.catalogue_state(info.id).kind == CatalogueIndexState::Kind::Failed;
        float sy = name_line.cy() - lines_height(caption, 1) * 0.5f; // its first line by the tag
        text_lines(k, cdl, k.regular, caption, tx + tag.x + k.s(tok::kS3), tx + inner, sy,
                   failed ? col::kWarning : col::kText2, status_lines(info));
        cy += head_h(info);
        wrapped_text(k, cdl, {tx, cy + label * 0.2f}, inner, label, col::kText2,
                     licence_line(info).c_str());
        cy += licence_h(info);
        wrapped_text(k, cdl, {tx, cy + caption * 0.2f}, inner, caption, col::kText2,
                     info.about.data()); // a literal, so it ends with a NUL
        cy += about_h(info) + k.s(tok::kS4);
    }
    // The way to Song Sources, the settings' page about them (it opens over the library).
    const float sw = chip_width(k, lib_icon::kHeart, "Support them", nullptr);
    ImGui::SetCursorScreenPos({tx, cy});
    if (k.about != nullptr && text_chip(k, "##credits-support", lib_icon::kHeart, "Support them",
                                        nullptr, {tx, cy}, sw, false)) {
        k.about->sources = {};
        k.about->sources.open = true;
        k.about->sources.asked = true;
        over_ = Over::None;
    }
    cy += hit + gap;
    // Online: on or off, and the listings read again.
    catalogue_sweep::drawn(Setting::GetSongsOnline);
    bool& online = model.app.get_songs_online;
    const float ow = chip_width(k, lib_icon::kGlobe, "Search online", nullptr);
    ImGui::SetCursorScreenPos({tx, cy});
    if (text_chip(k, "##credits-online", lib_icon::kGlobe, "Search online", nullptr, {tx, cy}, ow,
                  online)) {
        online = !online;
    }
    if (online) {
        const float rw = chip_width(k, icon::kReset, "Read the listings again", nullptr);
        if (tx + ow + gap + rw <= tx + inner &&
            text_chip(k, "##credits-refresh", icon::kReset, "Read the listings again", nullptr,
                      {tx + ow + gap, cy}, rw, false)) {
            port.refresh_catalogues();
        }
    }
    cy += hit + gap;
    float line_y = cy;
    for (const std::string& line : wrapped_lines(k.regular, caption, note, inner)) {
        label_at(k, cdl, k.regular, caption, {tx, line_y, tx + inner, line_y + caption * 1.6f},
                 LabelAlign::Left, col::kText2, line.c_str());
        line_y += lines_height(caption, 1);
    }
    cy += note_h;
    ImGui::SetCursorScreenPos({origin.x, cy + gap});
    ImGui::Dummy({1.0f, 1.0f});
    drag_scroll(k, true);
    ImGui::EndChild();
}

} // namespace etude::app::ui
