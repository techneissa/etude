// SPDX-License-Identifier: GPL-3.0-or-later
// The "Add songs" page: the Phone row with its switch, and under it, while the server is on, the QR
// code, the address, the PIN, what it is doing and the time left; then the network folder and the
// USB stick as two tiles. Each tile, and "Find songs on the web" in the sheet's header, opens a
// view of its own over the page (add_songs_sources.hpp). The
// page only reads the UploadPort's and SourcesPort's views and sets their switches and actions: the
// server and the readers run on threads of their own (app/upload_controller.hpp,
// app/sources_controller.hpp).
#include "pages.hpp"

#include "add_songs_sources.hpp"
#include "icons.hpp"
#include "qr_draw.hpp"
#include "upload_port.hpp"

#include "item_probe.hpp"
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_detail_rows.hpp"
#include "kit_rows.hpp"
#include "kit_text.hpp"
#include "tokens.hpp"
#include "tokens_phone.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace etude::app::ui {

namespace {

// The most lines the page's hint takes.
constexpr int kHintLines = 3;

// Seconds as "9:42".
void clock_text(char* out, std::size_t size, int seconds) {
    seconds = std::max(seconds, 0);
    std::snprintf(out, size, "%d:%02d", seconds / 60, seconds % 60);
}

Box box_at(ImVec2 origin, const Rect& r) {
    return {origin.x + r.x, origin.y + r.y, origin.x + r.right(), origin.y + r.bottom()};
}

// "PIN" and its four digits, in the boxes the layout gave them.
void draw_pin(Kit& k, ImDrawList* dl, ImVec2 origin, const InfoGeometry& in,
              const std::string& pin) {
    label_at(k, dl, k.regular, k.s(tok::kBody), box_at(origin, in.pin_label), LabelAlign::Left,
             col::kText2, "PIN");
    for (std::size_t i = 0; i < 4; ++i) {
        const Box box = box_at(origin, in.pin[i]);
        dl->AddRectFilled({box.x0, box.y0}, {box.x1, box.y1}, u32(col::kFill),
                          k.s(tok::kRadiusControl));
        dl->AddRect({box.x0, box.y0}, {box.x1, box.y1}, u32(col::kHairline),
                    k.s(tok::kRadiusControl), 0, k.s(tok::kHairline));
        const char digit[2] = {i < pin.size() ? pin[i] : '-', '\0'};
        label_at(k, dl, k.bold, k.s(tok::kDisplay), box, LabelAlign::Centre, col::kText, digit);
    }
}

// The page's words that are put together from parts: once a frame, for its sizing and its drawing.
struct PageWords {
    std::string network; // the tiles' detail lines
    std::string usb;
    std::string number;    // "or <address>"
    std::string receiving; // "Receiving <file>"
};

// `head` ("Receiving <file>") on as many lines as it takes beside the percent.
const std::vector<std::string>& receiving_lines(const Kit& k, const std::string& head,
                                                float slot_w) {
    const float size = k.s(tok::kBody);
    const float percent_w = label_width(k.regular, size, "100%") + k.s(tok::kS2);
    return wrapped_lines(k.regular, size, head, slot_w - percent_w);
}

// The height of the file's lines over the bar, and of all `draw_receiving` draws.
float receiving_head_height(const Kit& k, std::size_t lines) {
    return std::max(k.s(tok::kS5), lines_height(k.s(tok::kBody), lines));
}
float receiving_height(const Kit& k, std::size_t lines) {
    return receiving_head_height(k, lines) + 2.0f * k.s(tok::kS1) + k.s(phone_tok::kBarH) +
           k.s(tok::kS5);
}

// The file coming in: its name and percent over a bar, then how far along the visit is.
void draw_receiving(Kit& k, ImDrawList* dl, const Box& slot, const UploadView& v,
                    const std::string& receiving) {
    const float line = k.s(tok::kS5);
    const float size = k.s(tok::kBody);
    char percent[16];
    std::snprintf(percent, sizeof percent, "%d%%", v.percent);
    const std::vector<std::string>& head = receiving_lines(k, receiving, slot.w());
    const float head_h = receiving_head_height(k, head.size());
    label_lines(k, dl, k.regular, size, {slot.x0, slot.y0, slot.x1, slot.y0 + head_h},
                LabelAlign::Left, col::kText, head);
    label_at(k, dl, k.regular, size, {slot.x0, slot.y0, slot.x1, slot.y0 + head_h},
             LabelAlign::Right, col::kText, percent);
    const float bar_y = slot.y0 + head_h + k.s(tok::kS1);
    const float bar_h = k.s(phone_tok::kBarH);
    dl->AddRectFilled({slot.x0, bar_y}, {slot.x1, bar_y + bar_h}, u32(col::kFill), bar_h);
    const float fill = std::clamp(static_cast<float>(v.percent) / 100.0f, 0.0f, 1.0f);
    dl->AddRectFilled({slot.x0, bar_y}, {slot.x0 + slot.w() * fill, bar_y + bar_h},
                      u32(col::kAccent), bar_h);
    char left[16];
    clock_text(left, sizeof left, v.remaining_s);
    char status[64];
    std::snprintf(status, sizeof status, "%d received \u00b7 %s left", v.received, left);
    const float low = bar_y + bar_h + k.s(tok::kS1);
    label_at(k, dl, k.regular, size, {slot.x0, low, slot.x1, low + line}, LabelAlign::Left,
             col::kText2, status);
}

// The card: the code on the left, the address, the PIN and the state on the right; under each
// other when the page is too narrow for both.
void phone_card(Kit& k, ImVec2 origin, const AddSongsGeometry& g, const UploadView& v,
                const PageWords& page) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Box card_box = box_at(origin, g.card);
    card(k, dl, {card_box.x0, card_box.y0}, {card_box.x1, card_box.y1}, k.s(tok::kRadiusCard),
         col::kFill, ImDrawFlags_RoundCornersAll, 0.0f);
    const Box qr = box_at(origin, g.qr);
    draw_qr(k, dl, {qr.x0, qr.y0}, qr.w(), qr_for(v.url));
    const InfoGeometry& in = g.info;
    label_lines(k, dl, k.bold, in.name_size, box_at(origin, in.name), LabelAlign::Left, col::kText,
                wrapped_lines(k.bold, in.name_size, v.name_address, in.name.w));
    label_lines(k, dl, k.regular, k.s(tok::kBody), box_at(origin, in.number), LabelAlign::Left,
                col::kText2, wrapped_lines(k.regular, k.s(tok::kBody), page.number, in.number.w));
    draw_pin(k, dl, origin, in, v.pin);
    const Box status = box_at(origin, in.status);
    if (v.receiving) {
        draw_receiving(k, dl, status, v, page.receiving);
        return;
    }
    const ChipOpts ready{icon::kWifi, nullptr, true, false};
    chip(k, "##phone_ready", "Ready", {status.x0, status.y0}, ready);
    char left[16];
    clock_text(left, sizeof left, v.remaining_s);
    const std::string text = std::string("Off in ") + left;
    const float next = status.x0 + chip_width(k, icon::kWifi, "Ready") + k.s(tok::kS2);
    const ChipOpts timer{icon::kClock, nullptr, false, false};
    chip(k, "##phone_left", text, {next, status.y0}, timer);
}

} // namespace

namespace {

// The first frame of a visit to the page: Samba and the stick are read again (on their threads),
// and a view left open on the last visit is closed. The very first visit keeps what a developer
// flag opened.
void on_page_visit(SourcesPort& sources) {
    static int last_frame = -10;
    static bool visited = false;
    const int frame = ImGui::GetFrameCount();
    if (frame - last_frame > 1) {
        sources.recheck();
        if (visited) {
            sources.clear_network_password();
            sources.set_open(SourcesSheet::None);
        }
        visited = true;
    }
    last_frame = frame;
}

// The page's geometry, its rows grown where their words take more lines than they hold.
AddSongsGeometry page_geometry(Kit& k, const UploadView& v, SourcesPort& sources, float w,
                               float body_h, bool with_card, float below_head,
                               const std::string& detail, PageWords& page) {
    const AddSongsGeometry plain = add_songs_geometry(w, body_h, k.u, with_card, below_head);
    AddSongsWords words;
    words.head = switch_detail_words_height(k, "Phone", detail.c_str(), plain.head.text.w);
    const float tile_w = plain.tiles[0].w;
    const float room = tile_w - 3.0f * k.s(tok::kS3) - k.s(tok::kIconLg);
    page.network = network_tile_detail(k, sources.network(), room);
    page.usb = usb_tile_detail(sources.usb());
    words.tile =
        std::max(detail_tile_words_height(k, "Network folder", page.network.c_str(), tile_w),
                 detail_tile_words_height(k, "USB stick", page.usb.c_str(), tile_w));
    if (with_card) {
        const InfoGeometry& in = plain.info;
        const auto lines = [&](ImFont* font, float size, const std::string& text, float room_w) {
            return lines_height(size, wrapped_lines(font, size, text, room_w).size());
        };
        words.name = lines(k.bold, in.name_size, v.name_address, in.name.w);
        page.number = "or " + v.number_address;
        words.number = lines(k.regular, k.s(tok::kBody), page.number, in.number.w);
        if (v.receiving) {
            page.receiving = "Receiving " + v.file;
            words.status =
                receiving_height(k, receiving_lines(k, page.receiving, in.status.w).size());
        }
    }
    return add_songs_geometry(w, body_h, k.u, with_card, below_head, words);
}

// The two tiles under the card or the hint.
void source_tiles(Kit& k, SourcesPort& sources, ImVec2 origin, const AddSongsGeometry& g,
                  const PageWords& page) {
    // The tiles' boxes, for the settings check to tap.
    for (std::size_t i = 0; i < 2; ++i) {
        const Box tile = box_at(origin, g.tiles[i]);
        probe::add_rect(i == 0 ? "##network-tile" : "##usb-tile", {tile.x0, tile.y0},
                        {tile.x1, tile.y1});
    }
    const NetworkView& net = sources.network();
    if (detail_tile(k, "##network", icon::kDrive, "Network folder", page.network.c_str(), origin,
                    g.tiles[0], net.state != ShareState::Shared)) {
        sources.set_open(SourcesSheet::Network);
    }
    const UsbView& usb = sources.usb();
    if (detail_tile(k, "##usb", icon::kUsb, "USB stick", page.usb.c_str(), origin, g.tiles[1],
                    !usb.present)) {
        if (usb.present && usb.songs > 0) {
            sources.set_open(SourcesSheet::Usb);
        } else {
            k.say(!usb.present   ? "Plug in a USB stick with songs on it"
                  : usb.scanning ? "Looking at the stick"
                                 : "There are no songs on this stick");
        }
    }
}

} // namespace

void page_add_songs(Kit& k, UiModel& model, int columns) {
    (void)model;
    static NullUploadPort none;
    static NullSourcesPort no_sources;
    UploadPort& port = k.upload != nullptr ? *k.upload : none;
    SourcesPort& sources = k.sources != nullptr ? *k.sources : no_sources;
    on_page_visit(sources);
    if (sources.open() == SourcesSheet::Web) {
        page_find_songs(k, sources, columns >= 2);
        return;
    }
    if (sources.open() != SourcesSheet::None) {
        const ImVec2 start = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;
        const float height = ImGui::GetContentRegionAvail().y;
        if (sources.open() == SourcesSheet::Network) {
            draw_network_sheet(k, sources, start, width, height);
        } else {
            draw_usb_list(k, sources, start, width, height);
        }
        ImGui::SetCursorScreenPos(start);
        ImGui::Dummy({width, height});
        return;
    }
    const UploadView& v = port.view();
    // What the Phone row says under its name.
    std::string detail;
    ImVec4 ink = col::kAccent;
    if (!v.on) {
        detail = v.note.empty() ? "Off" : v.note;
        ink = v.note.empty() ? col::kText2 : col::kWarning;
    } else if (!v.ready) {
        detail = "Starting";
    } else if (v.url.empty()) {
        detail = "Not on a network yet";
        ink = col::kWarning;
    } else if (v.receiving) {
        detail = "Receiving";
    } else if (v.received > 0) {
        detail = "Last: " + std::to_string(v.received) +
                 (v.received == 1 ? " song added" : " songs added");
    } else {
        detail = "Ready";
    }
    // A narrow sheet's header button reaches over the Phone row: this keeps their dead gap.
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + k.s(tok::kS1));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const bool with_card = v.on && v.ready && !v.url.empty();
    // Without the card the page says in a line or two what to do; the tiles come after it.
    const char* hint =
        !v.on ? "Turn it on, scan the code with your phone's camera and type the PIN. "
                "It turns itself off after 10 minutes."
        : v.ready && !with_card
            ? "Connect the Pi to your home network, with Wi-Fi or a cable, then turn "
              "Phone off and on again."
            : "";
    const float body_h = ImGui::GetContentRegionAvail().y;
    const float hint_h = *hint != '\0' ? help_text_height(k, hint, w, kHintLines) : 0.0f;
    PageWords page;
    const AddSongsGeometry g =
        page_geometry(k, v, sources, w, body_h, with_card,
                      hint_h > 0.0f ? hint_h + k.s(tok::kS2) : 0.0f, detail, page);
    bool on = v.on;
    if (switch_row_detail(k, icon::kPhone, "Phone", detail.c_str(), ink, &on, g.head)) {
        port.set_on(on);
    }
    if (with_card) {
        phone_card(k, origin, g, v, page);
    } else if (hint_h > 0.0f) {
        ImGui::SetCursorScreenPos({origin.x, origin.y + g.head.row.h + k.s(tok::kS2)});
        help_text(k, hint, col::kText2, kHintLines);
    }
    source_tiles(k, sources, origin, g, page);
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({w, g.height});
}

} // namespace etude::app::ui
