// SPDX-License-Identifier: GPL-3.0-or-later
#include "etude/library_collections.hpp"

#include "etude/library.hpp"

#include <algorithm>

namespace etude {

bool in_collection(std::string_view folder, std::string_view path) {
    if (path.empty()) {
        return true;
    }
    return folder.size() >= path.size() && folder.substr(0, path.size()) == path &&
           (folder.size() == path.size() || folder[path.size()] == '/');
}

bool is_inbox_folder(std::string_view folder) { return in_collection(folder, kInboxFolderName); }

bool in_inbox(std::string_view folder, bool new_import) {
    return new_import || is_inbox_folder(folder);
}

bool folder_name_before(std::string_view a, std::string_view b) {
    const std::string fa = fold_for_search(a);
    const std::string fb = fold_for_search(b);
    return fa != fb ? fa < fb : a < b;
}

void sort_collections(std::vector<Collection>& collections, bool pin_inbox) {
    std::sort(collections.begin(), collections.end(),
              [pin_inbox](const Collection& a, const Collection& b) {
                  if (pin_inbox) {
                      const bool ai = a.path == kInboxFolderName;
                      const bool bi = b.path == kInboxFolderName;
                      if (ai != bi) {
                          return ai;
                      }
                  }
                  if (a.name != b.name) {
                      return folder_name_before(a.name, b.name);
                  }
                  return a.path < b.path;
              });
}

void sort_folder_paths(std::vector<std::string>& folders) {
    const auto rank = [](std::string_view path) -> int {
        if (path.empty()) {
            return 0;
        }
        if (is_inbox_folder(path)) {
            return 1;
        }
        return 2;
    };
    std::sort(folders.begin(), folders.end(), [&](const std::string& a, const std::string& b) {
        const int ra = rank(a);
        const int rb = rank(b);
        if (ra != rb) {
            return ra < rb;
        }
        std::string_view va(a);
        std::string_view vb(b);
        while (!va.empty() && !vb.empty()) {
            const std::size_t sa = va.find('/');
            const std::size_t sb = vb.find('/');
            const std::string_view pa = va.substr(0, sa);
            const std::string_view pb = vb.substr(0, sb);
            if (pa != pb) {
                return folder_name_before(pa, pb);
            }
            va = sa == std::string_view::npos ? std::string_view{} : va.substr(sa + 1);
            vb = sb == std::string_view::npos ? std::string_view{} : vb.substr(sb + 1);
        }
        return va.size() < vb.size();
    });
}

void sort_library_places(std::vector<LibraryPlace>& places) {
    std::sort(places.begin(), places.end(), [](const LibraryPlace& a, const LibraryPlace& b) {
        if (a.kind != b.kind) {
            return static_cast<int>(a.kind) < static_cast<int>(b.kind);
        }
        if (a.kind == LibraryPlaceKind::Group) {
            if (a.order != b.order) {
                return a.order < b.order;
            }
            if (a.name != b.name) {
                return folder_name_before(a.name, b.name);
            }
            return a.group < b.group;
        }
        if (a.name != b.name) {
            return folder_name_before(a.name, b.name);
        }
        return a.path < b.path;
    });
}

void child_collections(std::span<const std::string> folders, std::string_view parent,
                       std::vector<Collection>& out) {
    out.clear();
    for (const std::string& f : folders) {
        if (!in_collection(f, parent) || f.size() == parent.size()) {
            continue;
        }
        const std::string_view rest =
            std::string_view(f).substr(parent.empty() ? 0 : parent.size() + 1);
        const std::string_view name = rest.substr(0, rest.find('/'));
        if (name.empty()) {
            continue;
        }
        auto it = std::find_if(out.begin(), out.end(),
                               [&](const Collection& c) { return c.name == name; });
        if (it == out.end()) {
            Collection c;
            c.name.assign(name);
            c.path = parent.empty() ? c.name : std::string(parent) + "/" + c.name;
            out.push_back(std::move(c));
            it = out.end() - 1;
        }
        ++it->songs;
    }
    sort_collections(out, parent.empty());
}

void breadcrumb(std::string_view path, std::vector<Crumb>& out) {
    out.clear();
    std::size_t start = 0;
    while (start < path.size()) {
        const std::size_t slash = path.find('/', start);
        const std::size_t end = slash == std::string_view::npos ? path.size() : slash;
        if (end > start) {
            out.push_back({path.substr(start, end - start), path.substr(0, end)});
        }
        start = end + 1;
    }
}

bool is_new_import(std::int64_t added_utc_s, std::int64_t now_utc_s, bool played, bool grouped) {
    constexpr std::int64_t kDay = 24 * 60 * 60;
    return added_utc_s > 0 && !played && !grouped && now_utc_s >= added_utc_s &&
           now_utc_s - added_utc_s < kInboxDays * kDay;
}

int alpha_slot(std::string_view folded_title) {
    for (const char ch : folded_title) {
        if (ch >= 'a' && ch <= 'z') {
            return ch - 'a';
        }
        if (ch != ' ' && ch != '"' && ch != '\'' && ch != '(' && ch != '[') {
            break; // a digit or a sign: "#"
        }
    }
    return kAlphaSlots - 1;
}

void alpha_index(std::span<const std::uint32_t> order, std::span<const std::string> folded_titles,
                 AlphaIndex& out) {
    out.fill(-1);
    for (std::size_t k = 0; k < order.size(); ++k) {
        const std::uint32_t song = order[k];
        if (song >= folded_titles.size()) {
            continue;
        }
        const int slot = alpha_slot(folded_titles[song]);
        if (out[static_cast<std::size_t>(slot)] < 0) {
            out[static_cast<std::size_t>(slot)] = static_cast<std::int32_t>(k);
        }
    }
}

int alpha_target(const AlphaIndex& index, int slot) {
    slot = std::clamp(slot, 0, kAlphaSlots - 1);
    for (int s = slot; s < kAlphaSlots; ++s) {
        if (index[static_cast<std::size_t>(s)] >= 0) {
            return s;
        }
    }
    for (int s = slot - 1; s >= 0; --s) {
        if (index[static_cast<std::size_t>(s)] >= 0) {
            return s;
        }
    }
    return -1;
}

} // namespace etude
