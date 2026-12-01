// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/arabic_text.hpp"

#include "library_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <numeric>
#include <utility>
#include <vector>

namespace etude {

namespace {

// ---- Letters

// One letter and its presentation forms from `isolated` on: isolated, then final for a letter that
// joins the one before it (2), then initial and medial for one that joins on both sides (4).
struct Letter {
    char32_t letter;
    char32_t isolated;
    int forms;
};

// In code point order.
constexpr Letter kLetters[] = {
    {0x0621, 0xFE80, 1}, {0x0622, 0xFE81, 2}, {0x0623, 0xFE83, 2}, {0x0624, 0xFE85, 2},
    {0x0625, 0xFE87, 2}, {0x0626, 0xFE89, 4}, {0x0627, 0xFE8D, 2}, {0x0628, 0xFE8F, 4},
    {0x0629, 0xFE93, 2}, {0x062A, 0xFE95, 4}, {0x062B, 0xFE99, 4}, {0x062C, 0xFE9D, 4},
    {0x062D, 0xFEA1, 4}, {0x062E, 0xFEA5, 4}, {0x062F, 0xFEA9, 2}, {0x0630, 0xFEAB, 2},
    {0x0631, 0xFEAD, 2}, {0x0632, 0xFEAF, 2}, {0x0633, 0xFEB1, 4}, {0x0634, 0xFEB5, 4},
    {0x0635, 0xFEB9, 4}, {0x0636, 0xFEBD, 4}, {0x0637, 0xFEC1, 4}, {0x0638, 0xFEC5, 4},
    {0x0639, 0xFEC9, 4}, {0x063A, 0xFECD, 4}, {0x0641, 0xFED1, 4}, {0x0642, 0xFED5, 4},
    {0x0643, 0xFED9, 4}, {0x0644, 0xFEDD, 4}, {0x0645, 0xFEE1, 4}, {0x0646, 0xFEE5, 4},
    {0x0647, 0xFEE9, 4}, {0x0648, 0xFEED, 2}, {0x0649, 0xFEEF, 2}, {0x064A, 0xFEF1, 4},
    {0x0671, 0xFB50, 2}, {0x0677, 0xFBDD, 1}, {0x0679, 0xFB66, 4}, {0x067A, 0xFB5E, 4},
    {0x067B, 0xFB52, 4}, {0x067E, 0xFB56, 4}, {0x067F, 0xFB62, 4}, {0x0680, 0xFB5A, 4},
    {0x0683, 0xFB76, 4}, {0x0684, 0xFB72, 4}, {0x0686, 0xFB7A, 4}, {0x0687, 0xFB7E, 4},
    {0x0688, 0xFB88, 2}, {0x068C, 0xFB84, 2}, {0x068D, 0xFB82, 2}, {0x068E, 0xFB86, 2},
    {0x0691, 0xFB8C, 2}, {0x0698, 0xFB8A, 2}, {0x06A4, 0xFB6A, 4}, {0x06A6, 0xFB6E, 4},
    {0x06A9, 0xFB8E, 4}, {0x06AD, 0xFBD3, 4}, {0x06AF, 0xFB92, 4}, {0x06B1, 0xFB9A, 4},
    {0x06B3, 0xFB96, 4}, {0x06BA, 0xFB9E, 2}, {0x06BB, 0xFBA0, 4}, {0x06BE, 0xFBAA, 4},
    {0x06C0, 0xFBA4, 2}, {0x06C1, 0xFBA6, 4}, {0x06C5, 0xFBE0, 2}, {0x06C6, 0xFBD9, 2},
    {0x06C7, 0xFBD7, 2}, {0x06C8, 0xFBDB, 2}, {0x06C9, 0xFBE2, 2}, {0x06CB, 0xFBDE, 2},
    {0x06CC, 0xFBFC, 4}, {0x06D0, 0xFBE4, 4}, {0x06D2, 0xFBAE, 2}, {0x06D3, 0xFBB0, 2}};

constexpr char32_t kLam = 0x0644;
constexpr char32_t kTatweel = 0x0640;
constexpr char32_t kZeroWidthJoiner = 0x200D;

const Letter* find_letter(char32_t cp) {
    const Letter* at = std::lower_bound(std::begin(kLetters), std::end(kLetters), cp,
                                        [](const Letter& l, char32_t c) { return l.letter < c; });
    return at != std::end(kLetters) && at->letter == cp ? at : nullptr;
}

// The vowel and other marks that sit on a letter and do not break its join.
bool is_arabic_mark(char32_t cp) {
    return (cp >= 0x0610 && cp <= 0x061A) || (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670 ||
           (cp >= 0x06D6 && cp <= 0x06DC) || (cp >= 0x06DF && cp <= 0x06E4) || cp == 0x06E7 ||
           cp == 0x06E8 || (cp >= 0x06EA && cp <= 0x06ED) || (cp >= 0x08CA && cp <= 0x08FF);
}

// Invisible characters that only steer joining and direction.
bool is_format_control(char32_t cp) {
    return cp == 0x061C || (cp >= 0x200B && cp <= 0x200F) || (cp >= 0x202A && cp <= 0x202E) ||
           (cp >= 0x2066 && cp <= 0x2069);
}

bool joins_to_next(char32_t cp) {
    const Letter* l = find_letter(cp);
    return cp == kTatweel || cp == kZeroWidthJoiner || (l != nullptr && l->forms == 4);
}

bool joins_to_previous(char32_t cp) {
    const Letter* l = find_letter(cp);
    return cp == kTatweel || cp == kZeroWidthJoiner || (l != nullptr && l->forms >= 2);
}

// The ligature of lam and `alef` (isolated; the final one follows), or 0.
char32_t lam_alef(char32_t alef) {
    switch (alef) {
    case 0x0622:
        return 0xFEF5;
    case 0x0623:
        return 0xFEF7;
    case 0x0625:
        return 0xFEF9;
    case 0x0627:
        return 0xFEFB;
    default:
        return 0;
    }
}

// Whether any code point of `text` passes `is`, without allocating. Only the lead bytes of the
// Arabic blocks are decoded: D8 to DD, E0 (U+08xx) and EF (the presentation forms).
template <class Is> bool any_arabic(std::string_view text, const Is& is) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto b = static_cast<unsigned char>(text[i]);
        if ((b >= 0xD8 && b <= 0xDD) || b == 0xE0 || b == 0xEF) {
            char32_t cp = 0;
            if (decode_utf8(text, i, cp) != 0 && is(cp)) {
                return true;
            }
        }
    }
    return false;
}

// ---- Direction

// The classes of the Unicode bidirectional algorithm used here: no embeddings or isolates.
enum class Bidi : std::uint8_t { L, R, AL, EN, AN, ES, ET, CS, NSM, WS, ON };

Bidi bidi_class(char32_t cp) {
    if (is_arabic_mark(cp) || (cp >= 0x0300 && cp <= 0x036F) || (cp >= 0xFE00 && cp <= 0xFE0F)) {
        return Bidi::NSM;
    }
    if ((cp >= 0x0600 && cp <= 0x0605) || (cp >= 0x0660 && cp <= 0x0669) || cp == 0x066B ||
        cp == 0x066C) {
        return Bidi::AN;
    }
    if (cp >= 0x06F0 && cp <= 0x06F9) {
        return Bidi::EN;
    }
    if (cp == 0x066A) {
        return Bidi::ET;
    }
    if (cp == 0x060C) {
        return Bidi::CS;
    }
    if (cp >= 0x0590 && cp <= 0x05FF) {
        return Bidi::R; // Hebrew
    }
    if ((cp >= 0x0600 && cp <= 0x06FF) || (cp >= 0x0750 && cp <= 0x077F) ||
        (cp >= 0x08A0 && cp <= 0x08FF) || (cp >= 0xFB50 && cp <= 0xFDFF) ||
        (cp >= 0xFE70 && cp <= 0xFEFC)) {
        return Bidi::AL;
    }
    if (cp < 0x80) {
        if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z')) {
            return Bidi::L;
        }
        if (cp >= '0' && cp <= '9') {
            return Bidi::EN;
        }
        if (cp == '+' || cp == '-') {
            return Bidi::ES;
        }
        if (cp == '#' || cp == '$' || cp == '%') {
            return Bidi::ET;
        }
        if (cp == ',' || cp == '.' || cp == '/' || cp == ':') {
            return Bidi::CS;
        }
        return cp == ' ' || cp == '\t' ? Bidi::WS : Bidi::ON;
    }
    if (cp == 0xA0) {
        return Bidi::CS;
    }
    if ((cp >= 0xA2 && cp <= 0xA5) || cp == 0xB0 || cp == 0xB1 || (cp >= 0x20A0 && cp <= 0x20CF)) {
        return Bidi::ET;
    }
    if (cp == 0xB2 || cp == 0xB3 || cp == 0xB9) {
        return Bidi::EN;
    }
    if (cp == 0xAA || cp == 0xB5 || cp == 0xBA) {
        return Bidi::L;
    }
    if ((cp >= 0x2000 && cp <= 0x200A) || cp == 0x3000) {
        return Bidi::WS;
    }
    // Punctuation, symbols, the music signs and the icons; every other character is a letter of a
    // left-to-right script.
    if (cp <= 0xBF || cp == 0xD7 || cp == 0xF7 || (cp >= 0x2010 && cp <= 0x2BFF) ||
        (cp >= 0x2E00 && cp <= 0x2E7F) || (cp >= 0x3001 && cp <= 0x303F) ||
        (cp >= 0xE000 && cp <= 0xF8FF) || cp == 0xFFFD) {
        return Bidi::ON;
    }
    return Bidi::L;
}

char32_t mirrored(char32_t cp) {
    static constexpr std::u32string_view kPairs = U"()[]{}<>«»‹›";
    const std::size_t at = kPairs.find(cp);
    return at == std::u32string_view::npos ? cp : kPairs[at ^ 1u];
}

// The direction a class counts as beside a neutral: numbers count as right-to-left.
Bidi side(Bidi c) { return c == Bidi::L ? Bidi::L : Bidi::R; }

bool is_neutral(Bidi c) { return c == Bidi::ON || c == Bidi::WS; }

bool is_strong(Bidi c) { return c == Bidi::L || c == Bidi::R || c == Bidi::AL; }

// The first strong class of `text`, which sets the direction it is read in (rules P2 and P3);
// L when it has none.
Bidi first_strong(std::u32string_view text) {
    for (char32_t cp : text) {
        const Bidi c = bidi_class(cp);
        if (is_strong(c)) {
            return c == Bidi::L ? Bidi::L : Bidi::R;
        }
    }
    return Bidi::L;
}

// Gives every run of classes that pass `in` the class `of(first, past_last)` answers.
template <class In, class Of> void set_runs(std::vector<Bidi>& cls, const In& in, const Of& of) {
    for (std::size_t i = 0; i < cls.size();) {
        if (!in(cls[i])) {
            ++i;
            continue;
        }
        std::size_t end = i;
        while (end < cls.size() && in(cls[end])) {
            ++end;
        }
        const Bidi take = of(i, end);
        std::fill(cls.begin() + static_cast<std::ptrdiff_t>(i),
                  cls.begin() + static_cast<std::ptrdiff_t>(end), take);
        i = end;
    }
}

// Rules W1 to W7: marks, numbers and the signs beside them.
void resolve_weak(std::vector<Bidi>& cls, Bidi base) {
    const std::size_t n = cls.size();
    Bidi before = base;
    Bidi strong = base;
    for (Bidi& c : cls) {
        if (c == Bidi::NSM) {
            c = before;
        }
        before = c;
        if (is_strong(c)) {
            strong = c;
        } else if (c == Bidi::EN && strong == Bidi::AL) {
            c = Bidi::AN;
        }
    }
    std::replace(cls.begin(), cls.end(), Bidi::AL, Bidi::R);
    // W4: one separator inside a number.
    for (std::size_t i = 1; i + 1 < n; ++i) {
        const bool same = cls[i - 1] == cls[i + 1];
        if (same && cls[i - 1] == Bidi::EN && (cls[i] == Bidi::ES || cls[i] == Bidi::CS)) {
            cls[i] = Bidi::EN;
        } else if (same && cls[i - 1] == Bidi::AN && cls[i] == Bidi::CS) {
            cls[i] = Bidi::AN;
        }
    }
    // W5 and W6: signs beside a number belong to it; the other separators are neutrals.
    set_runs(
        cls, [](Bidi c) { return c == Bidi::ET; },
        [&](std::size_t from, std::size_t end) {
            const bool number =
                (from > 0 && cls[from - 1] == Bidi::EN) || (end < n && cls[end] == Bidi::EN);
            return number ? Bidi::EN : Bidi::ON;
        });
    strong = base;
    for (Bidi& c : cls) {
        if (c == Bidi::ES || c == Bidi::CS) {
            c = Bidi::ON;
        }
        // W7
        if (c == Bidi::L || c == Bidi::R) {
            strong = c;
        } else if (c == Bidi::EN && strong == Bidi::L) {
            c = Bidi::L;
        }
    }
}

// The pairs of brackets in `text`, in the order they open.
std::vector<std::pair<std::size_t, std::size_t>> bracket_pairs(std::u32string_view text) {
    std::vector<std::size_t> open;
    std::vector<std::pair<std::size_t, std::size_t>> pairs;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == U'(' || text[i] == U'[' || text[i] == U'{') {
            open.push_back(i);
        } else if (text[i] == U')' || text[i] == U']' || text[i] == U'}') {
            for (std::size_t k = open.size(); k-- > 0;) {
                if (mirrored(text[open[k]]) == text[i]) {
                    pairs.emplace_back(open[k], i);
                    open.resize(k);
                    break;
                }
            }
        }
    }
    std::sort(pairs.begin(), pairs.end());
    return pairs;
}

// Rule N0: a pair of brackets takes one direction.
void resolve_brackets(std::u32string_view text, std::vector<Bidi>& cls, Bidi base) {
    for (const auto& [from, to] : bracket_pairs(text)) {
        bool same = false;
        bool other = false;
        for (std::size_t i = from + 1; i < to; ++i) {
            if (!is_neutral(cls[i])) {
                (side(cls[i]) == base ? same : other) = true;
            }
        }
        if (!same && !other) {
            continue;
        }
        Bidi take = base;
        if (!same) {
            for (std::size_t i = from; i-- > 0;) {
                if (!is_neutral(cls[i])) {
                    take = side(cls[i]);
                    break;
                }
            }
        }
        cls[from] = take;
        cls[to] = take;
    }
}

// Rules N1 and N2: neutrals between two of one direction take it, else the line's.
void resolve_neutrals(std::vector<Bidi>& cls, Bidi base) {
    set_runs(cls, is_neutral, [&](std::size_t from, std::size_t end) {
        const Bidi left = from > 0 ? side(cls[from - 1]) : base;
        const Bidi right = end < cls.size() ? side(cls[end]) : base;
        return left == right ? left : base;
    });
}

// Rules I1, I2 and L1: how deep in the other direction each character stands. `original` has the
// classes as they were, for the spaces at the end.
std::vector<int> levels_of(const std::vector<Bidi>& cls, const std::vector<Bidi>& original,
                           Bidi base) {
    const int base_level = base == Bidi::L ? 0 : 1;
    std::vector<int> level(cls.size(), base_level);
    for (std::size_t i = 0; i < cls.size(); ++i) {
        const bool number = cls[i] == Bidi::EN || cls[i] == Bidi::AN;
        if (base_level == 0) {
            level[i] = cls[i] == Bidi::R ? 1 : number ? 2 : 0;
        } else {
            level[i] = cls[i] == Bidi::L || number ? 2 : 1;
        }
    }
    for (std::size_t i = cls.size(); i-- > 0 && original[i] == Bidi::WS;) {
        level[i] = base_level;
    }
    return level;
}

// Rules L2 and L4: `text` from the left, appended to `out`. A mark stays after its letter in the
// string turned round, that is before it from the left: the Arabic font draws a mark to the right
// of where it stands, over that letter.
void append_reordered(std::u32string_view text, const std::vector<int>& level, std::string& out) {
    const std::size_t n = text.size();
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t{0});
    // Levels are 0 to 2: turn every run at 2 or deeper, then every run at 1 or deeper.
    for (int turn = 2; turn >= 1; --turn) {
        for (std::size_t i = 0; i < n;) {
            if (level[order[i]] < turn) {
                ++i;
                continue;
            }
            std::size_t end = i;
            while (end < n && level[order[end]] >= turn) {
                ++end;
            }
            std::reverse(order.begin() + static_cast<std::ptrdiff_t>(i),
                         order.begin() + static_cast<std::ptrdiff_t>(end));
            i = end;
        }
    }
    for (std::size_t i : order) {
        append_utf8(out, level[i] % 2 != 0 ? mirrored(text[i]) : text[i]);
    }
}

// One field from the left, appended to `out`.
void order_field(std::u32string_view text, std::string& out) {
    std::vector<Bidi> cls(text.size());
    std::transform(text.begin(), text.end(), cls.begin(), bidi_class);
    const bool turns =
        std::any_of(cls.begin(), cls.end(), [](Bidi c) { return c == Bidi::R || c == Bidi::AL; });
    if (!turns) {
        for (char32_t cp : text) {
            append_utf8(out, cp);
        }
        return;
    }
    const std::vector<Bidi> original = cls;
    const Bidi base = first_strong(text);
    resolve_weak(cls, base);
    resolve_brackets(text, cls, base);
    resolve_neutrals(cls, base);
    append_reordered(text, levels_of(cls, original, base), out);
}

// The length of the separator between two fields that starts at `i`, or 0.
std::size_t separator_at(std::u32string_view text, std::size_t i) {
    if (text[i] == U'\n') {
        return 1;
    }
    return text.substr(i, 3) == U" \u00B7 " ? 3 : 0;
}

} // namespace

// ---- Public functions

bool needs_arabic_shaping(std::string_view text) {
    return any_arabic(text, [](char32_t cp) { return find_letter(cp) != nullptr; });
}

bool has_right_to_left(std::string_view text) {
    return any_arabic(text, [](char32_t cp) { return bidi_class(cp) == Bidi::AL; });
}

bool ends_at_left(std::string_view line) {
    if (!has_right_to_left(line)) {
        return false;
    }
    Bidi first = Bidi::ON;
    Bidi last = Bidi::ON;
    for (std::size_t i = 0; i < line.size();) {
        char32_t cp = 0;
        const std::size_t n = decode_utf8(line, i, cp);
        const Bidi c = n > 0 ? bidi_class(cp) : Bidi::ON;
        if (is_strong(c)) {
            first = first == Bidi::ON ? c : first;
            last = c;
        }
        i += n > 0 ? n : 1;
    }
    return first != Bidi::L && last != Bidi::L;
}

void shape_arabic_into(std::string_view text, std::string& out) {
    out.clear();
    const std::u32string in = code_points(text);
    const std::size_t n = in.size();
    char32_t before = 0; // the last character that is not a mark
    for (std::size_t i = 0; i < n; ++i) {
        const char32_t cp = in[i];
        if (is_arabic_mark(cp)) {
            append_utf8(out, cp);
            continue;
        }
        const char32_t previous = before;
        before = cp;
        const Letter* letter = find_letter(cp);
        if (letter == nullptr) {
            if (!is_format_control(cp)) {
                append_utf8(out, cp);
            }
            continue;
        }
        const bool back = letter->forms >= 2 && joins_to_next(previous);
        std::size_t next = i + 1;
        while (next < n && is_arabic_mark(in[next])) {
            ++next;
        }
        if (const char32_t ligature = cp == kLam && next < n ? lam_alef(in[next]) : 0;
            ligature != 0) {
            append_utf8(out, ligature + (back ? 1 : 0));
            for (std::size_t mark = i + 1; mark < next; ++mark) {
                append_utf8(out, in[mark]);
            }
            before = in[next]; // an alef joins nothing after it
            i = next;
            continue;
        }
        const bool ahead = letter->forms == 4 && next < n && joins_to_previous(in[next]);
        const char32_t form = ahead ? (back ? 3 : 2) : (back ? 1 : 0);
        append_utf8(out, letter->isolated + form);
    }
}

void visual_order_into(std::string_view line, std::string& out) {
    out.clear();
    if (!has_right_to_left(line)) {
        out.append(line);
        return;
    }
    const std::u32string all = code_points(line);
    const std::u32string_view text = all;
    std::size_t from = 0;
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t separator = separator_at(text, i);
        if (separator == 0) {
            ++i;
            continue;
        }
        order_field(text.substr(from, i - from), out);
        for (std::size_t k = i; k < i + separator; ++k) {
            append_utf8(out, text[k]);
        }
        i += separator;
        from = i;
    }
    order_field(text.substr(from), out);
}

} // namespace etude
