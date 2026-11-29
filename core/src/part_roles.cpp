// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/part_roles.hpp"

#include "etude/instrument.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <string_view>

namespace etude {

namespace {

bool is_letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// The runs of letters and the runs of digits of `text`, lower case ("Piano II" is "piano", "ii").
std::vector<std::string> words_of(std::string_view text) {
    std::vector<std::string> out;
    char before = ' ';
    for (const char c : text) {
        if (is_letter(c) || is_digit(c)) {
            if (!((is_letter(c) && is_letter(before)) || (is_digit(c) && is_digit(before)))) {
                out.emplace_back();
            }
            out.back() += lower(c);
        }
        before = c;
    }
    return out;
}

// The staff a MIDI track name is for: the first ':' piece of it that says something ("upper:",
// "rh:rhA", "\new:upper", "down:1"), its letters alone, lower case.
std::string staff_text(std::string_view name) {
    std::size_t from = 0;
    while (from <= name.size()) {
        const std::size_t colon = std::min(name.find(':', from), name.size());
        std::string letters;
        for (std::size_t i = from; i < colon; ++i) {
            if (is_letter(name[i])) {
                letters += lower(name[i]);
            }
        }
        if (!letters.empty() && letters != "new") {
            return letters;
        }
        from = colon + 1;
    }
    return {};
}

// The two names of a pair of piano staves, the upper first.
struct StaffNames {
    std::string_view high;
    std::string_view low;
};
constexpr std::array<StaffNames, 18> kStaffPairs{{{"upper", "lower"},
                                                  {"up", "down"},
                                                  {"right", "left"},
                                                  {"rh", "lh"},
                                                  {"righthand", "lefthand"},
                                                  {"rhstaff", "lhstaff"},
                                                  {"md", "mg"},
                                                  {"clefdesol", "clefdefa"},
                                                  {"dessus", "basse"},
                                                  {"trebleclef", "bassclef"},
                                                  {"treble", "bass"},
                                                  {"pianoup", "pianodown"},
                                                  {"pianoupper", "pianolower"},
                                                  {"pianorh", "pianolh"},
                                                  {"pianoright", "pianoleft"},
                                                  {"pianorighthand", "pianolefthand"},
                                                  {"pianotreble", "pianobass"},
                                                  {"pianohaut", "pianobas"}}};

struct StaffName {
    int pair = -1; // into kStaffPairs; -1: not a staff name
    Hand hand = Hand::Unknown;
    int player = 0; // "PriUp" is 1, "secDown" 2
    bool says_piano = false; // "pianoUp": the name says piano, whatever the program
};

StaffName exact_staff(std::string_view text) {
    for (std::size_t i = 0; i < kStaffPairs.size(); ++i) {
        if (text == kStaffPairs[i].high) {
            return {static_cast<int>(i), Hand::Right, 0};
        }
        if (text == kStaffPairs[i].low) {
            return {static_cast<int>(i), Hand::Left, 0};
        }
    }
    return {};
}

StaffName staff_name(std::string_view name) {
    std::string text = staff_text(name);
    int player = 0;
    for (const auto& [prefix, who] :
         {std::pair<std::string_view, int>{"primo", 1}, {"secondo", 2}, {"pri", 1}, {"sec", 2}}) {
        if (text.size() > prefix.size() && text.starts_with(prefix)) {
            if (exact_staff(std::string_view(text).substr(prefix.size())).pair >= 0) {
                text.erase(0, prefix.size());
                player = who;
                break;
            }
        }
    }
    StaffName found = exact_staff(text);
    // A numbered layer of a staff: "upII", "downIII", "pianoUpI".
    while (found.pair < 0 && !text.empty() && text.back() == 'i') {
        text.pop_back();
        found = exact_staff(text);
    }
    found.player = found.pair >= 0 ? player : 0;
    found.says_piano = found.pair >= 0 && text.starts_with("piano");
    return found;
}

// Everything the rules ask about one part.
struct Facts {
    bool live = false; // not a drum part
    InstrumentKind kind = InstrumentKind::Unknown;
    bool voice = false;  // surely a singer (is_surely_voice)
    StaffName staff;     // a MIDI track's
    bool paired = false; // one of two tracks named as a piano's two staves
    int player = 0;      // 1 primo, 2 secondo
    int number = 0;      // "Piano 1" or "Piano 2", before it is known to mean a player

    bool keyboard() const { return live && (kind == InstrumentKind::Keyboard || paired); }
};

// 1 for primo, 2 for secondo, 0 when the names say neither.
int named_player(const Part& part) {
    for (const std::string_view text :
         {std::string_view(part.name), std::string_view(part.instrument_name)}) {
        for (const std::string& w : words_of(text)) {
            if (w == "primo") {
                return 1;
            }
            if (w == "secondo") {
                return 2;
            }
        }
    }
    return 0;
}

// 1 or 2 for "Piano 1", "Piano II" and the like, else 0.
int piano_number(const Part& part) {
    for (const std::string_view text :
         {std::string_view(part.name), std::string_view(part.instrument_name)}) {
        const std::vector<std::string> words = words_of(text);
        for (std::size_t i = 0; i + 1 < words.size(); ++i) {
            if (words[i] != "piano" && words[i] != "pianoforte" && words[i] != "klavier") {
                continue;
            }
            if (words[i + 1] == "1" || words[i + 1] == "i") {
                return 1;
            }
            if (words[i + 1] == "2" || words[i + 1] == "ii") {
                return 2;
            }
        }
    }
    return 0;
}

std::vector<Facts> gather(const Song& song) {
    std::vector<Facts> facts(song.parts.size());
    std::array<std::array<bool, 2>, kStaffPairs.size()> sides{};
    // A staff name makes a piano only on a part that says nothing else about itself, or on one
    // whose name says piano.
    const auto may_pair = [](const Facts& f) {
        return f.live && f.staff.pair >= 0 && !f.voice &&
               (f.staff.says_piano || f.kind != InstrumentKind::Other);
    };
    for (std::size_t i = 0; i < song.parts.size(); ++i) {
        const Part& p = song.parts[i];
        Facts& f = facts[i];
        f.live = !p.drum;
        f.kind = classify_instrument(p);
        f.voice = is_surely_voice(p);
        if (p.instrument < 0) {
            f.staff = staff_name(p.name);
        }
        if (may_pair(f)) {
            sides[static_cast<std::size_t>(f.staff.pair)][f.staff.hand == Hand::Left ? 1 : 0] =
                true;
        }
        f.player = named_player(p);
        if (f.player == 0) {
            f.player = f.staff.player;
        }
        f.number = piano_number(p);
    }
    for (Facts& f : facts) {
        if (may_pair(f)) {
            const auto& pair = sides[static_cast<std::size_t>(f.staff.pair)];
            f.paired = pair[0] && pair[1];
        }
    }
    return facts;
}

// Leaves a player only on keyboard parts; true when both players have one.
bool find_players(const Song& song, std::vector<Facts>& facts) {
    std::array<int, 3> numbered{};
    for (std::size_t i = 0; i < facts.size(); ++i) {
        const Facts& f = facts[i];
        if (f.keyboard() && f.number > 0) {
            numbered[static_cast<std::size_t>(f.number)] +=
                song.parts[i].instrument >= 0 && song.parts[i].staves >= 2 ? 2 : 1;
        }
    }
    const bool by_number = numbered[1] >= 2 && numbered[2] >= 2;
    std::array<bool, 3> seen{};
    for (Facts& f : facts) {
        if (!f.keyboard()) {
            f.player = 0;
        } else if (f.player == 0 && by_number) {
            f.player = f.number;
        }
        seen[static_cast<std::size_t>(f.player)] = true;
    }
    return seen[1] && seen[2];
}

} // namespace

PartRoles part_roles(const Song& song, DuetPart duet) {
    PartRoles roles;
    const std::size_t count = song.parts.size();
    roles.accompaniment.assign(count, false);
    roles.staff_hand.assign(count, Hand::Unknown);
    std::vector<Facts> facts = gather(song);
    // Another instrument is set aside beside a part that is a keyboard by its program or name; a
    // singer also beside a piano known only by its two staff names.
    const bool keyboard = std::any_of(facts.begin(), facts.end(), [](const Facts& f) {
        return f.live && f.kind == InstrumentKind::Keyboard;
    });
    const bool piano =
        std::any_of(facts.begin(), facts.end(), [](const Facts& f) { return f.keyboard(); });
    roles.duet = find_players(song, facts);
    const int chosen = duet == DuetPart::Secondo ? 2 : 1;
    bool beside = false;
    for (std::size_t i = 0; i < count; ++i) {
        const Facts& f = facts[i];
        if (!f.live) {
            continue;
        }
        const bool other =
            !f.paired && ((keyboard && f.kind == InstrumentKind::Other) || (piano && f.voice));
        const bool other_player = roles.duet && f.player != 0 && f.player != chosen;
        roles.accompaniment[i] = other || other_player;
        beside = beside || roles.accompaniment[i];
    }
    for (std::size_t i = 0; i < count; ++i) {
        const Part& p = song.parts[i];
        if (beside && facts[i].paired && !roles.accompaniment[i]) {
            roles.staff_hand[i] = facts[i].staff.hand;
        }
        roles.accompaniment[i] = !p.drum && (roles.accompaniment[i] || p.accompaniment);
    }
    return roles;
}

bool is_duet(const Song& song) { return part_roles(song).duet; }

} // namespace etude
