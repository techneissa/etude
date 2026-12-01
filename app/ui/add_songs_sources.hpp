// SPDX-License-Identifier: GPL-3.0-or-later
// The views that replace the Add songs page's body: the network folder's sheet and the list of
// songs on the USB stick (with the words on their two tiles), and Find Songs on the Web. They draw
// from ui::SourcesPort's views and call its actions; no file is touched here. The first two are
// laid out by add_songs_layout.hpp.
#pragma once

#include "kit_core.hpp"
#include "sources_port.hpp"

#include <string>

namespace etude::app::ui {

// The tile's second line. `room` is the width the words have; a long address is dropped for a
// shorter line that fits.
std::string network_tile_detail(Kit& k, const NetworkView& view, float room);
std::string usb_tile_detail(const UsbView& view);

// Draw the view over the page's body, from `origin`, `w` wide and `body_h` tall.
void draw_network_sheet(Kit& k, SourcesPort& port, ImVec2 origin, float w, float body_h);
void draw_usb_list(Kit& k, SourcesPort& port, ImVec2 origin, float w, float body_h);

// Find Songs on the Web (pages_find_songs.cpp): the way to it at the end of the sheet's header row
// (`body.x` wide), the page at the cursor (`wide`: the list beside the chosen site, else one at a
// time), and one step back from it (false when it is not open).
void find_songs_header(Kit& k, ImVec2 body);
void page_find_songs(Kit& k, SourcesPort& port, bool wide);
bool find_songs_back(SourcesPort& port);

} // namespace etude::app::ui
