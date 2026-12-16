// SPDX-License-Identifier: GPL-3.0-or-later
// Where everything on About's Versions page goes, with no ImGui in it. Sizes in points from the page
// body's top left; `u` is the kit's unit.
//
// Rules:
// - The page replaces About's body: Back at the left with the title beside it, then one card per
//   release, newest first. A card has the version and its notes at the left and one action at the
//   right (Install, Go Back, or the mark of the installed one, centred under the others' buttons),
//   `tok::kHit` tall at least, with the notes button (all of the release's notes) beside it, clear
//   of the words, which take what they leave. The action is as wide as the longest words it holds
//   ("Go Back to This Version" where the page is wide, else "Go Back").
// - A card is as tall as its words need and at least as the action needs, with `tok::kS2` between
//   cards.
// - The confirm of going back replaces the cards: Back and the title, the words (as many lines as
//   they take), then Cancel and Go Back side by side with `kDestructiveGap` between them.
#pragma once

#include "about_layout.hpp"

#include "etude/editor_layout.hpp"

#include <algorithm>

namespace etude::app::ui {

namespace versions_tok {
inline constexpr float kTitleH = tok::kBody * phone_tok::kLineRatio;
inline constexpr float kLineH = about_tok::kNotesLineH;
inline constexpr float kConfirmLineH = tok::kBody * phone_tok::kLineRatio;
inline constexpr float kButtonW = 128.0f; // Cancel, Go Back
} // namespace versions_tok

// The room the words of a card `w` wide have, with an action `action_w` wide and the notes button
// (`tok::kHit`, `tok::kHitGap` clear of the action) at its right.
inline float version_text_w(float w, float u, float action_w) {
    return std::max(0.0f, w - 3.0f * tok::kS3 * u - action_w - tok::kHit * u - tok::kHitGap * u);
}

struct VersionRowGeometry {
    Rect title;
    Rect notes;
    Rect detail;
    Rect action;
    Rect info; // the button that opens all of the release's notes
    float height = 0.0f;
};

// A card `w` wide whose version takes `title_lines` lines, its notes `note_lines` and the reason it
// cannot be installed `detail_lines`.
inline VersionRowGeometry version_row_geometry(float w, float u, float action_w, int title_lines,
                                               int note_lines, int detail_lines) {
    VersionRowGeometry g;
    const float pad = tok::kS3 * u;
    const float text_w = version_text_w(w, u, action_w);
    const float title_h = static_cast<float>(std::max(title_lines, 1)) * versions_tok::kTitleH * u;
    const float notes_h = static_cast<float>(std::max(note_lines, 0)) * versions_tok::kLineH * u;
    const float detail_h = static_cast<float>(std::max(detail_lines, 0)) * versions_tok::kLineH * u;
    const float hit = tok::kHit * u;
    g.height = std::max(hit, title_h + notes_h + detail_h) + 2.0f * pad;
    g.title = {pad, pad, text_w, title_h};
    g.notes = {pad, g.title.bottom(), text_w, notes_h};
    g.detail = {pad, g.notes.bottom(), text_w, detail_h};
    g.action = {w - pad - action_w, (g.height - hit) * 0.5f, action_w, hit};
    g.info = {g.action.x - tok::kHitGap * u - hit, g.action.y, hit, hit};
    return g;
}

// The confirm in a body `w` by `body_h`: the head, the words on `text_lines` lines, and the buttons.
struct VersionConfirmGeometry {
    SubviewGeometry head;
    Rect text;
    Rect cancel;
    Rect go;
};

inline VersionConfirmGeometry version_confirm_geometry(float w, float body_h, float u, int text_lines) {
    VersionConfirmGeometry g;
    g.head = subview_geometry(w, body_h, u, false);
    const Rect body = g.head.body;
    const float gap = tok::kS3 * u;
    const float text_h = static_cast<float>(std::max(text_lines, 1)) * versions_tok::kConfirmLineH * u;
    g.text = {body.x, body.y, body.w, text_h};
    const float hit = tok::kHit * u;
    const float button_w = std::min(versions_tok::kButtonW * u, std::max(hit, (body.w - kDestructiveGap * u) * 0.5f));
    const float y = g.text.bottom() + gap;
    g.cancel = {body.x, y, button_w, hit};
    g.go = {g.cancel.right() + kDestructiveGap * u, y, button_w, hit};
    return g;
}

} // namespace etude::app::ui
