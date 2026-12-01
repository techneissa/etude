// SPDX-License-Identifier: GPL-3.0-or-later
// Text for the per-frame UI without heap allocation on short lines: `FitText` keeps short text in
// an inline buffer and overflows into a `std::string` without ever cutting, reusing that buffer's
// capacity across frames once warm. Plain C++, so it needs no font.
#pragma once

#include <array>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace etude::app::ui {

// A line of text in a buffer of its own, always NUL-terminated and never cut.
class FitText {
  public:
    // Lines up to this many bytes stay in the inline buffer with no heap allocation; longer lines
    // use `heap_`, which keeps its capacity once grown.
    static constexpr std::size_t kInline = 255;

    FitText() = default;

    const char* c_str() const { return on_heap_ ? heap_.c_str() : inline_.data(); }
    std::string_view view() const {
        return on_heap_ ? std::string_view(heap_) : std::string_view(inline_.data(), size_);
    }
    operator std::string_view() const { return view(); }
    std::size_t size() const { return on_heap_ ? heap_.size() : size_; }
    bool empty() const { return size() == 0; }
    friend bool operator==(const FitText& a, std::string_view b) { return a.view() == b; }

    // Replaces the text with `text`, keeping the whole string. Reuses `heap_`'s capacity when warm
    // and skips work when the text is unchanged.
    void assign(std::string_view text) {
        if (view() == text) {
            return;
        }
        if (text.size() <= kInline) {
            on_heap_ = false;
            size_ = text.size();
            if (size_ > 0) {
                std::memmove(inline_.data(), text.data(), size_);
            }
            inline_[size_] = '\0';
            return;
        }
        heap_.assign(text);
        on_heap_ = true;
    }

    // Adds `text` at the end, keeping the whole string.
    void append(std::string_view text) {
        if (text.empty()) {
            return;
        }
        if (!on_heap_ && size_ + text.size() <= kInline) {
            std::memcpy(inline_.data() + size_, text.data(), text.size());
            size_ += text.size();
            inline_[size_] = '\0';
            return;
        }
        if (!on_heap_) {
            heap_.assign(inline_.data(), size_);
            on_heap_ = true;
        }
        heap_.append(text);
    }

    void clear() {
        on_heap_ = false;
        size_ = 0;
        inline_[0] = '\0';
        heap_.clear();
    }

    // Replaces the text with printf-style output, keeping the whole formatted string.
    void format(const char* format, ...) __attribute__((format(printf, 2, 3))) {
        va_list args;
        va_start(args, format);
        va_list retry;
        va_copy(retry, args);
        const int n = std::vsnprintf(inline_.data(), inline_.size(), format, args);
        va_end(args);
        if (n < 0) {
            va_end(retry);
            clear();
            return;
        }
        const auto need = static_cast<std::size_t>(n);
        if (need < inline_.size()) {
            va_end(retry);
            on_heap_ = false;
            size_ = need;
            return;
        }
        heap_.resize(need + 1); // room for vsnprintf's NUL, then dropped
        const int wrote = std::vsnprintf(heap_.data(), need + 1, format, retry);
        va_end(retry);
        if (wrote < 0) {
            clear();
            return;
        }
        heap_.resize(need);
        on_heap_ = true;
    }

  private:
    std::array<char, kInline + 1> inline_{};
    std::string heap_;
    std::size_t size_ = 0;
    bool on_heap_ = false;
};

} // namespace etude::app::ui
