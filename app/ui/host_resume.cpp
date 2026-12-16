// SPDX-License-Identifier: GPL-3.0-or-later
// Which screen the player is on, as the resume point names it, and opening one of those at a start
// (core resume_point.hpp lists the names).
#include "host_impl.hpp"

#include "etude/resume_point.hpp"

namespace etude::app {

const char* Ui::resume_screen() const {
    const Impl& im = *impl_;
    if (im.learn.is_open()) {
        return im.learn.resume_screen();
    }
    if (im.library.is_open()) {
        return "library";
    }
    // Settings is never reopened at a start: a run that ended there (Close Etude lives in it) starts
    // on the screen under it.
    return "play"; // the practice screen (the section editor and the cards on it are not screens of their own)
}

void Ui::open_resume_screen(std::string_view name) {
    if (!resume_screen_known(name) || name == "play") {
        return;
    }
    if (name == "library") {
        open_library();
        return;
    }
    if (name.rfind("learn", 0) == 0) {
        const std::string text(name);
        PanelTab tab = PanelTab::Learn;
        if (parse_panel_tab(text.c_str(), &tab)) {
            open_learn_panel(tab);
        }
    }
    // A Settings page named by an older resume file opens nothing.
}

} // namespace etude::app
