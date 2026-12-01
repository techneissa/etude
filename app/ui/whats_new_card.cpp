// SPDX-License-Identifier: GPL-3.0-or-later
#include "whats_new_card.hpp"

#include "bar.hpp"
#include "item_probe.hpp"
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_motion.hpp"
#include "kit_scroll.hpp"
#include "kit_text.hpp"
#include "pages.hpp"
#include "tokens.hpp"
#include "tokens_popup.hpp"

#include <imgui_internal.h> // BringWindowToDisplayFront

#include <algorithm>
#include <cmath>

namespace etude::app::ui {

void WhatsNewCard::lay_out(const Kit& k, const WhatsNewView& v, float width, int step) {
    if (lines_w_ == width && lines_unit_ == k.u && !lines_.empty()) {
        return;
    }
    lines_.clear();
    lines_w_ = width;
    lines_unit_ = k.u;
    const float text = k.s(tok::popup_type(tok::kLabel, step, tok::PopupText::Detail));
    const float heading = k.s(tok::popup_type(tok::kBody, step, tok::PopupText::Text));
    const float indent = k.s(tok::kS4);
    float y = 0.0f;
    const auto add = [&](const std::string& words, float size, float x, bool bold, bool dim,
                         bool dot) {
        const std::vector<std::string>& wrapped =
            wrapped_lines(bold ? k.bold : k.regular, size, words, width - x);
        for (std::size_t i = 0; i < wrapped.size(); ++i) {
            const float h = lines_height(size, 1);
            lines_.push_back({wrapped[i], x, y, h, size, bold, dim, dot && i == 0});
            y += h;
        }
    };
    // One version named by the title needs no line of its own.
    const bool numbered =
        v.notes.size() > 1 || (v.notes.size() == 1 && v.notes[0].version != v.version);
    for (const VersionNotes& version : v.notes) {
        if (numbered) {
            y += y > 0.0f ? k.s(tok::kS4) : 0.0f;
            add(version.version, heading, 0.0f, true, false, false);
        }
        for (const etude::NoteBlock& block : version.blocks) {
            switch (block.kind) {
            case etude::NoteBlock::Kind::Heading:
                y += y > 0.0f ? k.s(tok::kS3) : 0.0f;
                add(block.text, text, 0.0f, true, false, false);
                y += k.s(tok::kS1);
                break;
            case etude::NoteBlock::Kind::Bullet:
                add(block.text, text, indent, false, true, true);
                y += k.s(tok::kS1);
                break;
            case etude::NoteBlock::Kind::Text:
                add(block.text, text, 0.0f, false, true, false);
                y += k.s(tok::kS1);
                break;
            }
        }
    }
    body_h_ = y;
}

// The notes in a window of `size` at `pos` that scrolls, from the top again when the card has just
// come.
void WhatsNewCard::draw_body(Kit& k, ImVec2 pos, ImVec2 size, bool came) {
    ImGui::SetCursorScreenPos(pos);
    if (came) {
        ImGui::SetNextWindowScroll({0.0f, 0.0f});
    }
    ImGui::BeginChild("##whats-new-text", size, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();
    const float scroll = ImGui::GetScrollY();
    for (const Line& line : lines_) {
        const float y = origin.y + line.y - scroll;
        if (y + line.h < origin.y || y > origin.y + size.y) {
            continue;
        }
        label_at(k, dl, line.bold ? k.bold : k.regular, line.size,
                 {origin.x + line.x, y, origin.x + size.x, y + line.h}, LabelAlign::Left,
                 line.dim ? col::kText2 : col::kText, line.text.c_str());
        if (line.dot) {
            dl->AddCircleFilled({origin.x + line.x - k.s(tok::kS3), y + line.h * 0.5f},
                                line.size * 0.15f, u32(col::kText2));
        }
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({size.x - k.s(tok::kS3), body_h_});
    drag_scroll(k);
    ImGui::EndChild();
}

bool WhatsNewCard::draw(Kit& k, const WhatsNewView* view, ImVec2 display, float top) {
    const bool came = view != nullptr && !up_;
    up_ = view != nullptr;
    if (!up_) {
        shown_ = 0.0f;
        return false;
    }
    if (came) {
        lines_.clear();
        if (k.about != nullptr) {
            k.about->set_link_sheet(""); // one left open on the About page is not this card's
        }
    }
    shown_ = approach(shown_, 1.0f, k.dt, tok::kMove);
    const float alpha = ease_out(shown_);
    const bool code = k.about != nullptr && !k.about->link_sheet().empty();

    const int step = tok::wide_step(display.x);
    const float margin = k.s(tok::kS3);
    const float pad = k.s(step > 0 ? tok::kS5 : tok::kS4);
    const float gap = k.s(tok::kS3);
    const float design_w = display.x / k.u;
    const float text_pt = tok::popup_type(tok::kLabel, step, tok::PopupText::Detail);
    const float title_size = k.s(tok::popup_type(tok::kTitle, step, tok::PopupText::Title));
    ChipOpts notes_o = popup_button(k, step, nullptr, "Release notes");
    ChipOpts close_o = popup_button(k, step, nullptr, "Close");
    notes_o.squared = close_o.squared = true; // rounded corners, not pills
    close_o.on = true;
    const float button_h = std::max(close_o.hit_h, k.s(tok::kHit));
    const float notes_w =
        notes_o.width > 0.0f ? notes_o.width : chip_width(k, nullptr, "Release notes");
    const float close_w = close_o.width > 0.0f ? close_o.width : chip_width(k, nullptr, "Close");

    // As wide as a line of reading text, within the popup's width and the screen.
    const float room = display.x - 2.0f * margin;
    const float most = std::min(k.s(tok::popup_width(tok::kWhatsNewW, step, design_w)), room);
    const float card_w = std::min(std::max(k.s(tok::popup_line_w(text_pt, design_w)) + 2.0f * pad,
                                           notes_w + close_w + k.s(tok::kHitGap) + 2.0f * pad),
                                  most);
    const float inner = card_w - 2.0f * pad;
    const std::vector<std::string>& title = wrapped_lines(k.bold, title_size, view->title, inner);
    const float title_h = lines_height(title_size, title.size());
    lay_out(k, *view, inner - k.s(tok::kS3), step);

    const float fixed_h = 2.0f * pad + title_h + (lines_.empty() ? 0.0f : gap) + gap + button_h;
    const float tallest = std::max(display.y - top - 2.0f * margin, 0.0f);
    const float card_h = code ? tallest : std::min(fixed_h + body_h_, tallest);
    const float body_h = std::max(card_h - fixed_h, 0.0f);
    const ImVec2 a{std::floor((display.x - card_w) * 0.5f),
                   std::floor(top + (display.y - top - card_h) * 0.5f)};

    bool closed = false;
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
    if (begin_scrim("##whats-new-scrim", {0.0f, top}, {display.x, display.y - top})) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        ImGui::GetWindowDrawList()->AddRectFilled({0.0f, top}, display, u32(col::kScrim));
    }
    ImGui::End();
    if (begin_layer("##whats-new", a, {card_w, card_h})) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 b{a.x + card_w, a.y + card_h};
        probe::add_rect("##whats-new-rect", a, b);
        sheet_card(k, dl, a, b, k.s(tok::kRadiusSheet));
        if (code) {
            draw_link_sheet(k, *k.about, {a.x + pad, a.y + pad}, inner, card_h - 2.0f * pad);
        } else {
            label_lines(k, dl, k.bold, title_size,
                        {a.x + pad, a.y + pad, b.x - pad, a.y + pad + title_h}, LabelAlign::Left,
                        col::kText, title);
            if (body_h > 0.0f) {
                draw_body(k, {a.x + pad, a.y + pad + title_h + gap}, {inner, body_h}, came);
            }
            const float y = b.y - pad - button_h;
            if (chip(k, "##whats_new_notes", "Release notes", {a.x + pad, y}, notes_o) &&
                k.about != nullptr) {
                k.about->open_link(view->release_page); // no browser: the code, in this card
            }
            if (chip(k, "##whats_new_close", "Close", {b.x - pad - close_w, y}, close_o)) {
                closed = true;
            }
        }
        k.toast_avoid({a.x, a.y, card_w, card_h});
    }
    ImGui::End();
    ImGui::PopStyleVar();
    return closed;
}

} // namespace etude::app::ui
