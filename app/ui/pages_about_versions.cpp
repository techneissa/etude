// SPDX-License-Identifier: GPL-3.0-or-later
// About's Versions: the row that opens the page, the page that replaces About's body with the newest
// few releases for this machine (each with its notes, the installed one marked, and Install or Go Back
// for the others), and the confirm that names the older version and says what happens to the player's
// data. The list is read by the update service on a thread of its own (update_service.hpp); the page
// only draws it and calls the port. Laid out by about_versions_layout.hpp.
#include "pages.hpp"

#include "about_port.hpp"
#include "about_versions_layout.hpp"
#include "icons.hpp"
#include "source_list.hpp"

#include "../update_status.hpp"
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "icon_audit.hpp"
#include "kit_core.hpp"
#include "kit_internal.hpp"
#include "kit_press.hpp"
#include "kit_state.hpp"
#include "kit_icon.hpp"
#include "kit_text.hpp"
#include "tap.hpp"
#include "tokens.hpp"

#include "etude/update_feed.hpp"
#include "etude/version.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace etude::app::ui {

namespace {

Box box_at(ImVec2 origin, const Rect& r) {
    return {origin.x + r.x, origin.y + r.y, origin.x + r.right(), origin.y + r.bottom()};
}

bool is_busy_installing(const UpdateView& v) {
    return v.busy || v.phase == UpdatePhase::Checking || v.phase == UpdatePhase::Downloading ||
           v.phase == UpdatePhase::Installing;
}

// A chip at `at` with the action's room (its width fixed, so the words never push it).
bool action_chip(Kit& k, const std::string& id, const char* text, const char* icon, ImVec2 at, float w,
                 bool live) {
    ChipOpts o;
    o.icon = icon;
    o.width = w;
    o.fixed = true;
    o.live = live;
    o.disabled = !live;
    return chip(k, id.c_str(), text, at, o);
}

// The page is wide enough for "Go Back to This Version" (design points).
constexpr float kWideListW = 700.0f;

const char* go_back_words(bool wide) { return wide ? "Go Back to This Version" : "Go Back"; }

// The width every card's action takes: its longest words, an icon and the pads, never under the least.
float action_width(const Kit& k, bool wide) {
    const float words = label_width(k.bold, k.s(tok::kLabel), go_back_words(wide)) + k.s(tok::kIconSm) + k.s(tok::kS2) +
                        2.0f * k.s(tok::kS4);
    return std::max(k.s(about_tok::kActionW), std::ceil(words));
}

// One release's card at `origin`, `w` wide; returns its height. A tap on its action asks the port.
float draw_version(Kit& k, AboutPort& port, const UpdateView& v, const VersionChoice& c, ImVec2 origin,
                   float w, float action_w, bool wide) {
    const float text_w = version_text_w(w, k.u, action_w);
    const std::string title = "Version " + c.version + (c.beta ? " (Beta)" : "");
    const std::vector<std::string>& title_lines =
        wrapped_lines(k.bold, k.s(tok::kBody), title, text_w);
    std::vector<std::string> notes;
    for (const std::string& note : c.notes) {
        for (const std::string& line : wrapped_lines(k.regular, k.s(tok::kLabel), note, text_w)) {
            notes.push_back(line);
        }
    }
    const std::vector<std::string> blocked =
        c.blocked.empty() ? std::vector<std::string>()
                          : wrapped_lines(k.regular, k.s(tok::kLabel), c.blocked, text_w);
    const VersionRowGeometry g = version_row_geometry(w, k.u, action_w, static_cast<int>(title_lines.size()),
                                                      static_cast<int>(notes.size()),
                                                      static_cast<int>(blocked.size()));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    card(k, dl, origin, {origin.x + w, origin.y + g.height}, k.s(tok::kRadiusCard), col::kFill,
         ImDrawFlags_RoundCornersAll, 0.0f);
    label_lines(k, dl, k.bold, k.s(tok::kBody), box_at(origin, g.title), LabelAlign::Left, col::kText,
                title_lines);
    if (!notes.empty()) {
        label_lines(k, dl, k.regular, k.s(tok::kLabel), box_at(origin, g.notes), LabelAlign::Left,
                    col::kText2, notes);
    }
    if (!blocked.empty()) {
        label_lines(k, dl, k.regular, k.s(tok::kLabel), box_at(origin, g.detail), LabelAlign::Left,
                    col::kWarning, blocked);
    }
    const Box action = box_at(origin, g.action);
    const std::string id = "##version_" + c.version;
    if (c.kind == VersionChoice::Kind::Installed) {
        // The mark and its word as a group, centred under the others' buttons.
        const float mark = k.s(tok::kIcon);
        const float installed_w = std::ceil(label_width(k.bold, k.s(tok::kLabel), "Installed"));
        const float left = action.cx() - (mark + k.s(tok::kS2) + installed_w) * 0.5f;
        glyph(k, dl, icon::kCircleCheck, {left + mark * 0.5f, action.cy()}, mark, col::kAccent);
        label_at(k, dl, k.bold, k.s(tok::kLabel), {left + mark + k.s(tok::kS2), action.y0, action.x1, action.y1},
                 LabelAlign::Left, col::kAccent, "Installed");
    } else if (!c.blocked.empty()) { // greyed out: the line under the notes says why
        action_chip(k, id, "Unavailable", icon::kHistory, {action.x0, action.y0}, action.w(), false);
    } else {
        const bool older = c.kind == VersionChoice::Kind::Older;
        if (action_chip(k, id, older ? go_back_words(wide) : "Install", older ? icon::kHistory : icon::kLoad,
                        {action.x0, action.y0}, action.w(), !is_busy_installing(v))) {
            if (older) {
                port.versions_page.confirm = c.version;
            } else {
                port.install_version(c.version);
                port.versions_page = {};
            }
        }
    }
    if (!c.all_notes.empty()) { // all the release's notes, on a page of their own
        const Box hit = box_at(origin, g.info);
        const std::string info_id = "##version_notes_" + c.version;
        const bool pressed = press_area(k, info_id.c_str(), hit);
        const State state = item_state(k, false);
        const float face = k.s(tok::kFace);
        const Box face_box{hit.cx() - face * 0.5f, hit.cy() - face * 0.5f, hit.cx() + face * 0.5f, hit.cy() + face * 0.5f};
        draw_state(k, dl, info_id.c_str(), face_box, hit, state, Idle::Fill, face * 0.5f);
        glyph(k, dl, icon::kInfo, {hit.cx(), hit.cy()}, k.s(tok::kIcon), state_ink(state, col::kText2));
        audit::note(info_id.c_str(), {hit.x0, hit.y0}, {hit.x1, hit.y1}, InkKind::Target);
        if (tapped(pressed)) {
            port.versions_page.notes = c.version;
        }
    }
    return g.height;
}

// Back and the title, `title` wrapped in its room; true on Back.
bool page_head(Kit& k, ImVec2 origin, const SubviewGeometry& head, const std::string& title) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float lift = (head.back.h - k.s(tok::kHit)) * 0.5f;
    ChipOpts back;
    back.icon = icon::kBack;
    back.width = head.back.w;
    const bool tapped_back =
        chip(k, "##versions_back", "Back", {origin.x + head.back.x, origin.y + head.back.y + lift}, back);
    const Box box = box_at(origin, head.title);
    label_lines(k, dl, k.bold, k.s(tok::kTitle), box, LabelAlign::Left, col::kText,
                wrapped_lines(k.bold, k.s(tok::kTitle), title, box.w()));
    return tapped_back;
}

void draw_confirm(Kit& k, AboutPort& port, const UpdateView& v, ImVec2 origin, float w, float body_h) {
    const VersionChoice* chosen = nullptr;
    for (const VersionChoice& c : v.versions.items) {
        if (c.version == port.versions_page.confirm) {
            chosen = &c;
        }
    }
    // The way back from a beta is the Updates card's offer, which the list need not hold.
    const bool from_update = v.going_back && v.back.version == port.versions_page.confirm;
    if (from_update) {
        chosen = &v.back;
    }
    if (chosen == nullptr) { // the list went (a new one was read): nothing to confirm
        port.versions_page.confirm.clear();
        return;
    }
    const std::string words = go_back_text(*chosen, app_version());
    const float size = k.s(tok::kBody);
    // The words' room is the body's; its height follows the lines they take.
    VersionConfirmGeometry g = version_confirm_geometry(w, body_h, k.u, 1);
    const std::vector<std::string>& lines = wrapped_lines(k.regular, size, words, g.text.w);
    g = version_confirm_geometry(w, body_h, k.u, static_cast<int>(lines.size()));
    const auto close = [&] {
        if (port.versions_page.from_update) {
            port.versions_page = {};
        } else {
            port.versions_page.confirm.clear();
        }
    };
    if (page_head(k, origin, g.head, "Go Back to Version " + chosen->version)) {
        close();
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    label_lines(k, dl, k.regular, size, box_at(origin, g.text), LabelAlign::Left, col::kText, lines);
    const bool live = !is_busy_installing(v);
    if (action_chip(k, "##version_cancel", "Cancel", icon::kClose, {origin.x + g.cancel.x, origin.y + g.cancel.y},
                    g.cancel.w, true)) {
        close();
    }
    if (action_chip(k, "##version_go", "Go Back", icon::kHistory, {origin.x + g.go.x, origin.y + g.go.y}, g.go.w,
                    live)) {
        port.install_version(chosen->version); // the version confirmed, never whatever offer a check has made since
        port.versions_page = {};
    }
}

// All of one release's notes under its Back and title: headings bold, bullets with a dot.
void draw_notes(Kit& k, AboutPort& port, const UpdateView& v, ImVec2 origin, float w, float body_h) {
    const VersionChoice* chosen = nullptr;
    for (const VersionChoice& c : v.versions.items) {
        if (c.version == port.versions_page.notes) {
            chosen = &c;
        }
    }
    if (chosen == nullptr) {
        port.versions_page.notes.clear();
        return;
    }
    const SubviewGeometry head = subview_geometry(w, body_h, k.u, false);
    if (page_head(k, origin, head, "Version " + chosen->version + (chosen->beta ? " (Beta)" : ""))) {
        port.versions_page.notes.clear();
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float size = k.s(tok::kBody);
    const float gap = k.s(tok::kS2);
    float y = origin.y + head.body.y;
    for (const NoteBlock& block : chosen->all_notes) {
        const bool heading = block.kind == NoteBlock::Kind::Heading;
        const float indent = block.kind == NoteBlock::Kind::Bullet ? k.s(tok::kS4) : 0.0f;
        const std::string text = block.kind == NoteBlock::Kind::Bullet ? "\xE2\x80\xA2  " + block.text : block.text;
        const std::vector<std::string>& lines =
            wrapped_lines(heading ? k.bold : k.regular, size, text, w - indent);
        const float h = lines_height(size, lines.size());
        label_lines(k, dl, heading ? k.bold : k.regular, size, {origin.x + indent, y, origin.x + w, y + h},
                    LabelAlign::Left, heading ? col::kText : col::kText2, lines);
        y += h + gap;
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({w, std::max(y - origin.y, body_h)});
}

} // namespace

void versions_row(Kit& k, AboutPort& port) {
    if (!port.update().versions.offered) {
        return;
    }
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = k.s(tok::kHit + tok::kS2);
    const Box b{at.x, at.y, at.x + w, at.y + h};
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (source_tile(k, dl, "##about_versions", b, false)) {
        port.versions_page = {};
        port.versions_page.open = true;
        ImGui::SetScrollY(0.0f);
    }
    const float pad = k.s(tok::kS3);
    glyph(k, dl, icon::kChevron, {b.x1 - pad - k.s(tok::kIcon) * 0.5f, b.cy()}, k.s(tok::kIcon), col::kText3);
    const float size = k.s(tok::kBody);
    label_at(k, dl, k.regular, size, {b.x0 + pad, b.y0, b.x1 - 2.0f * pad - k.s(tok::kIcon), b.y1},
             LabelAlign::Left, col::kText, "Versions");
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy({w, h});
}

void page_versions(Kit& k, AboutPort& port) {
    const UpdateView& v = port.update();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float body_h = ImGui::GetContentRegionAvail().y;
    const float gap = k.s(tok::kS2);
    if (!port.versions_page.notes.empty()) {
        draw_notes(k, port, v, origin, w, body_h);
        if (!port.versions_page.notes.empty()) {
            return;
        }
    }
    if (!port.versions_page.confirm.empty()) {
        draw_confirm(k, port, v, origin, w, body_h);
        if (!port.versions_page.confirm.empty()) {
            ImGui::SetCursorScreenPos(origin);
            ImGui::Dummy({w, body_h});
            return;
        }
    }
    const SubviewGeometry head = subview_geometry(w, body_h, k.u, false);
    if (page_head(k, origin, head, "Versions")) {
        port.versions_page = {};
        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy({w, body_h});
        return;
    }
    // Asked for by opening the page; a failed read is tried again from its Retry.
    if (v.versions.state == VersionsState::NotLoaded) {
        port.want_versions();
    }
    float y = origin.y + head.body.y;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const auto line = [&](const std::string& text, ImVec4 colour) {
        const std::vector<std::string>& lines = wrapped_lines(k.regular, k.s(tok::kBody), text, w);
        const float h = lines_height(k.s(tok::kBody), lines.size()) + gap;
        label_lines(k, dl, k.regular, k.s(tok::kBody), {origin.x, y, origin.x + w, y + h - gap},
                    LabelAlign::Left, colour, lines);
        y += h;
    };
    if (v.versions.state == VersionsState::Failed) {
        line(v.versions.failure, col::kWarning);
        if (action_chip(k, "##versions_retry", "Retry", icon::kReset, {origin.x, y}, k.s(about_tok::kActionW), true)) {
            port.want_versions();
        }
        y += k.s(tok::kHit) + gap;
    } else if (v.versions.state != VersionsState::Ready) {
        line("Loading versions", col::kText2);
    } else {
        if (v.versions.items.empty()) {
            line("No other version is out for this system", col::kText2);
        }
        if (v.busy) {
            line("Stop the song to install a version", col::kText2);
        }
        const bool wide = w >= k.s(kWideListW);
        const float action_w = action_width(k, wide);
        for (const VersionChoice& c : v.versions.items) {
            y += draw_version(k, port, v, c, {origin.x, y}, w, action_w, wide) + gap;
        }
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({w, std::max(y - origin.y, body_h)});
}

bool versions_back(AboutPort& port) {
    if (!port.versions_page.open) {
        return false;
    }
    if (!port.versions_page.notes.empty()) {
        port.versions_page.notes.clear();
    } else if (!port.versions_page.confirm.empty() && !port.versions_page.from_update) {
        port.versions_page.confirm.clear();
    } else {
        port.versions_page = {};
    }
    return true;
}

} // namespace etude::app::ui
