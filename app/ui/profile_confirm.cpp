// SPDX-License-Identifier: GPL-3.0-or-later
// Deleting a profile from its edit sheet: the Delete button beside the colours, and the confirm that
// takes the sheet's place (profile_layout.hpp's plan_profile_confirm).
#include "profile_ui.hpp"

#include "crash_layout.hpp" // wrap_report
#include "icon_audit.hpp"
#include "icons.hpp"
#include "kit_buttons.hpp"
#include "kit_card.hpp"
#include "kit_colour.hpp"
#include "kit_core.hpp"
#include "kit_press.hpp"
#include "kit_state.hpp"
#include "kit_text.hpp"
#include "tap.hpp"
#include "tokens.hpp"
#include "tokens_popup.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace etude::app::ui {

namespace pt = profile_tok;

// Delete, at the left end of the colours' row. A profile that cannot be deleted shows it dimmed and
// says why: a tap on it puts the reason in a toast, and the sheet's title row carries it too.
void ProfileUi::draw_delete(Kit& k, ImDrawList* dl, const ProfileInfo& info,
                            const ProfileSheetPlan& plan) {
    const ProfileResult can = info.set != nullptr ? info.set->check_delete(edit_id_)
                                                  : ProfileResult::NotReady;
    const bool allowed = can == ProfileResult::Ok && info.ready;
    const bool tapped_it = action_button(k, "##profile-delete", icon::kTrash, "Delete",
                                         {plan.del.x0, plan.del.y0}, {plan.del.w(), plan.del.h()},
                                         allowed, false, true);
    if (!allowed && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) &&
        ImGui::IsMouseClicked(0) && *profile_delete_reason(can) != '\0') {
        k.say_free(profile_delete_reason(can));
    }
    if (plan.form == SheetForm::Full && *profile_delete_reason(can) != '\0') {
        const Box slot{plan.title.x0 + plan.title.w() * 0.5f, plan.title.y0, plan.title.x1, plan.title.y1};
        label_at(k, dl, k.regular, k.s(tok::kCaption), slot, LabelAlign::Right, col::kText3,
                 profile_delete_reason(can));
    }
    if (tapped_it) {
        start_confirm();
    }
}

namespace {

// "Delete <name>?" in the heading's width: one line, or more for a long name (it wraps, it is never
// cut). Over the keyboard (`tight`) there is no room for a second line: a name that does not fit
// one line gives way to "Delete this profile?", and the field's hint still names it.
std::vector<std::string> heading_lines(const Kit& k, const Profile& who, float title_pt, float room,
                                       bool tight) {
    const auto wrap = [&](const std::string& text) {
        return wrap_report(text, room, [&](const std::string& line) {
            return label_width(k.bold, k.s(title_pt), line.c_str());
        });
    };
    std::vector<std::string> lines = wrap("Delete " + who.name + "?");
    if (tight && lines.size() > 1) {
        lines = wrap("Delete this profile?");
        if (lines.size() > 1) {
            lines = wrap("Delete profile?");
        }
    }
    return lines;
}

// What is lost: the whole sentence where there is room for two lines, a shorter one where not.
std::string lost_words(const Profile& who, bool roomy) {
    return roomy
               ? who.name + "'s runs, scores, streaks and badges will be deleted from this device."
               : "Deletes " + who.name + "'s runs, scores, streaks and badges.";
}

} // namespace

// What is lost, across the card at over body size, and (Roomy) the heading with the avatar.
void ProfileUi::draw_confirm_words(Kit& k, ImDrawList* dl, const Profile& who,
                                   const ProfileConfirmPlan& plan) {
    if (plan.form == ConfirmForm::Roomy) {
        profile_avatar(k, dl, {plan.avatar.cx(), plan.avatar.cy()}, plan.avatar.w(), who);
    }
    // The heading, at the plan's size, on one line or two.
    const std::vector<std::string> heading = heading_lines(k, who, plan.title_pt, plan.title.w(), plan.form == ConfirmForm::Tight);
    const float title_lh = k.s(plan.title_pt) * pt::kConfirmLineRatio;
    for (std::size_t i = 0; i < heading.size(); ++i) {
        const float y = plan.title.y0 + static_cast<float>(i) * title_lh;
        const Box slot = heading.size() == 1 ? plan.title : Box{plan.title.x0, y, plan.title.x1, y + title_lh};
        label_at(k, dl, k.bold, k.s(plan.title_pt), slot, LabelAlign::Left, col::kText, heading[i].c_str());
    }
    const float size = k.s(profile_confirm_text(plan.step));
    // What is lost over the lines but the last (the whole sentence when there is room for two, a
    // shorter one when there is one), then, on a line of its own, bold and red, the warning.
    const std::string said = lost_words(who, plan.form == ConfirmForm::Roomy);
    const int body_lines = plan.lines - 1; // none when the room is short: the heading says it
    if (body_lines > 0) {
        // One block over the lines' slots, centred, so a short sentence leaves no blank line
        // under it; a long one gets smaller type.
        const Box slots{plan.line[0].x0, plan.line[0].y0, plan.line[0].x1,
                        plan.line[static_cast<std::size_t>(body_lines - 1)].y1};
        const SteppedLines lines =
            face_lines(k.regular, size, k.s(tok::kCaption), said, slots.w(), slots.h());
        label_lines(k, dl, k.regular, lines.size, slots, LabelAlign::Left, col::kText2,
                    *lines.lines);
    }
    // The warning is on the trailing side, at the card's right edge.
    label_at(k, dl, k.bold, size, plan.line[static_cast<std::size_t>(body_lines)], LabelAlign::Right,
             col::kWarning, "This can't be undone.");
}

// The field the name is typed in: its hint says what to type; a tap on it raises the keyboard under a
// finger, as the sheet's name field does.
void ProfileUi::draw_confirm_field(Kit& k, ImDrawList* dl, const Profile& who,
                                   const ProfileConfirmPlan& plan) {
    const float clear_w = osk::clear_room(k, !confirm_text_.empty());
    const bool pressed = press_area(
        k, "##profile-delete-name",
        {plan.field.x0, plan.field.y0, plan.field.x1 - clear_w, plan.field.y1});
    const osk::FieldPress press = osk::field_press(k, pressed);
    confirm_edits_.press(press.hold, plan.field);
    State st = item_state(k, false);
    st.focus = st.focus || focused_;
    draw_state(k, dl, "##profile-delete-name", plan.field, plan.field, st, Idle::Fill);
    audit::note("##profile-delete-name", {plan.field.x0, plan.field.y0}, {plan.field.x1, plan.field.y1},
                InkKind::Target);
    const float inner = k.s(tok::kS3);
    std::string hint = "Type " + who.name + " to confirm";
    // A field two lines do not fit asks for "the name" where the card says it above.
    const bool named =
        plan.form == ConfirmForm::Roomy || plan.lines > 1 ||
        heading_lines(k, who, plan.title_pt, plan.title.w(), true).front().find(who.name) !=
            std::string::npos;
    if (named && wrapped_count(k.regular, label_size(k.s(tok::kCaption)), hint,
                               plan.field.w() - 2.0f * inner) > 2) {
        hint = "Type the name";
    }
    osk::field_text(k, dl,
                    {plan.field.x0 + inner, plan.field.y0, plan.field.x1 - std::max(inner, clear_w),
                     plan.field.y1},
                    confirm_text_, hint.c_str(), focused_, pt::kNameText);
    osk::field_clear(k, "##profile-delete-clear", plan.field, confirm_text_);
    if (press.tap) {
        focused_ = true;
        keys_ = osk::by_touch();
        keyboard_.reset(true);
    }
}

// "Delete <name>?", what is lost, the field to type the name in, Cancel at the left and Delete at the
// right. Delete is off until the field holds the name, exactly. The keyboard is the sheet's.
void ProfileUi::draw_confirm(Kit& k, const ProfileInfo& info, const Box& display, float top_y,
                             float anchor_x) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const Profile* who = info.set != nullptr ? info.set->find(edit_id_) : nullptr;
    if (who == nullptr || info.set->check_delete(edit_id_) != ProfileResult::Ok) {
        confirming_ = false; // it was deleted or became the only one under us
        return;
    }
    osk::want_text();
    const osk::FieldRules rules{osk::FieldKind::Text, kMaxProfileNameBytes, 0};
    osk::Typed typed;
    if (focused_) {
        typed = osk::feed_keyboard(confirm_text_, rules);
    }
    if (typed.any) {
        keys_ = false; // a computer keyboard is in use: the on-screen one steps aside
    }
    confirm_edits_.follow(true, confirm_gen_);
    confirm_edits_.observe(confirm_text_);
    const float full = profile_keyboard_height(display.x1, display.y1, k.u, k.u_min);
    const float shown = full * keyboard_.step(k, keys_);
    const float keys_top = keys_ ? display.y1 - full : display.y1 - shown;
    // The tight card's warning stands at the right of the heading's row: it is as wide as its words.
    const float warning_w =
        label_width(k.bold, k.s(profile_confirm_text(tok::wide_step(display.w()))),
                    "This can't be undone.") +
        1.0f;
    const auto planned = [&](int title_lines, int said_lines) {
        return plan_profile_confirm(anchor_x, top_y, display, k.u, keys_top, title_lines, warning_w,
                                    said_lines, k.u_min);
    };
    ProfileConfirmPlan plan = planned(1, 1);
    // A long name's heading takes more lines: the card is planned again with them.
    const auto lines = static_cast<int>(
        heading_lines(k, *who, plan.title_pt, plan.title.w(), plan.form == ConfirmForm::Tight).size());
    if (lines > 1 && plan.form == ConfirmForm::Roomy) {
        plan = planned(lines, 1);
    }
    // So with the tight card's line of what is lost, which has one line unless it asks for more.
    if (plan.form == ConfirmForm::Tight && plan.lines > 1) {
        const auto said = static_cast<int>(wrapped_count(
            k.regular, label_size(k.s(tok::kCaption)), lost_words(*who, false), plan.line[0].w()));
        if (said > 1) {
            plan = planned(1, said);
        }
    }
    covers_top_ = plan.card.y0 < top_y - 0.5f;
    const Box c = plan.card;
    sheet_card(k, dl, {c.x0, c.y0}, {c.x1, c.y1}, k.s(tok::kRadiusSheet), col::kSurface);
    k.toast_avoid({c.x0, c.y0, c.w(), c.h()});
    draw_confirm_words(k, dl, *who, plan);
    draw_confirm_field(k, dl, *who, plan);
    last_match_ = confirms_profile_name(confirm_text_, who->name);
    const float face_h = plan.step > 0 ? tok::kFace * tok::popup_grow(plan.step) : 0.0f;
    const float label_pt =
        plan.step > 0 ? tok::popup_type(tok::kLabel, plan.step, tok::PopupText::Button) : 0.0f;
    const bool cancel = action_button(k, "##profile-delete-cancel", icon::kClose, "Cancel",
                                      {plan.cancel.x0, plan.cancel.y0},
                                      {plan.cancel.w(), plan.cancel.h()}, true, false, false, false,
                                      nullptr, face_h, label_pt);
    bool remove = action_button(k, "##profile-delete-confirm", icon::kTrash, "Delete",
                                {plan.remove.x0, plan.remove.y0}, {plan.remove.w(), plan.remove.h()},
                                info.ready && last_match_, false, true, false, nullptr, face_h,
                                label_pt);
    if (shown > 0.0f) {
        const bool done = keyboard_.draw(k, {0.0f, display.y1 - shown, display.x1, display.y1}, full,
                                         confirm_text_, rules);
        remove = remove || (done && info.ready && confirms_profile_name(confirm_text_, who->name));
        if (keyboard_.take_hide()) {
            keys_ = false;
        }
    }
    confirm_edits_.draw(k, confirm_text_, {display.x0, display.y0, display.x1, keys_top});
    remove = remove || (typed.done && info.ready && confirms_profile_name(confirm_text_, who->name));
    if (cancel || typed.cancel) {
        confirming_ = false;
        focused_ = true; // the sheet's name field takes the typing again
        keys_ = false;
    } else if (remove) {
        choice_ = {ProfileAction::Delete, edit_id_, {}, 0, -1};
        confirming_ = false;
        end_sheet(false);
    }
}

void ProfileUi::start_confirm() {
    confirming_ = true;
    confirm_text_.clear();
    last_match_ = false;
    focused_ = true;
    keys_ = osk::by_touch();
    keyboard_.reset(true);
    ++confirm_gen_;
}

// The developer's way to a shot: the sheet (or its confirm) for the household's last or first
// profile, once the profiles are in.
void ProfileUi::run_demo(const ProfileInfo& info) {
    const Demo demo = std::exchange(demo_, Demo::None);
    const std::span<const Profile> all = info.set->all();
    if (all.empty()) {
        return;
    }
    const Profile& who = demo == Demo::EditFirst ? all.front() : all.back();
    start_sheet(&who, info.goal_minutes);
    keys_ = false;
    if (demo == Demo::DeleteLast || demo == Demo::DeleteKeys || demo == Demo::DeleteTyped) {
        start_confirm();
        keys_ = demo == Demo::DeleteKeys;
        confirm_text_ = demo == Demo::DeleteKeys ? "Dan" : demo == Demo::DeleteTyped ? who.name : "";
    }
}

} // namespace etude::app::ui
