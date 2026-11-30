// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/song_versions.hpp"

#include "song_versions_internal.hpp"

#include "etude/library.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace etude {

// ---- What the file says

namespace {

struct LabelWord {
    std::string_view word;
    VersionLabel label;
};
constexpr LabelWord kLabelWords[] = {
    {"beginner", VersionLabel::Beginner},   {"beginners", VersionLabel::Beginner},
    {"novice", VersionLabel::Beginner},     {"easy", VersionLabel::Easy},
    {"easier", VersionLabel::Easy},         {"easiest", VersionLabel::Easy},
    {"simplified", VersionLabel::Easy},     {"simpler", VersionLabel::Easy},
    {"intermediate", VersionLabel::Medium}, {"medium", VersionLabel::Medium},
    {"moderate", VersionLabel::Medium},     {"advanced", VersionLabel::Hard},
    {"hard", VersionLabel::Hard},           {"harder", VersionLabel::Hard},
    {"difficult", VersionLabel::Hard},      {"expert", VersionLabel::Expert},
    {"virtuoso", VersionLabel::Expert},     {"professional", VersionLabel::Expert},
    {"original", VersionLabel::Original},   {"urtext", VersionLabel::Original},
};
// The same words in French, Italian, German, Spanish, Portuguese and Dutch, as folded. Many are
// also plain words of a title ("Sonata facile", "Mein Herz ist schwer"), so one counts only set
// apart (set_apart).
constexpr LabelWord kForeignLabelWords[] = {
    {"debutant", VersionLabel::Beginner},
    {"debutants", VersionLabel::Beginner},
    {"anfanger", VersionLabel::Beginner},
    {"principiante", VersionLabel::Beginner},
    {"principiantes", VersionLabel::Beginner},
    {"principianti", VersionLabel::Beginner},
    {"facile", VersionLabel::Easy},
    {"facil", VersionLabel::Easy},
    {"facilitato", VersionLabel::Easy},
    {"semplificato", VersionLabel::Easy},
    {"simplifie", VersionLabel::Easy},
    {"simplifiee", VersionLabel::Easy},
    {"simplificado", VersionLabel::Easy},
    {"simplificada", VersionLabel::Easy},
    {"leicht", VersionLabel::Easy},
    {"einfach", VersionLabel::Easy},
    {"vereinfacht", VersionLabel::Easy},
    {"makkelijk", VersionLabel::Easy},
    {"gemakkelijk", VersionLabel::Easy},
    {"eenvoudig", VersionLabel::Easy},
    {"mittel", VersionLabel::Medium},
    {"mittelschwer", VersionLabel::Medium},
    {"intermediaire", VersionLabel::Medium},
    {"intermedio", VersionLabel::Medium},
    {"intermediario", VersionLabel::Medium},
    {"schwer", VersionLabel::Hard},
    {"schwierig", VersionLabel::Hard},
    {"difficile", VersionLabel::Hard},
    {"dificil", VersionLabel::Hard},
    {"avanzado", VersionLabel::Hard},
    {"avancado", VersionLabel::Hard},
    {"moeilijk", VersionLabel::Hard},
};
// Words that sit beside a level word and say nothing of the piece: "easy version", "for beginners".
constexpr std::string_view kFillers[] = {"version", "ver",   "arrangement", "arr", "arranged",
                                         "edition", "level", "for",         "lvl"};
// "for" in other languages ("für Anfänger"): taken out only before a level word, since "Für
// Elise" keeps its own.
constexpr std::string_view kForeignFor[] = {"fur", "pour", "para", "per", "voor"};
// A title that names no piece.
constexpr std::string_view kGenericTitles[] = {"untitled", "song",  "track",
                                               "midi",     "music", "unknown"};

bool is_level_word(std::string_view w) { return w == "level" || w == "lvl"; }

// An en or em dash standing by itself: not a word, though its bytes read as one.
bool is_long_dash(std::string_view w) { return w == "\xE2\x80\x93" || w == "\xE2\x80\x94"; }

bool is_alnum(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c >= 0x80;
}
bool is_digit(unsigned char c) { return c >= '0' && c <= '9'; }

// A text as words: folded, split at anything that is not a letter or digit and where letters meet
// digits ("op27" is "op" and "27"), "#" and "b" signs as words.
std::vector<std::string> words_of(std::string_view text) {
    std::string folded = fold_for_search(text);
    std::vector<std::string> out;
    std::string cur;
    const auto flush = [&] {
        if (!cur.empty()) {
            out.push_back(std::move(cur));
            cur.clear();
        }
    };
    for (std::size_t i = 0; i < folded.size(); ++i) {
        const auto c = static_cast<unsigned char>(folded[i]);
        if (c == '#') {
            flush();
            out.emplace_back("sharp");
        } else if (is_alnum(c)) {
            if (!cur.empty() && is_digit(static_cast<unsigned char>(cur.back())) != is_digit(c) &&
                c < 0x80 && static_cast<unsigned char>(cur.back()) < 0x80) {
                flush();
            }
            cur += static_cast<char>(c);
        } else {
            flush();
        }
    }
    flush();
    return out;
}

VersionLabel label_in(std::span<const LabelWord> words, std::string_view w) {
    for (const LabelWord& l : words) {
        if (l.word == w) {
            return l.label;
        }
    }
    return VersionLabel::None;
}

VersionLabel label_of_level(const std::string& digits) {
    if (digits.size() != 1) {
        return VersionLabel::None;
    }
    switch (digits[0]) {
    case '1':
        return VersionLabel::Beginner;
    case '2':
        return VersionLabel::Easy;
    case '3':
        return VersionLabel::Medium;
    case '4':
        return VersionLabel::Hard;
    case '5':
        return VersionLabel::Expert;
    default:
        return VersionLabel::None;
    }
}

// The level of "lvl2" or "level3", the level word and its number as one word.
VersionLabel label_of_joined_level(std::string_view w) {
    for (const std::string_view prefix : {"level", "lvl"}) {
        if (w.size() == prefix.size() + 1 && w.starts_with(prefix)) {
            return label_of_level(std::string(1, w.back()));
        }
    }
    return VersionLabel::None;
}

} // namespace

TitleFacts facts_of_title(std::string_view title) {
    TitleFacts out;
    const std::vector<std::string> w = words_of(title);
    const std::vector<TitleToken> written = tokens_of(title);
    // The level a word names here: an English one anywhere, another language's where set apart.
    const auto level_of = [&](const std::string& word) {
        for (const TitleToken& t : written) {
            if (t.word == word && t.level != VersionLabel::None) {
                return t.level;
            }
        }
        return label_in(kLabelWords, word);
    };
    std::vector<char> gone(w.size(), 0);
    for (std::size_t i = 0; i < w.size(); ++i) {
        if (is_level_word(w[i]) && i + 1 < w.size() && all_digits(w[i + 1])) {
            const VersionLabel l = label_of_level(w[i + 1]);
            if (l != VersionLabel::None) {
                if (out.label == VersionLabel::None) {
                    out.label = l;
                }
                gone[i] = gone[i + 1] = 1;
                continue;
            }
        }
        const VersionLabel l = level_of(w[i]);
        if (l != VersionLabel::None) {
            if (out.label == VersionLabel::None) {
                out.label = l;
            }
            gone[i] = 1;
        }
    }
    // "easy version", "for beginners": the words beside a level word go with it.
    for (int pass = 0; pass < 2; ++pass) {
        for (std::size_t i = 0; i < w.size(); ++i) {
            const bool after = i > 0 && gone[i - 1] != 0;
            const bool before = i + 1 < w.size() && gone[i + 1] != 0;
            if (gone[i] == 0 && ((in_list(w[i], kFillers) && (after || before)) ||
                                 (in_list(w[i], kForeignFor) && before))) {
                gone[i] = 1;
            }
        }
    }
    // The first catalogue number: "op 27 no 2", "bwv 846", "k 331".
    for (std::size_t i = 0; i + 1 < w.size() && out.catalogue.empty(); ++i) {
        if (gone[i] != 0 || gone[i + 1] != 0 || !all_digits(w[i + 1])) {
            continue;
        }
        std::string prefix;
        if (w[i] == "op" || w[i] == "opus") {
            prefix = "op";
        } else if (w[i] == "k" || w[i] == "kv") {
            prefix = "kv";
        } else if (w[i] == "bwv" || w[i] == "hob" || w[i] == "hwv" || w[i] == "woo" ||
                   w[i] == "rv" || w[i] == "wq") {
            prefix = w[i];
        } else {
            continue;
        }
        out.catalogue = prefix + w[i + 1];
        gone[i] = gone[i + 1] = 1;
        if (prefix == "op" && i + 3 < w.size() && gone[i + 2] == 0 && w[i + 2] == "no" &&
            all_digits(w[i + 3])) {
            out.catalogue += "/" + w[i + 3];
            gone[i + 2] = gone[i + 3] = 1;
        }
    }
    for (std::size_t i = 0; i < w.size(); ++i) {
        if (gone[i] == 0 && !in_list(w[i], kStopWords) && !is_long_dash(w[i])) {
            out.core.push_back(w[i]);
        }
    }
    if (out.core.size() == 1 && in_list(out.core[0], kGenericTitles)) {
        out.core.clear();
    }
    return out;
}

VersionLabel version_label(std::string_view title, std::string_view file_name) {
    const VersionLabel l = facts_of_title(title).label;
    if (l != VersionLabel::None || file_name.empty()) {
        return l;
    }
    // The file name without its folders and extension.
    const std::size_t slash = file_name.find_last_of('/');
    std::string_view base =
        slash == std::string_view::npos ? file_name : file_name.substr(slash + 1);
    if (const std::size_t dot = base.find_last_of('.'); dot != std::string_view::npos && dot > 0) {
        base = base.substr(0, dot);
    }
    const VersionLabel named = facts_of_title(base).label;
    if (named != VersionLabel::None) {
        return named;
    }
    // "minuet_simple", "minuet-simple": "simple" set apart at the end of a file name. Anywhere
    // else it is part of the piece's name ("Simple Gifts").
    const std::vector<TitleToken> t = tokens_of(base);
    if (t.size() > 1 && t.back().word == "simple") {
        const std::size_t mark = base.find_last_not_of(' ', t.back().begin - 1);
        if (mark != std::string_view::npos &&
            std::string_view("-_([").find(base[mark]) != std::string_view::npos) {
            return VersionLabel::Easy;
        }
    }
    return VersionLabel::None;
}

std::string_view version_label_name(VersionLabel label) {
    switch (label) {
    case VersionLabel::None:
        return {};
    case VersionLabel::Beginner:
        return "Beginner";
    case VersionLabel::Easy:
        return "Easy";
    case VersionLabel::Medium:
        return "Medium";
    case VersionLabel::Hard:
        return "Hard";
    case VersionLabel::Expert:
        return "Expert";
    case VersionLabel::Original:
        return "Original";
    }
    return {};
}

std::string_view level_name(int level) {
    static constexpr std::string_view names[] = {"Easy", "Simple", "Medium", "Hard", "Expert"};
    return names[std::clamp(level, 1, 5) - 1];
}

namespace {

// A letter of either case, a digit, or a byte of a non-ASCII letter.
bool is_word_byte(char c) {
    const auto u = static_cast<unsigned char>(c);
    return is_alnum(u) || (u >= 'A' && u <= 'Z');
}

// Whether the word at `k` stands by itself: after "for" in its language ("pour débutants"), or
// alone with other level words between the ends of the text, brackets, dashes, commas or
// underscores ("(facile)", "Elise - version facile", "elise_leicht").
bool set_apart(std::string_view text, const std::vector<TitleToken>& t, std::size_t k) {
    if (k > 0 && in_list(t[k - 1].word, kForeignFor)) {
        return true;
    }
    const auto beside = [&](const TitleToken& n) {
        return in_list(n.word, kFillers) || label_in(kLabelWords, n.word) != VersionLabel::None ||
               label_in(kForeignLabelWords, n.word) != VersionLabel::None;
    };
    const auto parted = [&](std::size_t from, std::size_t to) {
        return text.substr(from, to - from).find_first_of("-_,:;|()[]{}/") !=
               std::string_view::npos;
    };
    for (std::size_t i = k; i > 0 && !parted(t[i - 1].end, t[i].begin); --i) {
        if (is_long_dash(t[i - 1].word)) {
            break;
        }
        if (!beside(t[i - 1])) {
            return false;
        }
    }
    for (std::size_t i = k; i + 1 < t.size() && !parted(t[i].end, t[i + 1].begin); ++i) {
        if (is_long_dash(t[i + 1].word)) {
            break;
        }
        if (!beside(t[i + 1])) {
            return false;
        }
    }
    return true;
}

} // namespace

std::vector<TitleToken> tokens_of(std::string_view text) {
    std::vector<TitleToken> out;
    std::size_t i = 0;
    while (i < text.size()) {
        if (!is_word_byte(text[i])) {
            ++i;
            continue;
        }
        const std::size_t begin = i;
        while (i < text.size() && is_word_byte(text[i])) {
            ++i;
        }
        // "C#": a sharp after a lone note letter belongs to the word.
        if (i - begin == 1 && i < text.size() && text[i] == '#' && text[begin] >= 'A' &&
            text[begin] <= 'G') {
            ++i;
        }
        out.push_back({begin, i, fold_for_search(text.substr(begin, i - begin))});
    }
    for (std::size_t k = 0; k < out.size(); ++k) {
        out[k].level = label_in(kLabelWords, out[k].word);
        if (out[k].level == VersionLabel::None) {
            out[k].level = label_of_joined_level(out[k].word);
            out[k].anywhere = out[k].level != VersionLabel::None;
        }
        if (out[k].level == VersionLabel::None && set_apart(text, out, k)) {
            out[k].level = label_in(kForeignLabelWords, out[k].word);
            out[k].anywhere = out[k].level != VersionLabel::None;
        }
    }
    return out;
}

// Which tokens are the title's level words and the words beside them (as facts_of_title takes
// them out).
std::vector<char> level_tokens(const std::vector<TitleToken>& t) {
    std::vector<char> gone(t.size(), 0);
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (is_level_word(t[i].word) && i + 1 < t.size() && all_digits(t[i + 1].word) &&
            label_of_level(t[i + 1].word) != VersionLabel::None) {
            gone[i] = gone[i + 1] = 1;
        } else if (t[i].level != VersionLabel::None) {
            gone[i] = 1;
        }
    }
    for (int pass = 0; pass < 2; ++pass) {
        for (std::size_t i = 0; i < t.size(); ++i) {
            const bool after = i > 0 && gone[i - 1] != 0;
            const bool before = i + 1 < t.size() && gone[i + 1] != 0;
            if (gone[i] == 0 && ((in_list(t[i].word, kFillers) && (after || before)) ||
                                 (in_list(t[i].word, kForeignFor) && before))) {
                gone[i] = 1;
            }
        }
    }
    return gone;
}

namespace {

// What parts a level word from a name, a long dash too.
constexpr std::string_view kSeparators[] = {" ",           "-", ",", ":", ";", "_", "\xE2\x80\x93",
                                            "\xE2\x80\x94"};

bool starts_with_separator(std::string_view text) {
    return std::any_of(std::begin(kSeparators), std::end(kSeparators),
                       [&](std::string_view s) { return text.starts_with(s); });
}

void trim_separators_end(std::string& text) {
    for (std::size_t i = 0; i < std::size(kSeparators);) {
        if (text.ends_with(kSeparators[i])) {
            text.erase(text.size() - kSeparators[i].size());
            i = 0;
        } else {
            ++i;
        }
    }
}

// Takes out what a removed word leaves behind: empty brackets, dashes with nothing beside them,
// spaces in a row.
std::string tidy_title(std::string text) {
    const auto replace_all = [&](std::string_view from, std::string_view to) {
        for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at)) {
            text.replace(at, from.size(), to);
        }
    };
    for (int pass = 0; pass < 3; ++pass) {
        for (const std::string_view brackets : {"()", "[]", "{}"}) {
            for (std::size_t at = text.find(brackets[0]); at != std::string::npos;
                 at = text.find(brackets[0], at)) {
                std::size_t close = at + 1;
                while (close < text.size() && text[close] == ' ') {
                    ++close;
                }
                if (close < text.size() && text[close] == brackets[1]) {
                    text.erase(at, close + 1 - at);
                } else {
                    ++at;
                }
            }
        }
        replace_all("  ", " ");
        replace_all(" - -", " -");
        replace_all("- - ", "- ");
    }
    // Neither end is left with a dash or a space.
    trim_separators_end(text);
    std::size_t front = 0;
    while (front < text.size() && starts_with_separator(std::string_view(text).substr(front))) {
        front += static_cast<unsigned char>(text[front]) < 0x80 ? 1u : 3u; // a long dash
    }
    return text.substr(front);
}

} // namespace

std::string piece_name(std::string_view title) {
    const std::vector<TitleToken> t = tokens_of(title);
    const std::vector<char> gone = level_tokens(t);
    std::string out;
    std::size_t at = 0;
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (gone[i] != 0) {
            out.append(title.substr(at, t[i].begin - at));
            at = t[i].end;
            // The separator before the word goes with it, unless words follow that it parts.
            const std::size_t next = title.find_first_not_of(' ', at);
            const std::string_view rest =
                next == std::string_view::npos ? std::string_view() : title.substr(next);
            if (rest.empty() || starts_with_separator(rest) ||
                std::string_view("()[]{}").find(rest.front()) != std::string_view::npos) {
                trim_separators_end(out);
                // A bracket after it keeps its space.
                if (!rest.empty() &&
                    std::string_view("([{").find(rest.front()) != std::string_view::npos) {
                    out += ' ';
                    at = next;
                }
            }
        }
    }
    out.append(title.substr(at));
    out = tidy_title(std::move(out));
    return out.empty() ? tidy_title(std::string(title)) : out;
}

std::string piece_title_key(std::string_view title) { return join(facts_of_title(title).core); }

std::string catalogue_number(std::string_view title) { return facts_of_title(title).catalogue; }

std::vector<std::string> composer_name_words(std::string_view name) {
    // "Surname, First names" names the surname first.
    const std::size_t comma = name.find(',');
    std::vector<std::string> surname = words_of(name.substr(0, comma));
    const auto junior = [](const std::string& w) { return w == "jr" || w == "sr"; };
    while (surname.size() > 1 &&
           (junior(surname.back()) || surname.back() == "i" || surname.back() == "ii" ||
            surname.back() == "iii" || surname.back() == "iv")) {
        surname.pop_back();
    }
    if (comma == std::string_view::npos || surname.empty()) {
        return surname;
    }
    // A given "I." is an initial, not a numeral.
    std::vector<std::string> out = words_of(name.substr(comma + 1));
    std::erase_if(out, junior);
    out.insert(out.end(), surname.begin(), surname.end());
    return out;
}

std::string composer_surname_key(std::string_view composer) {
    const std::vector<std::string> words =
        composer_name_words(composer.substr(0, composer.find('(')));
    std::string key = words.empty() ? std::string() : words.back();
    static constexpr std::string_view kNobody[] = {"traditional", "anonymous", "unknown", "various",
                                                   "trad",        "folk",      "composer"};
    if (in_list(key, kNobody)) {
        return {};
    }
    return key;
}

} // namespace etude
