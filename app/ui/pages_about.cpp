// SPDX-License-Identifier: GPL-3.0-or-later
// The About page: one row with the app's icon, its name and version and the links (GitHub and Buy
// Me a Coffee), the Updates in two boxes, and the row of icon colours. The Updates are the status
// box (one status line, what is new in an update that is out and its button, a failure's short line
// with its (!) for the whole reason) and the settings box (the switches for the daily check and for
// beta versions, "Check now" and when the last check was); side by side in a wide window, else one
// under the other. Where the page does not fit it is split in two panes switched from the header
// (pages_split.hpp): the top row and the Updates, then Song Sources and the icon colours. The page
// only reads the AboutPort's view and calls its actions: the check runs
// on a thread of its own (app/update_service.hpp). Laid out by about_layout.hpp. On a machine with
// no browser a tap on a link opens a sheet with the address's QR code (pages_about_link.cpp). The
// icon colours (pages_about_icons.cpp) come under the Updates, not under the icon, so that on a
// small panel the update status stays in view. A row under the header opens Song Sources
// (pages_song_sources.cpp) in the page's place.
#include "pages.hpp"

#include "about_layout.hpp"
#include "about_port.hpp"
#include "brand_marks.hpp"
#include "icon_audit.hpp"
#include "icons.hpp"
#include "kit_internal.hpp"
#include "pages_split.hpp"

#include "../update_status.hpp"
#include "kit_buttons.hpp"
#include "kit_card.hpp"
#include "kit_chip.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_icon.hpp"
#include "kit_press.hpp"
#include "kit_rows.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "tap.hpp"
#include "tokens.hpp"
#include "tokens_phone.hpp"

#include "etude/update_feed.hpp"
#include "etude/version.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <string>
#include <vector>

namespace etude::app::ui {

namespace {

constexpr const char* kGithubName = "techneissa";
constexpr std::size_t kNotesShown = 4; // notes of the update that is out

// A status row's words, wrapped, kept until what they were made from changes.
struct Wrapped {
    bool over = false; // the two lines a row holds did not take the words
    std::string from;
    ImFont* font = nullptr;
    float size = 0.0f;
    float room = -1.0f;
    std::vector<std::string> lines;
};

// `text` on the row's two lines where each fits `room`, else on as many as it takes.
const Wrapped& wrapped(Wrapped& slot, ImFont* font, float size, const std::string& text,
                       float room) {
    if (slot.font != font || slot.size != size || slot.room != room || slot.from != text) {
        slot.font = font;
        slot.size = size;
        slot.room = room;
        slot.from = text;
        const auto width = [&](const std::string& line) {
            return label_width(font, size, line.c_str());
        };
        slot.lines = wrap_words(text, room, 2, width);
        slot.over = std::any_of(slot.lines.begin(), slot.lines.end(),
                                [&](const std::string& line) { return width(line) > room; });
        if (slot.over) {
            slot.lines = wrapped_lines(font, size, text, room);
        }
    }
    return slot;
}

Box box_at(ImVec2 origin, const Rect& r) {
    return {origin.x + r.x, origin.y + r.y, origin.x + r.right(), origin.y + r.bottom()};
}

ImVec2 centre_of(const Box& b) { return {b.cx(), b.cy()}; }

const char* phase_icon(UpdatePhase p) {
    switch (p) {
    case UpdatePhase::UpToDate:
        return icon::kCircleCheck;
    case UpdatePhase::Available:
    case UpdatePhase::Downloading:
        return icon::kLoad;
    case UpdatePhase::Installing:
        return icon::kSettings;
    case UpdatePhase::Failed:
        return icon::kWarning;
    case UpdatePhase::Checking:
        return icon::kReset;
    case UpdatePhase::NotSetUp:
    case UpdatePhase::NotChecked:
        break;
    }
    return icon::kInfo;
}

ImVec4 phase_ink(UpdatePhase p) {
    switch (p) {
    case UpdatePhase::UpToDate:
    case UpdatePhase::Available:
    case UpdatePhase::Downloading:
    case UpdatePhase::Installing:
        return col::kAccent;
    case UpdatePhase::Failed:
        return col::kWarning;
    case UpdatePhase::NotSetUp:
    case UpdatePhase::NotChecked:
    case UpdatePhase::Checking:
        break;
    }
    return col::kText2;
}

// The first frame of a visit to the page: a link sheet or Song Sources left open on the last visit
// is closed. The very first visit keeps what a developer flag opened, and a visit asked for from
// elsewhere keeps Song Sources.
void on_page_visit(AboutPort& port) {
    static int last_frame = -10;
    static bool visited = false;
    const int frame = ImGui::GetFrameCount();
    if (frame - last_frame > 1) {
        if (visited) {
            port.set_link_sheet("");
            port.versions_page = {};
        }
        if (!port.sources.asked) {
            port.sources = {};
        }
        visited = true;
    }
    port.sources.asked = false;
    last_frame = frame;
}

std::int64_t now_seconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

void draw_header(Kit& k, ImVec2 origin, const AboutTop& g, const std::string& version,
                 etude::IconColour colour) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Box icon_box = box_at(origin, g.icon);
    draw_app_icon(k, dl, colour, IconSlot::Header, centre_of(icon_box), icon_box.w());
    const Box name = box_at(origin, g.name);
    label_at(k, dl, k.bold, k.s(tok::kTitle), name, LabelAlign::Left, col::kText, "Etude");
    const Box words = box_at(origin, g.version);
    label_lines(k, dl, k.regular, k.s(tok::kBody), words, LabelAlign::Left, col::kText2,
                wrapped_lines(k.regular, k.s(tok::kBody), version, words.w()));
}

// A link's pressable area with the face drawn under it; true on a tap.
bool link_area(Kit& k, const char* id, const Box& hit, const Box& face, State* state) {
    const bool pressed = press_area(k, id, hit);
    *state = item_state(k, false);
    draw_state(k, ImGui::GetWindowDrawList(), id, face, hit, *state, Idle::Fill,
               face.h() * 0.5f);
    return tapped(pressed);
}

// The row of two links. Returns the address tapped, or empty.
std::string draw_links(Kit& k, ImVec2 origin, const AboutTop& g) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    std::string tapped_url;
    const float face_h = k.s(tok::kFace);
    State st;

    const Box github = box_at(origin, g.github);
    const Box github_face{github.x0, github.cy() - face_h * 0.5f, github.x1,
                          github.cy() + face_h * 0.5f};
    if (link_area(k, "##about_github", github, github_face, &st)) {
        tapped_url = std::string(kRepositoryUrl);
    }
    audit::note("##about_github", {github.x0, github.y0}, {github.x1, github.y1},
                InkKind::Target);
    const ImVec4 ink = state_ink(st, col::kText);
    const float mark = k.s(about_tok::kMark);
    const float mark_x = github_face.x0 + k.s(tok::kS3) + mark * 0.5f;
    draw_brand(k, dl, Brand::GitHub, {mark_x, github_face.cy()}, mark, ink);
    const float text_x = mark_x + mark * 0.5f + k.s(tok::kS2);
    label_at(k, dl, k.regular, k.s(tok::kBody),
             {text_x, github_face.y0, github_face.x1 - k.s(tok::kS3), github_face.y1},
             LabelAlign::Left, ink, kGithubName);

    const Box coffee = box_at(origin, g.coffee);
    const Box coffee_face{coffee.cx() - face_h * 0.5f, coffee.cy() - face_h * 0.5f,
                          coffee.cx() + face_h * 0.5f, coffee.cy() + face_h * 0.5f};
    if (link_area(k, "##about_coffee", coffee, coffee_face, &st)) {
        tapped_url = std::string(kBuyMeACoffeeUrl);
    }
    audit::note("##about_coffee", {coffee_face.x0, coffee_face.y0},
                {coffee_face.x1, coffee_face.y1});
    draw_brand(k, dl, Brand::BuyMeACoffee, centre_of(coffee_face), k.s(about_tok::kCup), col::kText);
    return tapped_url;
}

// The page's strings. They change with the view or, for the time of the last check, with the clock
// each half minute, so they are built then and not in every frame.
struct AboutTexts {
    UpdateView seen;
    std::int64_t slot = -1;
    bool valid = false;
    std::string status;  // the whole line; for a failure the whole reason
    std::string summary; // its short form (the same unless a failure has one)
    std::string detail;
    std::string last;
};

bool same_view(const UpdateView& a, const UpdateView& b) {
    return a.phase == b.phase && a.percent == b.percent && a.installable == b.installable &&
           a.going_back == b.going_back &&
           a.busy == b.busy && a.cancellable == b.cancellable &&
           a.last_checked_s == b.last_checked_s && a.version == b.version &&
           a.failure == b.failure && a.failure_summary == b.failure_summary && a.detail == b.detail;
}

const AboutTexts& about_texts(const UpdateView& v) {
    static AboutTexts t;
    const std::int64_t now = now_seconds();
    if (t.valid && t.slot == now / 30 && same_view(t.seen, v)) {
        return t;
    }
    t.seen = v;
    t.valid = true;
    t.slot = now / 30;
    t.status = update_status_text(v);
    if (v.phase == UpdatePhase::Downloading) {
        t.status += " · " + std::to_string(v.percent) + "%";
    }
    t.summary = v.phase == UpdatePhase::Failed && !v.failure_summary.empty() ? v.failure_summary
                                                                              : t.status;
    t.detail = v.detail;
    if (v.phase == UpdatePhase::Available && t.detail.empty() && !v.installable && !v.going_back) {
        t.detail = "Update opens the release page";
    } else if (v.phase == UpdatePhase::Available && t.detail.empty() && v.busy) {
        t.detail = "Stop the song to update";
    }
    t.last = last_checked_text(now, v.last_checked_s);
    if (t.last.empty()) {
        t.last = "Never checked";
    }
    return t;
}

// "Update" as wide as its icon, its words and a side pad each.
float update_button_width(const Kit& k) {
    return label_width(k.bold, k.s(tok::kLabel), "Update") +
           k.s(tok::kIconSm) + k.s(tok::kS2) + 2.0f * k.s(tok::kS4);
}

// The status row. A failure whose whole reason does not fit the line (`with_info`) shows its short
// form, and the whole of it opens from the status icon, a button then, in the bubble.
void draw_status(Kit& k, AboutPort& port, const UpdateView& v, const AboutTexts& t, ImVec2 origin,
                 const AboutStatus& s, const std::vector<std::string>& lines, bool failed,
                 bool downloading, bool with_info) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Box icon_box = box_at(origin, s.icon);
    if (!with_info) {
        glyph(k, dl, phase_icon(v.phase), centre_of(icon_box), k.s(tok::kIcon), phase_ink(v.phase));
    }
    const Box text = box_at(origin, s.text);
    // The words (a failure's short form behind its icon).
    const float size = k.s(tok::kBody);
    const float line_h = size * phone_tok::kLineRatio;
    const float top = text.cy() - line_h * 0.5f * static_cast<float>(lines.size());
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const float y = top + line_h * static_cast<float>(i);
        label_at(k, dl, k.regular, size, {text.x0, y, text.x1, y + line_h}, LabelAlign::Left,
                 col::kText, lines[i].c_str());
    }
    if (with_info) {
        info_button(k, t.status.c_str(), centre_of(icon_box), icon::kWarning, &col::kWarning,
                    k.s(tok::kIcon));
    }
    const bool cancellable = v.cancellable && !failed;
    if (failed || cancellable) {
        ChipOpts o;
        o.icon = failed ? icon::kReset : icon::kClose;
        o.width = s.action.w;
        o.fixed = true;
        const bool tapped_chip = chip(k, failed ? "##about_retry" : "##about_cancel",
                                      failed ? "Retry" : "Cancel",
                                      {origin.x + s.action.x, origin.y + s.action.y}, o);
        if (tapped_chip && failed) {
            v.retry_is_check ? port.check_now() : port.update_now();
        } else if (tapped_chip) {
            port.cancel();
        }
    }
    if (downloading) {
        const Box bar = box_at(origin, s.bar);
        dl->AddRectFilled({bar.x0, bar.y0}, {bar.x1, bar.y1}, u32(col::kFill), bar.h());
        const float fill = std::clamp(static_cast<float>(v.percent) / 100.0f, 0.0f, 1.0f);
        dl->AddRectFilled({bar.x0, bar.y0}, {bar.x0 + bar.w() * fill, bar.y1}, u32(col::kAccent),
                          bar.h());
    }
    if (!t.detail.empty()) {
        const Box line_box = box_at(origin, s.detail);
        label_lines(k, dl, k.regular, k.s(tok::kLabel), line_box, LabelAlign::Left, col::kText2,
                    wrapped_lines(k.regular, k.s(tok::kLabel), t.detail, line_box.w()));
    }
}

// What is new in the update that is out, and its button. `lines` is what the notes take, wrapped.
void draw_update(Kit& k, AboutPort& port, const UpdateView& v, ImVec2 origin,
                 const AboutUpdate& u, int lines) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (lines > 0) {
        label_at(k, dl, k.bold, k.s(tok::kCaption), box_at(origin, u.caption), LabelAlign::Left,
                 col::kText3, "What's new");
        const Box notes = box_at(origin, u.notes);
        const float line_h = about_tok::kNotesLineH * k.u;
        float y = notes.y0;
        for (std::size_t i = 0; i < std::min(v.notes.size(), kNotesShown); ++i) {
            for (const std::string& line :
                 wrapped_lines(k.regular, k.s(tok::kLabel), v.notes[i], notes.w())) {
                label_at(k, dl, k.regular, k.s(tok::kLabel), {notes.x0, y, notes.x1, y + line_h},
                         LabelAlign::Left, col::kText2, line.c_str());
                y += line_h;
            }
        }
    }
    const Box button = box_at(origin, u.button);
    // Only from the idle screen: while a song plays or a run is on, the button waits.
    const bool enabled = !(v.installable && v.busy);
    if (v.going_back) { // the way back from a beta: the confirm names the version first
        if (v.installable &&
            action_button(k, "##about_update", icon::kHistory, "Go Back", {button.x0, button.y0},
                          {button.w(), button.h()}, enabled, true)) {
            port.versions_page = {};
            port.versions_page.open = true;
            port.versions_page.confirm = v.version;
            port.versions_page.from_update = true;
        }
    } else if (action_button(k, "##about_update", icon::kLoad, "Update", {button.x0, button.y0},
                             {button.w(), button.h()}, enabled, true)) {
        port.update_now();
    }
}

// Whether the time of the last check does not fit beside "Check now" in a box `w` wide.
bool check_stacks(const Kit& k, const AboutTexts& t, float w) {
    return label_width(k.regular, k.s(tok::kLabel), t.last.c_str()) >
           about_check_row(w, k.u).text.w;
}

// "Check now" and when the last check was: a row `w` wide at the cursor.
void check_row(Kit& k, AboutPort& port, const UpdateView& v, const AboutTexts& t, float w) {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const AboutCheckRow g = about_check_row(w, k.u, check_stacks(k, t, w));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Box text = box_at(origin, g.text);
    glyph(k, dl, icon::kClock, {origin.x + k.s(tok::kS3) + k.s(tok::kIcon) * 0.5f, text.cy()},
          k.s(tok::kIcon), col::kText3);
    label_lines(k, dl, k.regular, k.s(tok::kLabel), text, LabelAlign::Left, col::kText2,
                wrapped_lines(k.regular, k.s(tok::kLabel), t.last, text.w()));
    ChipOpts o;
    o.icon = icon::kReset;
    o.width = g.button.w;
    o.fixed = true;
    o.live = can_check_now(v);
    if (chip(k, "##about_check", "Check now", {origin.x + g.button.x, origin.y + g.button.y}, o)) {
        port.check_now();
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({w, g.row.h});
}

// The settings box: a card with "Check automatically", "Beta versions" and the check row in it, `w`
// wide.
void settings_box(Kit& k, UiModel& model, AboutPort& port, const UpdateView& v, const AboutTexts& t,
                  ImVec2 origin, float w, float height) {
    const AboutSettings g = about_settings(w, k.u, check_stacks(k, t, w));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    card(k, dl, origin, {origin.x + w, origin.y + height}, k.s(tok::kRadiusCard), col::kFill,
         ImDrawFlags_RoundCornersAll, 0.0f);
    ImGui::SetCursorScreenPos(origin);
    ImGui::BeginChild("##about_settings", {w, height}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                          ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0.0f, 0.0f});
    ImGui::SetCursorScreenPos({origin.x, origin.y + g.switch_row.y});
    catalogue_sweep::drawn(Setting::UpdateAutoCheck);
    bool automatic = model.app.update_auto_check;
    if (switch_row(k, icon::kHistory, "Check automatically", &automatic,
                   "Looks for a new version once a day. It never installs by itself.")) {
        model.app.update_auto_check = automatic;
        port.set_auto_check(automatic);
    }
    ImGui::Dummy({w, g.beta_row.y - g.switch_row.bottom()});
    catalogue_sweep::drawn(Setting::UpdateBetaVersions);
    bool betas = model.app.update_beta_versions;
    if (switch_row(k, icon::kSparks, "Beta versions", &betas,
                   "Also offers early versions, which may have bugs.")) {
        model.app.update_beta_versions = betas;
        port.set_beta_versions(betas);
    }
    ImGui::Dummy({w, g.check_row.y - g.beta_row.bottom()});
    check_row(k, port, v, t, w);
    ImGui::PopStyleVar();
    ImGui::EndChild();
}

// The Updates: the status box (the status row and, for an update that is out, its notes and button)
// and the settings box, side by side where the page is wide or `beside` asks (a split page's pane,
// which has less height than two boxes stacked take), else one under the other.
void updates_boxes(Kit& k, UiModel& model, AboutPort& port, const UpdateView& v,
                   const AboutTexts& t, float w, bool with_settings, bool beside) {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const bool failed = v.phase == UpdatePhase::Failed;
    const bool downloading = v.phase == UpdatePhase::Downloading;
    const bool available = v.phase == UpdatePhase::Available;
    const bool with_action = failed || (v.cancellable && !failed);
    const float settings_w = about_boxes(w, k.u, 0.0f, 0.0f, beside).settings.w;
    // Only its height matters below.
    const AboutSettings settings = about_settings(w, k.u, check_stacks(k, t, settings_w));
    const float settings_h = with_settings ? settings.height : 0.0f;
    const AboutBoxes widths = about_boxes(w, k.u, 0.0f, settings_h, beside);
    const float status_w = with_settings ? widths.status.w : w; // alone it has the page
    const bool wide = widths.side_by_side;
    // The reason goes behind its icon when it does not fit the line.
    const AboutStatus plain = about_status(status_w, k.u, with_action, downloading, 0);
    const bool with_info =
        failed && label_width(k.regular, k.s(tok::kBody), t.status.c_str()) > plain.text.w;
    const std::string& words = with_info ? t.summary : t.status;
    const AboutStatus first = about_status(status_w, k.u, with_action, downloading, 0, with_info);
    static Wrapped beside_slot;
    const bool below =
        with_action && wrapped(beside_slot, k.regular, k.s(tok::kBody), words, first.text.w).over;
    // The widths first, then the lines the words and the detail take at them.
    const AboutStatus widths_only =
        about_status(status_w, k.u, with_action, downloading, 0, with_info, below);
    static Wrapped words_slot;
    const int text_lines = static_cast<int>(
        wrapped(words_slot, k.regular, k.s(tok::kBody), words, widths_only.text.w).lines.size());
    const int detail_lines =
        t.detail.empty() ? 0
                         : static_cast<int>(wrapped_lines(k.regular, k.s(tok::kLabel), t.detail,
                                                          widths_only.detail.w)
                                                .size());
    const AboutStatus s = about_status(status_w, k.u, with_action, downloading, detail_lines,
                                       with_info, below, text_lines);
    const float button_w = wide ? update_button_width(k) : 0.0f;
    const float notes_w = about_update(status_w, k.u, s.height, 1, button_w).notes.w;
    int lines = 0;
    for (std::size_t i = 0; available && i < std::min(v.notes.size(), kNotesShown); ++i) {
        lines += static_cast<int>(
            wrapped_lines(k.regular, k.s(tok::kLabel), v.notes[i], notes_w).size());
    }
    const AboutUpdate up = about_update(status_w, k.u, s.height, lines, button_w);
    const float status_h = available ? s.height + up.height : s.height + k.s(tok::kS1);
    AboutBoxes b = about_boxes(w, k.u, status_h, settings_h, beside);
    if (!with_settings) {
        b.status = {0.0f, 0.0f, w, status_h};
        b.height = status_h;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 at{origin.x + b.status.x, origin.y + b.status.y};
    card(k, dl, at, {at.x + b.status.w, at.y + b.status.h}, k.s(tok::kRadiusCard), col::kFill,
         ImDrawFlags_RoundCornersAll, 0.0f);
    draw_status(k, port, v, t, at, s, words_slot.lines, failed, downloading, with_info);
    if (available) {
        draw_update(k, port, v, at, up, lines);
    }
    if (with_settings) {
        settings_box(k, model, port, v, t, {origin.x + b.settings.x, origin.y + b.settings.y},
                     b.settings.w, b.settings.h);
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({w, b.height});
}

// The top row: the icon, the name and version, and the links. A tap on a link opens it.
void about_header(Kit& k, UiModel& model, AboutPort& port) {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    static const std::string version = "Version " + std::string(app_version());
    const float name_w = label_width(k.regular, k.s(tok::kBody), kGithubName);
    // A pixel or two over what the words measure, so wrapping them to their box never breaks one.
    const float text_w = std::max(label_width(k.bold, k.s(tok::kTitle), "Etude"),
                                  label_width(k.regular, k.s(tok::kBody), version.c_str())) +
                         k.s(tok::kS1);
    const AboutTop top = about_top(w, k.u, text_w, name_w);
    draw_header(k, origin, top, version, model.app.icon_colour);
    const std::string url = draw_links(k, origin, top);
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy({w, top.height});
    if (!url.empty()) {
        port.open_link(url);
    }
}

void about_updates(Kit& k, UiModel& model, AboutPort& port, bool beside) {
    const UpdateView& v = port.update();
    updates_boxes(k, model, port, v, about_texts(v), ImGui::GetContentRegionAvail().x,
                  v.phase != UpdatePhase::NotSetUp, beside);
}

} // namespace

void page_about(Kit& k, UiModel& model, int columns, ImVec2 body) {
    static NullAboutPort none;
    AboutPort& port = k.about != nullptr ? *k.about : none;
    port.set_auto_check(model.app.update_auto_check);
    port.set_beta_versions(model.app.update_beta_versions);
    on_page_visit(port);
    if (!port.link_sheet().empty()) {
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        const float body_h = ImGui::GetContentRegionAvail().y;
        draw_link_sheet(k, port, origin, w, body_h);
        ImGui::SetCursorScreenPos(origin);
        ImGui::Dummy({w, body_h});
        return;
    }
    if (port.sources.open) {
        page_song_sources(k, port, columns >= 2);
        return;
    }
    if (port.versions_page.open) {
        page_versions(k, port);
        return;
    }
    if (!page_is_split(k, model, Page::About, columns, body)) {
        about_header(k, model, port);
        song_sources_row(k, port);
        versions_row(k, port);
        section(k, "Updates");
        about_updates(k, model, port, false);
        section(k, "Icon colour");
        about_icon_picker(k, model);
        return;
    }
    split_panes(Page::About, body, [&](int pane) {
        if (pane == 0) {
            about_header(k, model, port);
            about_updates(k, model, port, true);
        } else {
            song_sources_row(k, port);
            versions_row(k, port);
            section(k, "Icon colour");
            about_icon_picker(k, model);
        }
    });
}

} // namespace etude::app::ui
