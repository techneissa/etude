// SPDX-License-Identifier: GPL-3.0-or-later
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_text.hpp"
#include "kit_tip.hpp"
#include "tokens.hpp"
#include "tokens_popup.hpp"

#include "kit_internal.hpp"

#include "clef_icon.hpp"
#include "etude/note_style.hpp"
#include "font_ink.hpp"
#include "icon_audit.hpp"
#include "icons.hpp"
#include "info_toggle.hpp"
#include "pressed_fade.hpp"
#include "sections_port.hpp"
#include "toast_regions.hpp"
#include "transport.hpp"
#include "undo_chip.hpp"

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
#include <map>
#include <tuple>
#include <utility>
#include <vector>

namespace etude::app::ui {

namespace {

// The Undo chip was tapped: the toast goes, and the section edit or the host's own change is taken
// back.
void run_undo(Kit& k, bool own) {
    k.toast.state.dismiss();
    if (!own) {
        k.sections->undo(k.now_ns);
        k.say_free(k.sections->take_message());
    } else if (auto run = std::move(k.toast.undo)) {
        k.toast.undo = nullptr;
        run();
    }
}

// What the Undo toast is drawn from: the words' size, its pad, the chip's width, the air before it and
// beside it, and the popup rule's button.
struct UndoToast {
    float size;
    float pad_x;
    float radius;
    float chip_w;
    float chip_gap;
    float chip_edge;
    float button_pt;
    float face_h;
    int step;
    bool own; // the host's own change is undone, not a section edit
};

// The toast of an edit with its Undo chip, in `box`; the alpha style is the caller's.
void draw_undo_toast(Kit& k, const RectF& box, const std::vector<std::string>& words, ImVec4 ink,
                     const UndoToast& u) {
    const float size = u.size;
    const float pad_x = u.pad_x;
    const float chip_w = u.chip_w;
    const float chip_gap = u.chip_gap;
    const float chip_edge = u.chip_edge;
    const float button_pt = u.button_pt;
    const int step = u.step;
    // The pill is drawn by a window that takes no input, and only the chip, a window of its
    // own on top of it, takes the touch: a finger on the words, or one that lands beside the
    // chip, reaches whatever is under the pill.
    const float chip_x = box.right() - chip_edge - chip_w;
    ImGui::SetNextWindowPos({box.x, box.y});
    ImGui::SetNextWindowSize({box.w, box.h});
    constexpr ImGuiWindowFlags kPlain =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin("##toast-undo-pill", nullptr, kPlain | ImGuiWindowFlags_NoInputs)) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        ImDrawList* wdl = ImGui::GetWindowDrawList();
        overlay_card(k, wdl, {box.x, box.y}, {box.right(), box.bottom()}, u.radius, col::kRaised,
                     ImDrawFlags_RoundCornersAll, 0.8f);
        const Box slot{box.x + pad_x, box.y, chip_x - chip_gap, box.bottom()};
        label_lines(k, wdl, k.regular, size, slot, LabelAlign::Left, ink, words);
    }
    ImGui::End();
    ImGui::SetNextWindowPos({chip_x, box.y});
    ImGui::SetNextWindowSize({chip_w, box.h});
    if (ImGui::Begin("##toast-undo-chip-window", nullptr, kPlain)) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        k.toast_chip = RectF{chip_x, box.y, chip_w, box.h};
        ChipOpts opts;
        opts.icon = icon::kUndo;
        opts.hit_h = box.h;
        if (step > 0) {
            opts.label_pt = button_pt;
            opts.face_h = u.face_h;
            opts.width =
                undo_chip_asked_width(step, chip_w); // the larger words fit: "Undo" is never cut
        }
        if (chip(k, "##toast-undo-chip", "Undo", {chip_x, box.y}, opts)) {
            run_undo(k, u.own);
        }
    }
    ImGui::End();
}

// The pill for the toast's text, drawn over everything. It is never a window, so it takes no touch,
// except in two cases: a warning whose words fit nowhere shows as an icon a finger wide,
// and a long press on it shows the full text; and the toast of an edit carries an Undo chip, a
// window the size of the pill. Where it goes, and in what form, is core's `place_toast`.
void draw_toast(Kit& k, ImDrawList* dl, ImVec2 display) {
    const float alpha = k.toast.state.alpha(k.now, k.reduced_motion);
    k.toast_needs_room = false;
    k.toast_chip = RectF{};
    if (alpha <= 0.0f) {
        return;
    }
    // Undo takes back the latest edit only: once anything else was edited or undone, or the song
    // changed, the offer is gone with its toast.
    const bool own_undo = (k.toast.state.action_token() & kUndoOwnBit) != 0;
    if (k.toast.state.action() == ToastAction::Undo && !own_undo &&
        (k.sections == nullptr || k.toast.state.resolve_action(k.sections->edit_serial()))) {
        k.toast.state.dismiss();
        return;
    }
    const Toast& t = k.toast;
    const bool warning = t.state.warning();
    const char* text = t.state.text();
    // The popup rule (tok::popup_type): the words step up on a wide window, the Undo chip with them.
    const int step = tok::wide_step(display.x);
    const float grow = tok::popup_grow(step);
    const bool song = t.state.song();
    const float text_pt = tok::popup_type(tok::kLabel, step, tok::PopupText::Text);
    const float size = k.s(song ? tok::popup_type(tok::kLabel, step, tok::PopupText::Detail) : text_pt);
    const float button_pt = tok::popup_type(tok::kLabel, step, tok::PopupText::Button);
    const float pad_x = k.s(tok::kS4);
    const float pad_y = k.s(tok::kS2) + k.s(tok::kS1) * 0.5f;
    // The song-opened form: the name bold and a little larger, the detail under it (the composer)
    // in the quieter colour; the pill grows to the longer line.
    const char* detail = t.state.detail();
    const bool has_detail = song && detail[0] != '\0';
    ImFont* title_font = song ? k.bold : k.regular;
    const float title_size =
        song ? k.s(tok::popup_type(tok::kBody, step, tok::PopupText::Text)) : size;
    // The song form's icons: a treble clef before the title and, when a composer is shown, a quill
    // before it; both sit in one column so the two lines' text starts together.
    const bool has_composer = has_detail && t.state.composer();
    const float clef_h = title_size * tok::kToastClefEm;
    const float quill_size = size * tok::kToastQuillEm;
    const float clef_w = clef_h * clef_aspect();
    const float icon_col = song ? std::max(clef_w, has_composer ? quill_size : 0.0f) : 0.0f;
    const float line_gap = has_detail ? k.s(tok::kToastLineGap) : 0.0f;
    const float icon_gap = song ? k.s(tok::kS2) : 0.0f;
    const float text_dx = icon_col + icon_gap;
    // The Undo chip of an edit's toast: a pill a finger tall, the words, then the chip ending a
    // hairline of air from the pill's end.
    const bool undo = t.state.action() == ToastAction::Undo && !song;
    const float chip_w = undo ? chip_width_at(k, icon::kUndo, "Undo", step > 0 ? button_pt : 0.0f) : 0.0f;
    const float chip_gap = undo ? k.s(tok::kS2) : 0.0f;
    const float chip_edge = undo ? (k.s(tok::kHit) - k.s(tok::kFace)) * 0.5f * grow : 0.0f;
    const float end_room = undo ? chip_gap + chip_w + chip_edge : pad_x; // right of the words
    // The words are never cut: they wrap to the widest pill the window takes, and the pill grows.
    const float undo_h = undo ? k.s(tok::kHit) * grow : 0.0f;
    const float one_line_h =
        std::max(title_size + (has_detail ? size + line_gap : 0.0f) + 2.0f * pad_y, undo_h);
    struct Words {
        const std::vector<std::string>* title;
        const std::vector<std::string>* detail;
        float w = 0.0f;
        float h = 0.0f;
        float title_h = 0.0f;
        float detail_h = 0.0f;
    };
    const auto words_in = [&](float pill_w) {
        const float room = std::max(pill_w - pad_x - text_dx - end_room, size);
        Words out;
        out.title = &wrapped_lines(title_font, title_size, text, room);
        out.detail = &wrapped_lines(k.regular, size, has_detail ? detail : "", room);
        float widest = 0.0f;
        for (const std::string& line : *out.title) {
            widest = std::max(widest, label_width(title_font, title_size, line.c_str()));
        }
        for (const std::string& line : *out.detail) {
            widest = std::max(widest, label_width(k.regular, size, line.c_str()));
        }
        out.title_h = lines_ink_height(title_size, out.title->size());
        out.detail_h = lines_ink_height(size, out.detail->size());
        out.w = widest + pad_x + text_dx + end_room;
        out.h = std::max(out.title_h + line_gap + out.detail_h + 2.0f * pad_y, undo_h);
        return out;
    };
    Words words = words_in(display.x - 2.0f * k.s(tok::kS2));
    RectF anchor;
    if (t.anchored) {
        anchor = RectF{t.anchor_min.x, t.anchor_min.y, t.anchor_max.x - t.anchor_min.x,
                       t.anchor_max.y - t.anchor_min.y};
    }
    const auto place_pill = [&](const Words& pill, float min_w, bool must_show = false) {
        // The strip is a footer over its own screen: it grows upward with the pill. The slot over
        // the notes keeps its height, so a pill taller than it is not put there.
        ToastRegions regions = k.toast_regions;
        if (!regions.strip.empty() && pill.h > regions.strip.h) {
            regions.strip.y -= pill.h - regions.strip.h;
            regions.strip.h = pill.h;
        }
        // A warning's icon is a finger wide, or as tall as a one-line pill.
        return place_toast(pill.w, pill.h, min_w, std::max(k.s(tok::kHit), one_line_h), warning,
                           anchor, display.x, display.y, regions, k.s(tok::kS2), must_show);
    };
    const float narrowest = kToastMinTextEm * size + pad_x + end_room;
    ToastPlacement place = place_pill(words, narrowest);
    if (place.form != ToastForm::Full) {
        // No clear room for the whole pill: one narrower (and taller) takes the width the place
        // had, else the widest room beside what is in the way (a chord name).
        const float beside = widest_beside(k.toast_regions, display.x, k.s(tok::kS2));
        const Words narrow = words_in(place.form == ToastForm::Narrow ? place.box.w : beside);
        const ToastPlacement again = place_pill(narrow, narrow.w);
        // A warning keeps its icon unless the narrow pill shows its words.
        if (again.form == ToastForm::Full || place.form != ToastForm::Icon) {
            words = narrow;
            place = again;
        }
    }
    // A warning without its words (the icon, or nowhere at all) asks the host for room.
    k.toast_needs_room = toast_lacks_words(warning, place.form);
    // A warning, or a toast with an action, is never dropped: where no clear place holds its words
    // it stands over the notes, as wide as it can.
    if ((warning || t.state.action() != ToastAction::None) && place.form != ToastForm::Full) {
        for (const float pill_w : {display.x - 2.0f * k.s(tok::kS2), display.x * 0.5f, narrowest}) {
            const Words over = words_in(pill_w);
            const ToastPlacement at = place_pill(over, over.w, true);
            if (at.form == ToastForm::Full) {
                words = over;
                place = at;
                break;
            }
            if (place.form != ToastForm::Icon) {
                words = over;
                place = at; // a warning's icon, when not even its words fit over the notes
            }
        }
    }
    if (place.spot == ToastSpot::None) {
        return; // nowhere to put it that covers nothing: the message is dropped
    }
    const RectF& box = place.box;
    // A tall pill keeps the corners of a one-line one.
    const float radius = std::min(box.h, one_line_h) * 0.5f;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    const ImVec4 ink = warning ? col::kWarning : col::kText;
    if (undo) {
        draw_undo_toast(k, box, *words.title, ink,
                        {size, pad_x, radius, chip_w, chip_gap, chip_edge, button_pt,
                         k.s(tok::kFace) * grow, step, own_undo});
        ImGui::PopStyleVar();
        return;
    }
    overlay_card(k, dl, {box.x, box.y}, {box.right(), box.bottom()}, radius, col::kRaised,
                 ImDrawFlags_RoundCornersAll, 0.8f);
    if (place.form == ToastForm::Icon) {
        glyph(k, dl, icon::kWarning, {box.x + box.w * 0.5f, box.y + box.h * 0.5f},
              k.s(tok::kIcon), ink);
        // The one toast that takes a touch: the box is the hit area, a long press shows the text.
        ImGui::SetNextWindowPos({box.x, box.y});
        ImGui::SetNextWindowSize({box.w, box.h});
        if (ImGui::Begin("##toast-icon", nullptr,
                         ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground |
                             ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoScrollbar |
                             ImGuiWindowFlags_NoScrollWithMouse)) {
            ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
            ImGui::SetCursorScreenPos({box.x, box.y});
            ImGui::InvisibleButton("##toast-icon-hit", {box.w, box.h});
            long_press_tip(k, text);
        }
        ImGui::End();
    } else if (song) {
        const float left = box.x + pad_x + text_dx;
        const float right = box.right() - pad_x;
        const float top = box.y + (box.h - words.title_h - line_gap - words.detail_h) * 0.5f;
        const float low = top + words.title_h + line_gap;
        const ImVec4 detail_ink = warning ? ink : col::kText2;
        label_lines(k, dl, title_font, title_size, {left, top, right, top + words.title_h},
                    LabelAlign::Left, ink, *words.title);
        label_lines(k, dl, k.regular, size, {left, low, right, low + words.detail_h},
                    LabelAlign::Left, detail_ink, *words.detail);
        // Each icon takes its text's colour and centres on its first line.
        const float col_x = box.x + pad_x + icon_col * 0.5f;
        draw_clef(k, dl, {col_x, top + title_size * 0.5f}, clef_h, ink);
        if (has_composer) {
            glyph(k, dl, icon::kQuill, {col_x, low + size * 0.5f}, quill_size, detail_ink);
        }
    } else {
        label_lines(k, dl, k.regular, size, {box.x, box.y, box.right(), box.bottom()},
                    LabelAlign::Centre, ink, *words.title);
    }
    ImGui::PopStyleVar();
}

} // namespace

void Kit::say(std::string_view text, bool warning) {
    if (text.empty()) {
        return;
    }
    toast.state.show(text, now, warning);
    toast.anchored = false;
    // The control just drawn, when there is one on screen to point at.
    if (ImGui::GetCurrentContext() != nullptr && ImGui::GetCurrentWindowRead() != nullptr) {
        const ImVec2 a = ImGui::GetItemRectMin();
        const ImVec2 b = ImGui::GetItemRectMax();
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        if (b.x > a.x && b.y > a.y && a.x >= 0.0f && a.y >= 0.0f && b.x <= display.x &&
            b.y <= display.y) {
            toast.anchored = true;
            toast.anchor_min = a;
            toast.anchor_max = b;
        }
    }
}

void Kit::say_edit(std::uint32_t before) {
    if (sections == nullptr) {
        return;
    }
    const std::string message = sections->take_message();
    say(message);
    // The edit just made is the latest one: Undo takes it back while that stays true.
    if (!message.empty()) {
        toast.state.offer_undo(before, sections->edit_serial());
    }
}

void Kit::say_undoable(std::string_view text, std::function<void()> undo) {
    say(text);
    if (text.empty() || !toast.state.active()) {
        return;
    }
    toast.undo = std::move(undo);
    toast.state.set_action(ToastAction::Undo, kUndoOwnBit | ++toast.undo_serial);
}

void Kit::say_free(std::string_view text, bool warning) {
    if (!text.empty()) {
        toast.state.show(text, now, warning);
        toast.anchored = false;
    }
}

void Kit::say_later(std::string_view text, bool warning, SongLines lines) {
    if (!text.empty()) {
        toast.state.queue(text, warning, lines);
        toast.anchored = false;
    }
}

void Kit::toast_avoid(const RectF& r) {
    const bool kept = toast_regions.add_avoid(r);
    assert(kept && "ToastRegions::kMaxToastAvoid is too small");
    (void)kept;
}

void Kit::start_pending_toast() { toast.state.begin_frame(now); }

void finish_frame(Kit& k) {
    trim_wrapped_lines(); // the frame is drawn: no one holds a line from it
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    draw_toast(k, dl, display);
    const int step = tok::wide_step(display.x);
    if (!k.tip.empty()) {
        const float size = k.s(tok::popup_type(tok::kLabel, step, tok::PopupText::Text));
        const float pad_x = k.s(tok::kS3);
        // A long text (a toast's, from its icon) wraps to the window rather than run off it.
        const auto& lines = wrapped_lines(k.regular, size, k.tip,
                                          display.x - 2.0f * pad_x - 2.0f * k.s(tok::kS2));
        float text_w = 0.0f;
        for (const std::string& line : lines) {
            text_w = std::max(text_w, label_width(k.regular, size, line.c_str()));
        }
        const float bh = lines_ink_height(size, lines.size()) + k.s(tok::kS2) * 2.0f;
        const float cx = (k.tip_min.x + k.tip_max.x) * 0.5f;
        // Above the control unless that leaves the screen; a finger covers the control itself.
        float y = k.tip_min.y - bh - k.s(tok::kS2);
        if (y < k.s(tok::kS1)) {
            y = k.tip_max.y + k.s(tok::kS2);
        }
        const float bw = text_w + 2.0f * pad_x;
        const float x = std::clamp(cx - bw * 0.5f, k.s(tok::kS2),
                                   std::max(display.x - bw - k.s(tok::kS2), k.s(tok::kS2)));
        overlay_card(k, dl, {x, y}, {x + bw, y + bh},
                     std::min(bh, size + k.s(tok::kS2) * 2.0f) * 0.5f, col::kRaised,
                     ImDrawFlags_RoundCornersAll, 0.8f);
        label_lines(k, dl, k.regular, size, {x, y, x + bw, y + bh}, LabelAlign::Centre, col::kText,
                    lines);
        k.tip.clear();
    }
    if (k.info_id != 0) {
        if (ImGui::IsMouseClicked(0)) {
            k.info_id = info_after_press(k.info_id, k.info_seen);
        }
        if (k.info_id != 0) {
            // Inside the Settings sheet the bubble keeps its size; elsewhere it takes the popup rule.
            const int bubble_step = tok::info_bubble_step(step, k.info_in_settings);
            const float text_pt = tok::info_bubble_text(bubble_step);
            const float size = k.s(text_pt);
            const float wrap_pt = tok::info_bubble_wrap(bubble_step, display.x / k.u);
            const float wrap = std::min(k.s(wrap_pt), display.x - k.s(32.0f));
            const char* info = screen_text(k.info_text.c_str());
            const ImVec2 ts = k.regular->CalcTextSizeA(size, FLT_MAX, wrap, info);
            const float pad = k.s(tok::kS3);
            // A drawing goes over the words, grown as they are.
            const bool art = k.info_art.draw != nullptr;
            const float grow = text_pt / tok::kLabel;
            const float art_w = art ? k.s(k.info_art.w) * grow : 0.0f;
            const float art_h = art ? k.s(k.info_art.h) * grow : 0.0f;
            const float art_gap = art ? pad : 0.0f;
            const float bw = std::max(ts.x, art_w) + 2.0f * pad;
            const float bh = art_h + art_gap + ts.y + 2.0f * pad;
            const float x = std::clamp(k.info_anchor.x - bw * 0.5f, k.s(tok::kS2),
                                       display.x - bw - k.s(tok::kS2));
            float y = k.info_anchor.y + k.s(tok::kS1);
            if (y + bh > display.y - k.s(tok::kS2)) {
                y = k.info_anchor.y - k.s(30.0f) - bh;
            }
            overlay_card(k, dl, {x, y}, {x + bw, y + bh}, k.s(tok::kRadiusCard), col::kRaised);
            audit::cover({x, y}, {x + bw, y + bh});
            if (art) {
                const float left = std::round(x + (bw - art_w) * 0.5f);
                k.info_art.draw(k, dl, {left, y + pad, left + art_w, y + pad + art_h},
                                k.info_art.which);
            }
            put_text(dl, k.regular, size, {x + pad, y + pad + art_h + art_gap}, u32(col::kText),
                     info, wrap);
        }
    }
    k.info_seen = false;
    k.slider_active = false;
}

} // namespace etude::app::ui
