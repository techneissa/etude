// SPDX-License-Identifier: GPL-3.0-or-later
// The "What's new" card after an update: over the dimmed screen under the top row, a title, the
// release notes of each new version, newest first, scrolling, and under them "Release notes" and
// "Close". Headings stand as headings and bullets as bullets; words wrap, none is cut. With no
// notes it says which version is running, with the two buttons. Where there is no browser,
// "Release notes" shows the page's QR code in the card (draw_link_sheet). Takes the popup sizes
// (tokens_popup.hpp).
#pragma once

#include "about_port.hpp"
#include "kit_core.hpp"

#include <string>
#include <vector>

namespace etude::app::ui {

// What the card shows (the app owns it).
struct WhatsNewView {
    std::string title;               // "What's new in 1.2.3", or "Updated to 1.2.3" with no notes
    std::string version;             // the one running
    std::vector<VersionNotes> notes; // newest first
    std::string release_page;
};

class WhatsNewCard {
  public:
    // Draws the card for `view` (null: none) on a screen `display` big (points) whose top row
    // ends at `top`. True when "Close" was tapped.
    bool draw(Kit& k, const WhatsNewView* view, ImVec2 display, float top);
    bool up() const { return up_; }

  private:
    // One wrapped line of the body, placed from the body's top.
    struct Line {
        std::string text;
        float x = 0.0f;
        float y = 0.0f;
        float h = 0.0f;
        float size = 0.0f;
        bool bold = false;
        bool dim = false;
        bool dot = false; // a bullet's dot stands before it
    };
    void lay_out(const Kit& k, const WhatsNewView& v, float width, int step);
    void draw_body(Kit& k, ImVec2 pos, ImVec2 size, bool came);

    bool up_ = false;
    float shown_ = 0.0f;
    // The body cut into lines for one width and type step.
    std::vector<Line> lines_;
    float lines_w_ = -1.0f;
    float lines_unit_ = -1.0f;
    float body_h_ = 0.0f;
};

} // namespace etude::app::ui
