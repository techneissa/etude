// SPDX-License-Identifier: GPL-3.0-or-later
#include "add_songs_sources.hpp"

#include "add_songs_layout.hpp"
#include "icons.hpp"
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_scroll.hpp"
#include "kit_text.hpp"
#include "tokens.hpp"

#include "etude/network_share.hpp"

#include <algorithm>
#include <cstdio>

namespace etude::app::ui {

namespace {

Box box_at(ImVec2 origin, const Rect& r) {
    return {origin.x + r.x, origin.y + r.y, origin.x + r.right(), origin.y + r.bottom()};
}

// "840 B", "12 KB", "1.4 MB".
std::string size_text(std::uint64_t bytes) {
    char out[24];
    if (bytes < 1000) {
        std::snprintf(out, sizeof out, "%u B", static_cast<unsigned>(bytes));
    } else if (bytes < 1000 * 1000) {
        std::snprintf(out, sizeof out, "%.0f KB", static_cast<double>(bytes) / 1000.0);
    } else {
        std::snprintf(out, sizeof out, "%.1f MB", static_cast<double>(bytes) / 1.0e6);
    }
    return out;
}

std::string songs_text(int n) { return std::to_string(n) + (n == 1 ? " song" : " songs"); }

// Back, at the head's left. True when tapped.
bool back_chip(Kit& k, ImVec2 origin, const SubviewGeometry& g) {
    const float lift = (g.back.h - k.s(tok::kHit)) * 0.5f;
    ChipOpts o;
    o.icon = icon::kBack;
    o.width = g.back.w;
    return chip(k, "##sources_back", "Back", {origin.x + g.back.x, origin.y + g.back.y + lift}, o);
}

// A view's head with its title, which wraps; the head grows to hold it.
SubviewGeometry titled_view(Kit& k, ImDrawList* dl, ImVec2 origin, float w, float body_h,
                            bool with_action, const std::string& text, ImVec4 ink) {
    const float size = k.s(tok::kTitle);
    const float title_w = subview_geometry(w, body_h, k.u, with_action).title.w;
    const std::vector<std::string>& lines = wrapped_lines(k.bold, size, text, title_w);
    const SubviewGeometry g =
        subview_geometry(w, body_h, k.u, with_action, lines_height(size, lines.size()));
    label_lines(k, dl, k.bold, size, box_at(origin, g.title), LabelAlign::Left, ink, lines);
    return g;
}

// A small label over a bigger value, for an address.
float labelled_line(Kit& k, ImDrawList* dl, ImVec2 at, float w, const char* label,
                    const std::string& value) {
    const float cap = k.s(tok::kCaption) * 1.4f;
    const std::vector<std::string>& lines = wrapped_lines(k.bold, k.s(tok::kTitle), value, w);
    const float line =
        std::max(k.s(tok::kTitle) * 1.4f, lines_height(k.s(tok::kTitle), lines.size()));
    label_at(k, dl, k.regular, k.s(tok::kCaption), {at.x, at.y, at.x + w, at.y + cap},
             LabelAlign::Left, col::kText2, label);
    label_lines(k, dl, k.bold, k.s(tok::kTitle), {at.x, at.y + cap, at.x + w, at.y + cap + line},
                LabelAlign::Left, col::kText, lines);
    return cap + line + k.s(tok::kS2);
}

} // namespace

std::string network_tile_detail(Kit& k, const NetworkView& view, float room) {
    switch (view.state) {
    case ShareState::Checking:
        return "Checking";
    case ShareState::SettingUp:
        return "Setting up...";
    case ShareState::NotSetUp:
        return "Not set up";
    case ShareState::Failed:
        return view.reason.empty() ? "Could not set up" : view.reason;
    case ShareState::Unavailable:
        return view.reason.empty() ? "Only on a Raspberry Pi" : view.reason;
    case ShareState::Shared:
        break;
    }
    const std::string full = "Shared as Etude \u00b7 " + share_windows_address();
    return label_width(k.regular, k.s(tok::kBody), full.c_str()) <= room ? full : "Shared as Etude";
}

std::string usb_tile_detail(const UsbView& v) {
    if (!v.present) {
        return "None plugged in";
    }
    if (v.importing) {
        return "Copying " + std::to_string(v.import_done) + " of " + std::to_string(v.import_total);
    }
    if (v.scanning) {
        return v.label + " · looking";
    }
    return v.label + " · " + songs_text(v.songs) + (v.truncated ? "+" : "");
}

namespace {

// What the sheet says, from `at`, `room` wide; returns how tall it came out.
float network_sheet_text(Kit& k, ImDrawList* dl, const NetworkView& v, ImVec2 at, float room) {
    const float top = at.y;
    const float size = k.s(tok::kBody);
    const float title_h = k.s(tok::kS6);
    const auto title = [&](const char* text, ImVec4 ink) {
        label_at(k, dl, k.bold, k.s(tok::kTitle), {at.x, at.y, at.x + room, at.y + title_h},
                 LabelAlign::Left, ink, text);
        at.y += title_h + k.s(tok::kS2);
    };
    const std::string user = v.user.empty() ? std::string(kShareName) : v.user;
    switch (v.state) {
    case ShareState::Shared:
        title("Shared as Etude", col::kAccent);
        at.y += labelled_line(k, dl, at, room, "Windows", share_windows_address());
        at.y += labelled_line(k, dl, at, room, "Mac and Linux", share_smb_address());
        if (!v.password.empty()) {
            at.y += labelled_line(k, dl, at, room, "Password (shown once)", v.password);
            const std::string note =
                "Sign in as " + user +
                " with this password. Write it down; it is shown only once. Songs you drop "
                "in appear in the library.";
            at.y += wrapped_text(k, dl, at, room, size, col::kText2, note.c_str());
        } else {
            const std::string note =
                "Sign in as " + user +
                " with the share password. Songs you drop in appear in the library.";
            at.y += wrapped_text(k, dl, at, room, size, col::kText2, note.c_str());
        }
        break;
    case ShareState::SettingUp:
        title("Setting up...", col::kText);
        at.y += wrapped_text(
            k, dl, at, room, size, col::kText2,
            "Turning on the network folder for your home network. This takes a few seconds.");
        break;
    case ShareState::NotSetUp:
        title("Not set up", col::kText);
        at.y += wrapped_text(
            k, dl, at, room, size, col::kText2,
            "Share your Songs folder on your home network so you can copy songs from a computer. "
            "Only your home network can reach it, with a password.");
        break;
    case ShareState::Failed:
        title("Could not set up", col::kWarning);
        at.y += wrapped_text(k, dl, at, room, size, col::kText,
                             v.reason.empty() ? "The network folder could not be set up."
                                              : v.reason.c_str());
        if (v.can_setup) {
            at.y += k.s(tok::kS2);
            at.y += wrapped_text(k, dl, at, room, size, col::kText2,
                                 "Tap Try again once the problem is fixed.");
        }
        break;
    case ShareState::Unavailable:
        title("Network folder", col::kText);
        at.y += wrapped_text(k, dl, at, room, size, col::kText2,
                             v.reason.empty()
                                 ? "The network folder is shared by a Raspberry Pi running Etude."
                                 : v.reason.c_str());
        break;
    case ShareState::Checking:
        title("Checking", col::kText);
        break;
    }
    return at.y - top;
}

} // namespace

void draw_network_sheet(Kit& k, SourcesPort& port, ImVec2 origin, float w, float body_h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const NetworkView& v = port.network();
    const bool has_action =
        v.can_setup && (v.state == ShareState::Shared || v.state == ShareState::NotSetUp ||
                        v.state == ShareState::Failed);
    const SubviewGeometry g =
        titled_view(k, dl, origin, w, body_h, has_action, "Network folder", col::kText);
    if (back_chip(k, origin, g)) {
        port.clear_network_password();
        port.set_open(SourcesSheet::None);
    }
    if (has_action) {
        const char* label = v.state == ShareState::Shared     ? "New password"
                            : v.state == ShareState::NotSetUp ? "Turn on"
                                                              : "Try again";
        const char* icon_name = v.state == ShareState::NotSetUp ? icon::kDrive : icon::kReset;
        const float action_w = std::max(g.action.w, chip_width(k, icon_name, label));
        const float lift = (g.action.h - k.s(tok::kHit)) * 0.5f;
        ChipOpts action;
        action.icon = icon_name;
        action.width = action_w;
        action.on = v.state != ShareState::Shared;
        if (chip(k, "##network_action", label,
                 {origin.x + w - action_w, origin.y + g.action.y + lift}, action)) {
            if (v.state == ShareState::Shared) {
                port.reset_network_password();
            } else {
                port.setup_network_share();
            }
        }
    }
    const Box body = box_at(origin, g.body);
    const float pad = k.s(tok::kS4);
    ImGui::SetCursorScreenPos({body.x0, body.y0});
    ImGui::BeginChild("##network-body", {body.w(), body.h()}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    ImDrawList* cdl = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float card_w = ImGui::GetContentRegionAvail().x;
    // The words go on the front channel and the card behind them, as tall as they came out.
    cdl->ChannelsSplit(2);
    cdl->ChannelsSetCurrent(1);
    const float text_h =
        network_sheet_text(k, cdl, v, {at.x + pad, at.y + pad}, card_w - 2.0f * pad);
    const float card_h = text_h + 2.0f * pad;
    cdl->ChannelsSetCurrent(0);
    card(k, cdl, at, {at.x + card_w, at.y + card_h}, k.s(tok::kRadiusCard), col::kFill,
         ImDrawFlags_RoundCornersAll, 0.0f);
    cdl->ChannelsMerge();
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy({card_w, card_h});
    drag_scroll(k);
    ImGui::EndChild();
}

namespace {

// The words of the head while a copy runs or after one.
std::string usb_head_text(const UsbView& v) {
    if (v.importing) {
        return "Copying " + std::to_string(v.import_done + 1) + " of " +
               std::to_string(v.import_total);
    }
    if (v.ended == ImportEnd::Removed) {
        return "Stick removed · " + std::to_string(v.copied) + " copied";
    }
    if (v.ended == ImportEnd::Done) {
        std::string text = std::to_string(v.copied) + " copied";
        if (v.duplicates > 0) {
            text += " · " + std::to_string(v.duplicates) + " already there";
        }
        if (v.failed > 0) {
            text += " · " + std::to_string(v.failed) + " failed";
        }
        return text;
    }
    if (!v.present) {
        return "No stick";
    }
    return v.label + " · " + songs_text(v.songs) + (v.truncated ? "+" : "");
}

// What stands where a row's Import button was after the song was handled.
void draw_mark(Kit& k, ImDrawList* dl, const Box& slot, SongMark mark) {
    const char* icon_name = mark == SongMark::Failed ? icon::kWarning : icon::kCheck;
    const char* words = mark == SongMark::Copied      ? "Copied"
                        : mark == SongMark::Duplicate ? "Already there"
                                                      : "Failed";
    const ImVec4 ink = mark == SongMark::Failed ? col::kWarning : col::kText2;
    const float size = k.s(tok::kCaption);
    glyph(k, dl, icon_name, {slot.x0 + k.s(tok::kIconSm) * 0.5f, slot.cy()}, k.s(tok::kIconSm),
          ink);
    const float x = slot.x0 + k.s(tok::kIconSm) + k.s(tok::kS1);
    face_label(k, dl, k.regular, size, {x, slot.y0, slot.x1, slot.y1}, LabelAlign::Left, ink,
               words);
}

// Draws row `i` and returns its height: a long name wraps and the row grows.
float draw_usb_row(Kit& k, SourcesPort& port, const UsbView& v, std::size_t i, ImVec2 at, float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const UsbSong& song = v.list[i];
    const std::vector<std::string>& lines =
        wrapped_lines(k.regular, k.s(tok::kBody), song.name, usb_row_geometry(w, 0.0f, k.u).name.w);
    const UsbRowGeometry r =
        usb_row_geometry(w, 0.0f, k.u, lines_height(k.s(tok::kBody), lines.size()));
    dl->AddLine({at.x, at.y + r.step}, {at.x + w, at.y + r.step}, u32(col::kHairline),
                k.s(tok::kHairline));
    const Box name = box_at(at, r.name);
    label_lines(k, dl, k.regular, k.s(tok::kBody), name, LabelAlign::Left, col::kText, lines);
    const std::string size = size_text(song.size);
    label_at(k, dl, k.regular, k.s(tok::kCaption), box_at(at, r.size), LabelAlign::Right,
             col::kText2, size.c_str());
    const Box button = box_at(at, r.button);
    if (song.mark != SongMark::None) {
        draw_mark(k, dl, button, song.mark);
        return r.step;
    }
    const std::string id = "##usb_import_" + std::to_string(i);
    ChipOpts o;
    o.icon = icon::kLoad;
    o.width = button.w();
    o.live = !v.importing;
    const float lift = (button.h() - k.s(tok::kHit)) * 0.5f;
    if (chip(k, id.c_str(), "Import", {button.x0, button.y0 + lift}, o)) {
        port.import_one(i);
    }
    return r.step;
}

} // namespace

void draw_usb_list(Kit& k, SourcesPort& port, ImVec2 origin, float w, float body_h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const UsbView& v = port.usb();
    const SubviewGeometry g =
        titled_view(k, dl, origin, w, body_h, true, usb_head_text(v),
                    v.ended == ImportEnd::Removed ? col::kWarning : col::kText);
    if (back_chip(k, origin, g)) {
        port.set_open(SourcesSheet::None);
    }
    ChipOpts action;
    action.width = g.action.w;
    action.live = v.present && v.songs > 0;
    const float lift = (g.action.h - k.s(tok::kHit)) * 0.5f;
    const ImVec2 action_at{origin.x + g.action.x, origin.y + g.action.y + lift};
    if (v.importing) {
        action.icon = icon::kClose;
        if (chip(k, "##usb_cancel", "Cancel", action_at, action)) {
            port.cancel_import();
        }
    } else {
        action.icon = icon::kLoad;
        if (chip(k, "##usb_import_all", "Import all", action_at, action)) {
            port.import_all();
        }
    }
    const Box body = box_at(origin, g.body);
    if (!v.present || v.list.empty()) {
        const char* text = !v.present   ? "The USB stick is not plugged in"
                           : v.scanning ? "Looking for songs"
                                        : "No songs on this stick";
        label_at(k, dl, k.regular, k.s(tok::kBody),
                 {body.x0, body.y0, body.x1, body.y0 + k.s(tok::kHit)}, LabelAlign::Left,
                 col::kText2, text);
        return;
    }
    ImGui::SetCursorScreenPos({body.x0, body.y0});
    ImGui::BeginChild("##usb-list", {body.w(), body.h()}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    const float step = usb_row_geometry(body.w(), 0.0f, k.u).step;
    for (std::size_t i = 0; i < v.list.size(); ++i) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const float row_h = draw_usb_row(k, port, v, i, at, body.w());
        ImGui::SetCursorScreenPos(at);
        ImGui::Dummy({body.w(), row_h});
    }
    if (v.truncated) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        label_at(k, ImGui::GetWindowDrawList(), k.regular, k.s(tok::kCaption),
                 {at.x, at.y, at.x + body.w(), at.y + step}, LabelAlign::Left, col::kText2,
                 "More songs than are listed here");
        ImGui::Dummy({body.w(), step});
    }
    drag_scroll(k);
    ImGui::EndChild();
}

} // namespace etude::app::ui
