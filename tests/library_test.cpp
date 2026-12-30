// SPDX-License-Identifier: GPL-3.0-or-later
// The song library: entries by content hash, song prefs, groups, the file mover,
// restoring a saved song by its hash, opening a song off the frame thread, and copying songs from a
// stick (a temporary folder) into the Inbox.
#include "../app/bundled_songs.hpp"
#include "../app/library_binding.hpp"
#include "../app/library_files.hpp"
#include "../app/song_library.hpp"
#include "../app/usb_import.hpp"
#include "../app/usb_scan.hpp"
#include "etude/arabic_text.hpp"
#include "etude/content_hash.hpp"
#include "etude/library.hpp"
#include "etude/library_groups.hpp"
#include "etude/library_search.hpp"
#include "etude/midi_file.hpp"
#include "etude/session_restore.hpp"
#include "etude/song_key.hpp"
#include "etude/song_prefs.hpp"
#include "etude/song_versions.hpp"
#include "library_row.hpp"
#include "smf_builder.hpp"
#include "song_opener.hpp"
#include "upload_test_support.hpp"
#include <algorithm>
#include <chrono>
#include <doctest/doctest.h>
#include <future>
#include <new>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

using namespace etude;
using etude::test::Bytes;
using etude::test::Track;
using namespace etude::app;
using namespace upload_test;

namespace {

SongEntry entry_of(const Bytes& bytes, std::string_view file_name = "song.mid") {
    LibraryLoad r = load_library_entry(bytes, file_name);
    REQUIRE(r.ok);
    return r.entry;
}

SongPrefEdit edit(std::uint64_t hash, SongPrefEdit::Field field, std::string text = {}, bool on = false) {
    SongPrefEdit e;
    e.hash = hash;
    e.field = field;
    e.text = std::move(text);
    e.on = on;
    return e;
}

GroupEdit group_edit(GroupEdit::Kind kind, std::uint64_t id, std::uint64_t hash, std::string name = {}, int position = 0) {
    GroupEdit e;
    e.kind = kind;
    e.group.id = id;
    e.group.name = std::move(name);
    e.group.position = position;
    e.hash = hash;
    return e;
}

// A read song with the facts the sort reads.
LibraryItem song(std::uint64_t hash, std::string title, int half_stars, bool left, int keys) {
    LibraryItem item;
    item.relative = title + ".mid";
    item.stamp = hash * 7 + 1;
    item.state = EntryState::Loaded;
    item.entry.hash = hash;
    item.entry.title = std::move(title);
    item.entry.half_stars = half_stars;
    item.entry.difficulty = level_of_half_stars(half_stars);
    item.entry.right_notes = 20;
    item.entry.left_notes = left ? 10 : 0;
    item.entry.right_keys = keys;
    item.entry.left_keys = left ? keys : 0;
    item.entry.bar_count = 24;
    item.entry.note_count = 40;
    return item;
}

struct Fixture {
    LibraryState library;
    std::vector<RunRecord> runs;
    LibraryCatalogue::Prefs prefs;
    LibraryCatalogue cat;

    LibraryRow row(const MelodyAdded& added = {}) {
        cat.library_changed();
        cat.prefs_changed();
        cat.history_changed();
        REQUIRE(cat.sync(library, runs, prefs));
        cat.refresh_versions(); // the groups of versions laid over the songs, as the Melodies page asks
        LibraryRow out;
        build_library_row(cat, added, out);
        return out;
    }
};

// The answer of the opener, polled the way the frame loop does (no clock, no sleep).
SongOpener::Opened take_answer(SongOpener& opener) {
    for (;;) {
        if (auto opened = opener.take()) {
            return std::move(*opened);
        }
        std::this_thread::yield();
    }
}

SongFileLoad fake_song(const fs::path& path) {
    SongFileLoad out;
    out.ok = true;
    out.song.title = path.filename().string();
    return out;
}


struct StickRig {
    TempDir stick;
    TempDir songs;
    ImportJob job() const {
        ImportJob j;
        j.stick = stick.path;
        j.songs_folder = songs.path;
        for (const StickSong& s : scan_stick(stick.path).songs) {
            j.songs.push_back(s.path);
        }
        return j;
    }
};

std::string tune_bytes(const std::string& tag) { return midi_bytes(tag); }

} // namespace

TEST_CASE(
    "arabic names: letters take their joined shapes and each line reads in its own direction") {
    struct Row {
        const char* written;
        const char* shaped; // in the order written
        const char* drawn;  // from the left
    };
    const Row rows[] = {
        // بيت: beh starting, yeh between, teh ending.
        {"\u0628\u064A\u062A", "\uFE91\uFEF4\uFE96", "\uFE96\uFEF4\uFE91"},
        // سلام: lam and alef are one ligature, and the meem after it stands alone.
        {"\u0633\u0644\u0627\u0645", "\uFEB3\uFEFC\uFEE1", "\uFEE1\uFEFC\uFEB3"},
        // مَد: a vowel mark does not break the join, and stays on its letter.
        {"\u0645\u064E\u062F", "\uFEE3\u064E\uFEAA", "\uFEAA\u064E\uFEE3"},
        // Piano أغنية (live): the Latin keeps its place around the Arabic.
        {"Piano \u0623\u063A\u0646\u064A\u0629 (live)",
         "Piano \uFE83\uFECF\uFEE8\uFEF4\uFE94 (live)",
         "Piano \uFE94\uFEF4\uFEE8\uFECF\uFE83 (live)"},
        // أغنية Official Video: the first letter is Arabic, so it stands at the right.
        {"\u0623\u063A\u0646\u064A\u0629 Official Video",
         "\uFE83\uFECF\uFEE8\uFEF4\uFE94 Official Video",
         "Official Video \uFE94\uFEF4\uFEE8\uFECF\uFE83"},
        // بيت  سيارة: two spaces are two spaces, and the line still reads from the right.
        {"\u0628\u064A\u062A  \u0633\u064A\u0627\u0631\u0629",
         "\uFE91\uFEF4\uFE96  \uFEB3\uFEF4\uFE8E\uFEAD\uFE93",
         "\uFE93\uFEAD\uFE8E\uFEF4\uFEB3  \uFE96\uFEF4\uFE91"},
        // أغنية (12): read from the right, the number kept whole and the brackets facing it.
        {"\u0623\u063A\u0646\u064A\u0629 (12)", "\uFE83\uFECF\uFEE8\uFEF4\uFE94 (12)",
         "(12) \uFE94\uFEF4\uFEE8\uFECF\uFE83"},
        // بيت · 3 songs: a field after a dot keeps its place.
        {"\u0628\u064A\u062A \u00B7 3 songs", "\uFE91\uFEF4\uFE96 \u00B7 3 songs",
         "\uFE96\uFEF4\uFE91 \u00B7 3 songs"},
    };
    std::string shaped;
    std::string drawn;
    for (const Row& row : rows) {
        CAPTURE(row.written);
        shape_arabic_into(row.written, shaped);
        CHECK(shaped == row.shaped);
        CHECK_FALSE(needs_arabic_shaping(shaped)); // measured and wrapped text is shaped once
        visual_order_into(shaped, drawn);
        CHECK(drawn == row.drawn);
    }
}

TEST_CASE("entry: hash, duration, notes per hand and pitch range; a file with no notes or not MIDI is refused") {
    Track right;
    right.name(0, "Right Hand").on(0, 0, 72).off(480, 0, 72).on(0, 0, 76).off(480, 0, 76).end();
    Track left;
    left.name(0, "Left Hand").on(0, 1, 40).off(960, 1, 40).end();
    Bytes file = etude::test::smf({Track().bpm(0, 120).end(), right, left});
    SongEntry e = entry_of(file, "Two_Hands.mid");
    CHECK(e.hash == content_hash(file.data(), file.size()));
    CHECK(e.title == "Two Hands");
    CHECK(e.title_key == "two hands");
    CHECK(e.duration_s == doctest::Approx(1.0));
    CHECK(e.note_count == 3);
    CHECK(e.right_notes == 2);
    CHECK(e.left_notes == 1);
    CHECK(e.unknown_notes == 0);
    CHECK(e.hands_known());
    CHECK(e.lowest_pitch == 40);
    CHECK(e.highest_pitch == 76);
    CHECK(e.bar_count >= 1);

    LibraryLoad empty = load_library_entry(etude::test::smf({Track().bpm(0, 120).end()}), "empty.mid");
    CHECK_FALSE(empty.ok);
    CHECK(empty.error == MidiFileError::NoNotes);
    CHECK(empty.message.find("no notes") != std::string::npos);
    LibraryLoad junk = load_library_entry(Bytes{1, 2, 3, 4}, "junk.mid"); // reported, never thrown
    CHECK_FALSE(junk.ok);
    CHECK(junk.error == MidiFileError::NotMidi);
    LibraryLoadOptions broken; // a step that throws, as a file too big for the memory left would
    broken.split_hands = [](Song&, std::uint64_t, bool) { throw std::bad_alloc(); };
    const Bytes unnamed = etude::test::smf({Track().on(0, 0, 60).off(480, 0, 60).end()});
    CHECK_FALSE(load_library_entry(unnamed, "big.mid", broken).ok);
}

TEST_CASE("content_hash: the FNV-1a 64 test vectors; one flipped bit, an appended byte or a swap changes it") {
    CHECK(content_hash("") == 0xcbf29ce484222325ULL);
    CHECK(content_hash("a") == 0xaf63dc4c8601ec8cULL);
    CHECK(content_hash("foobar") == 0x85944171f73967e8ULL);
    std::string song("MThd\x00\x00\x00\x06 song bytes", 20);
    REQUIRE(song.size() == 20);
    const std::uint64_t base = content_hash(song);
    std::string flipped = song;
    flipped[7] = static_cast<char>(flipped[7] ^ 0x01);
    CHECK(content_hash(flipped) != base);
    CHECK(content_hash(song + '\0') != base);
    CHECK(content_hash("ab") != content_hash("ba"));
}

TEST_CASE("song prefs: edits held before the store was read keep what it holds") {
    // A favourite tapped while the history loads must not wipe the stored name and composer.
    const std::unordered_map<std::uint64_t, SongPrefs> stored{{7, SongPrefs{"Gymnopédie 1", "Erik Satie", "Classical", false, 500}},
                                                              {8, SongPrefs{"", "", "", true, 600}}};
    const std::vector<SongPrefEdit> held{edit(7, SongPrefEdit::Field::Favourite, {}, true), edit(9, SongPrefEdit::Field::Title, "New one"),
                                         edit(7, SongPrefEdit::Field::Title, "Gymnopédie No. 1"),
                                         edit(8, SongPrefEdit::Field::Favourite, {}, false), edit(0, SongPrefEdit::Field::Title, "no hash")};
    const auto rows = apply_edits(stored, held);
    REQUIRE(rows.size() == 3);
    CHECK(rows[0].first == 7);
    CHECK(rows[0].second == SongPrefs{"Gymnopédie No. 1", "Erik Satie", "Classical", true, 500});
    CHECK(rows[1].first == 9);
    CHECK(rows[1].second == SongPrefs{"New one", "", "", false, 0});
    CHECK(rows[2].first == 8);
    CHECK(rows[2].second == SongPrefs{"", "", "", false, 600});
}

TEST_CASE("groups: edits made before the store was read go over what it held") {
    // One stored group with two songs. Meanwhile the player made a group, added a song to the stored one and took another out.
    const std::vector<SongGroup> stored{{5, "Exam pieces", GroupKind::User, "", 0, 100}, {6, "Mutopia", GroupKind::Catalogue, "mutopia", 1, 90}};
    const std::vector<LibraryGroups::Member> members{{5, 0x1, 10}, {5, 0x2, 20}, {6, 0x3, 5}, {9, 0x4, 1}}; // 9: no such group
    std::vector<GroupEdit> edits{group_edit(GroupEdit::Kind::Create, 7, 0, "Sight reading", 2), group_edit(GroupEdit::Kind::Add, 5, 0x3),
                                 group_edit(GroupEdit::Kind::Drop, 5, 0x1), group_edit(GroupEdit::Kind::Add, 7, 0x2)};
    LibraryGroups g;
    const std::uint64_t before = g.version();
    g.replay(stored, members, edits);
    CHECK(g.version() != before);
    std::vector<std::string> names;
    for (const SongGroup& s : g.groups()) {
        names.push_back(s.name);
    }
    CHECK(names == std::vector<std::string>{"Exam pieces", "Mutopia", "Sight reading"});
    CHECK(g.find(6)->kind == GroupKind::Catalogue);
    CHECK(g.find(6)->source == "mutopia");
    const std::span<const std::uint64_t> exam = g.songs_of(5);
    CHECK(std::vector<std::uint64_t>(exam.begin(), exam.end()) == std::vector<std::uint64_t>{0x2, 0x3});
    CHECK(g.songs_of(9).empty());
}

TEST_CASE("library row: an added song whose file was edited is found by its path and follows its new hash") {
    Fixture f;
    f.library.items = {song(1, "A", 3, false, 8), song(44, "D", 3, false, 8)}; // D was hash 4
    MelodyAdded added;
    added.set(4, 2, "D.mid");
    const LibraryRow row = f.row(added);
    REQUIRE(row.followed.size() == 1);
    CHECK(row.followed[0].old_hash == 4);
    CHECK(row.followed[0].new_hash == 44);
    CHECK(row.followed[0].path == "D.mid");
    CHECK(row.hidden.empty());
    REQUIRE(row.songs.size() == 2); // it keeps the step the player chose
    CHECK(row.songs[1].hash == 44);
    CHECK(row.songs[1].added);
    CHECK(row.songs[1].step == 2);
    MelodyAdded followed = added; // the list follows (what the screen does with `followed`)
    CHECK(followed.rebind(4, 44, "D.mid"));
    const LibraryRow again = f.row(followed);
    CHECK(again.followed.empty());
    REQUIRE(again.songs.size() == 2);
    CHECK(again.songs[1].hash == 44);
    CHECK(again.songs[1].step == 2);
}

TEST_CASE("library row: an added song with neither its hash nor its path in the library is hidden, and counts for nothing") {
    Fixture f;
    f.library.items = {song(1, "A", 3, false, 8)};
    MelodyAdded added;
    added.set(4, 2, "D.mid");
    added.set(6, 3); // no path to find it by
    const LibraryRow row = f.row(added);
    CHECK(row.hidden == std::vector<std::uint64_t>{4, 6});
    CHECK(row.songs.size() == 1); // only A
    CHECK(hidden_added(f.cat, added) == std::vector<std::uint64_t>{4, 6});
    f.library.items.push_back(song(4, "D", 3, false, 8)); // the file comes back under its old hash: it shows again, where it was
    const LibraryRow back = f.row(added);
    CHECK(back.hidden == std::vector<std::uint64_t>{6});
    REQUIRE(back.songs.size() == 2);
    CHECK(back.songs[1].hash == 4);
    CHECK(back.songs[1].step == 2);
    CHECK(back.songs[1].added);
}

TEST_CASE("library view: songs that move when others come and go are found by search at their new places") {
    Fixture f;
    f.library.items = {song(1, "Aria", 3, false, 8), song(2, "Berceuse", 3, false, 8), song(3, "Cradle", 3, false, 8)};
    f.cat.library_changed();
    f.cat.sync(f.library, f.runs, f.prefs);
    const auto found = [&](std::string_view query) {
        f.cat.set_query(query);
        f.cat.update_view(20000, 1.0);
        std::string out;
        for (const std::uint32_t i : f.cat.shown()) {
            out += f.cat.song(i).title + " " + std::to_string(f.cat.song(i).hash) + ";";
        }
        return out;
    };
    CHECK(found("berceuse") == "Berceuse 2;"); // the search has its index before the move
    f.library.items.erase(f.library.items.begin() + 1);
    f.library.items.insert(f.library.items.begin(), song(4, "Allemande", 3, false, 8));
    f.cat.library_changed();
    f.cat.sync(f.library, f.runs, f.prefs);
    CHECK(found("cradle") == "Cradle 3;");
    CHECK(found("aria") == "Aria 1;");
    CHECK(found("allemande") == "Allemande 4;");
    CHECK(found("") == "Allemande 4;Aria 1;Cradle 3;");
}

TEST_CASE("library view: a search on the view worker shows what a search without one shows") {
    Fixture f;
    f.library.items = {song(1, "Sonata in C", 3, false, 8), song(2, "Cradle Song", 3, false, 8),
                       song(3, "Moonlight Sonata", 3, false, 8)};
    LibraryViewWorker worker;
    LibraryCatalogue threaded;
    threaded.set_view_worker(&worker);
    for (LibraryCatalogue* cat : {&f.cat, &threaded}) {
        cat->library_changed();
        REQUIRE(cat->sync(f.library, f.runs, f.prefs));
    }
    for (const char* query : {"sonata", "moonlite"}) { // two hits to rank; one typo
        f.cat.set_query(query);
        f.cat.update_view(20000, 1.0);
        threaded.set_query(query);
        threaded.update_view(20000, 1.0); // hands the search over
        worker.wait_idle();
        threaded.update_view(20000, 1.0); // takes the result
        CHECK_FALSE(threaded.view_stale());
        CHECK_FALSE(threaded.shown().empty());
        CHECK(threaded.shown() == f.cat.shown());
    }
}

TEST_CASE("search: category words filter, and a title that says the word comes first") {
    const auto doc = [](std::string_view title, std::string_view composer, std::string_view folder,
                        SongCategories c) { return SearchDoc{title, composer, {}, folder, {}, c}; };
    const SongCategories easy_jazz{category_bit(SongStyle::Jazz), SongEra::Modern, 1,
                                   SongLength::Short, SongHandCount::Two};
    const SongCategories hard_baroque{0, SongEra::Baroque, 4, SongLength::Long, SongHandCount::One};
    const SongCategories romantic_waltz{category_bit(SongStyle::Waltz), SongEra::Romantic, 3,
                                        SongLength::Medium, SongHandCount::Two};
    const SongCategories hard_jazz{category_bit(SongStyle::Jazz), SongEra::Modern, 4,
                                   SongLength::Unknown, SongHandCount::Unknown};
    const SongCategories folk{category_bit(SongStyle::Folk), SongEra::Unknown, 0,
                              SongLength::Unknown, SongHandCount::Unknown};
    const SongCategories plain{};
    const std::vector<SearchDoc> docs{
        doc("Blue Monday", "A. Writer", "", easy_jazz),            // 0
        doc("Invention", "J. S. Bach", "easy jazz", hard_baroque), // 1: the folder says it too
        doc("Grande Valse", "F. Chopin", "", romantic_waltz),      // 2
        doc("The Easy Winners", "S. Joplin", "", hard_jazz),       // 3
        doc("Short Prelude", "A. Writer", "", hard_baroque),       // 4
        {"Easy Romance", "A. Writer", {}, {}, {}},                 // 5: no categories: text
        doc("Waltzing Matilda", "Traditional", "", folk),          // 6: title begins with a style
        doc("Etude", "A. Waltzer", "", plain),                     // 7: composer begins with one
        doc("Baroquish Air", "A. Writer", "", plain),              // 8: era stays exact
    };
    SearchIndex index;
    index.build(docs);
    const auto songs = [](const std::vector<SearchHit>& hits) {
        std::vector<std::uint32_t> out;
        for (const SearchHit& hit : hits) {
            out.push_back(hit.song);
        }
        return out;
    };
    const auto found = [&](std::string_view query) { return songs(index.search(query)); };
    using V = std::vector<std::uint32_t>;
    // A folder the player named for the word counts besides the category, after it.
    CHECK(found("easy jazz") == V{3, 0, 1});
    CHECK(found("romantic waltz") == V{2});
    CHECK(found("waltz") == V{2, 6, 7});
    CHECK(found("waltz matilda") == V{6});
    CHECK(found("short") == V{4, 0});
    CHECK(found("baroque") == V{1, 4});
    CHECK(found("one hand bach") == V{1});
    CHECK(found("two hands chopin") == V{2});
    CHECK(found("easy") == V{5, 3, 0, 1});
    // A title's "(Simple)" is level 1.
    CHECK(found("simple") == V{0});
    // Words that name no category match text as ever.
    CHECK(found("grande val") == V{2});
    // The nearest songs rank the same way.
    CHECK(songs(index.closest("easy zzzzzz", 10)) == V{3, 5, 0, 1});
    CHECK(songs(index.closest("waltz zzzzzz", 10)) == V{2, 6, 7});
}

TEST_CASE("library: a rescan keeps what was read, the tunes of an ABC file too, and lists what came and went in order") {
    TempDir t;
    const fs::path data(ETUDE_TEST_DATA_DIR);
    fs::copy_file(data / "edge-pickup.mid", t.path / "b.mid");
    fs::copy_file(data / "abc-collection.abc", t.path / "m.abc");
    fs::copy_file(data / "satie-gymnopedie-1.mid", t.path / "z.mid");
    SongLibrary library({t.path});
    library.scan();
    library.load_all_now();
    const auto listed = [&] {
        std::string out;
        for (std::size_t i = 0; i < library.size(); ++i) {
            const LibraryItem& item = library.state().items[i];
            out += item.relative + (item.state == EntryState::Loaded ? "" : "?") + " ";
            CHECK(library.relative_path(locate_song(library.path_at(i)), library.tune_at(i)) ==
                  item.relative);
            CHECK(library.listed_index(library.path_at(i), library.tune_at(i)) == i);
        }
        return out;
    };
    const std::string before = listed();
    REQUIRE(before == "b.mid m.abc#X=1 m.abc#X=2 m.abc#X=10 z.mid ");
    const std::uint64_t second_tune = library.state().items[2].entry.hash;
    fs::remove(t.path / "z.mid");
    fs::copy_file(data / "edge-fast-32nds.mid", t.path / "a.mid");
    library.rescan();
    bool in = false;
    for (int frame = 0; frame < 5000 && !in; ++frame) {
        in = library.poll();
        if (!in) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    REQUIRE(in);
    // At once: the songs read before are still read, the new one waits for a later poll().
    CHECK(listed() == "a.mid? b.mid m.abc#X=1 m.abc#X=2 m.abc#X=10 ");
    CHECK(library.state().items[3].entry.hash == second_tune);
    library.wait_until_settled();
    CHECK(listed() == "a.mid b.mid m.abc#X=1 m.abc#X=2 m.abc#X=10 ");
}

TEST_CASE("library: the plays shown are the profile's own, counted run by run as they finish") {
    TempDir t;
    const fs::path data(ETUDE_TEST_DATA_DIR);
    fs::create_directories(t.path / "Songs");
    fs::copy_file(data / "edge-pickup.mid", t.path / "Songs" / "a.mid");
    fs::copy_file(data / "satie-gymnopedie-1.mid", t.path / "Songs" / "b.mid");
    SongLibrary library({t.path / "Songs"});
    library.scan();
    library.load_all_now();
    HistoryOptions options;
    options.sync_commits = false;
    options.log = [](std::string_view) {};
    HistoryStore history(t.path, options);
    history.open();
    LibraryBinding binding(library, history, t.path / "Removed songs");
    const auto frame = [&] {
        history.poll();
        binding.update(library.poll(), 2'000'000'000);
    };
    do {
        frame();
    } while (history.loading() || binding.catalogue().size() != 2 ||
             !binding.catalogue().caught_up());
    REQUIRE(history.add_profile("Anna") == ProfileResult::Ok);
    const std::uint64_t a = library.state().items[0].entry.hash;
    const std::uint64_t b = library.state().items[1].entry.hash;
    // A finished run of `graded` notes, `hit` of them hit; `start` tells it from the others.
    const auto played = [&](std::int64_t profile, std::uint64_t hash, int start, int hit,
                            int graded = 10) {
        RunRecord r;
        r.song_hash = hash;
        r.start_utc_s = r.end_utc_s = start;
        r.local_day = 20000 + start;
        r.all = {graded, hit};
        history.add_run(r, {}, RunEvents{}, profile);
        frame();
    };
    // Of each song: runs, best, the latest run's place and day.
    const auto shown = [&] {
        std::string out;
        for (std::size_t i = 0; i < 2; ++i) {
            const CatalogueSong& s = binding.catalogue().song(i);
            out += std::to_string(s.runs) + " " + std::to_string(s.best_permille) + " " +
                   std::to_string(s.recency) + " " + std::to_string(s.last_day) + "; ";
        }
        return out;
    };
    played(1, a, 1, 5);
    CHECK(shown() == "1 500 0 20001; 0 -1 -1 0; ");
    played(1, a, 2, 9);
    played(1, b, 3, 7);
    played(1, a, 1, 5);    // the same run again counts once
    played(1, a, 4, 4, 4); // too short for a best
    const std::string mine = "3 900 4 20004; 1 700 2 20003; ";
    CHECK(shown() == mine);
    // Another player with as many runs: their numbers, not the last player's.
    for (int start = 10; start < 15; ++start) {
        played(2, b, start, 3);
    }
    CHECK(shown() == mine);
    REQUIRE(history.switch_profile(2));
    frame();
    CHECK(shown() == "0 -1 -1 0; 5 300 4 20014; ");
}

TEST_CASE("move_into keeps the name, numbers it when the folder has one, and never writes over a file") {
    TempDir t;
    const fs::path dir = t.path;
    write_file(dir / "a" / "song.mid", "one");
    write_file(dir / "b" / "song.mid", "two");
    std::string error;
    const MoveDone moved = move_into(dir / "a" / "song.mid", dir / "b", &error);
    CHECK(error.empty());
    CHECK(moved.outcome == MoveOutcome::Moved);
    CHECK(moved.now == dir / "b" / "song (2).mid");
    CHECK_FALSE(fs::exists(dir / "a" / "song.mid"));
    CHECK(read_file(dir / "b" / "song.mid") == "two"); // the file that was there is untouched
    CHECK(read_file(dir / "b" / "song (2).mid") == "one");
    CHECK(move_into(dir / "b" / "song.mid", dir / "c" / "d", &error).now == dir / "c" / "d" / "song.mid"); // a folder not there is made
    const MoveDone gone = move_into(dir / "nothing.mid", dir / "b", &error); // a failure with a reason, nothing changes
    CHECK(gone.outcome == MoveOutcome::Failed);
    CHECK(gone.now.empty());
    CHECK_FALSE(error.empty());
    const MoveDone there = move_into(dir / "b" / "song (2).mid", dir / "b", &error); // already in the folder: not a move
    CHECK(there.outcome == MoveOutcome::AlreadyThere);
    CHECK(there.now == dir / "b" / "song (2).mid");

    write_file(dir / "a" / "x.mid", "new");
    for (const char* name : {"x.mid", "x (2).mid", "x (3).mid"}) {
        write_file(dir / "b" / name, name);
    }
    const MoveDone done = move_into(dir / "a" / "x.mid", dir / "b", &error);
    REQUIRE(done.outcome == MoveOutcome::Moved);
    CHECK(done.now == dir / "b" / "x (4).mid");
    for (const char* name : {"x.mid", "x (2).mid", "x (3).mid"}) {
        CHECK(read_file(dir / "b" / name) == name);
    }
    CHECK(read_file(dir / "b" / "x (4).mid") == "new");

    // keep_original (a developer run's Delete): a copy goes, the file stays
    const MoveDone copied = move_into(dir / "b" / "x (4).mid", dir / "removed", &error, {}, true);
    REQUIRE(copied.outcome == MoveOutcome::Moved);
    CHECK(read_file(copied.now) == "new");
    CHECK(read_file(dir / "b" / "x (4).mid") == "new");
}

TEST_CASE("bundled songs: a file the list no longer names moves to Removed songs, never erased") {
    TempDir t;
    const fs::path root = t.path / "Bundled songs";
    const fs::path removed = t.path / "Removed songs";
    const fs::path songs = root / "Traditional Songs";
    write_file(songs / "old.abc", "the old name");
    write_file(songs / "kept.abc", "an older version");
    write_file(root / "Songs of the World" / "kept.abc", "the old folder");
    write_file(removed / "Songs of the World" / "earlier.abc", "removed before");
    const std::string now = "X:1\n";
    write_bundled_songs(root, removed, "song | kept.abc | Japan | A song | A print | CC0-1.0\n",
                        [&](std::string_view) {
                            return std::span(reinterpret_cast<const std::uint8_t*>(now.data()),
                                             now.size());
                        });
    CHECK_FALSE(fs::exists(songs / "old.abc"));
    CHECK(read_file(removed / "Traditional Songs" / "old.abc") == "the old name");
    CHECK(read_file(songs / "kept.abc") == now); // a changed song is written again
    // the folder of the pack's old name moves whole, beside one already there
    CHECK_FALSE(fs::exists(root / "Songs of the World"));
    CHECK(read_file(removed / "Songs of the World (2)" / "kept.abc") == "the old folder");
    CHECK(read_file(removed / "Songs of the World" / "earlier.abc") == "removed before");
}

TEST_CASE("the file mover runs its jobs off the caller's thread and reports each once") {
    TempDir t;
    const fs::path dir = t.path;
    write_file(dir / "Songs" / "x.mid");
    write_file(dir / "Songs" / "y.mid");
    LibraryFiles files;
    CHECK_FALSE(files.busy());
    FileJob job;
    job.kind = FileJob::Kind::Remove;
    job.files = {{dir / "Songs" / "x.mid", dir / "Removed songs"}, {dir / "Songs" / "gone.mid", dir / "Removed songs"}};
    files.request(job);
    CHECK(files.busy());
    files.wait_idle();
    const std::optional<FileResult> r = files.take();
    REQUIRE(r.has_value());
    CHECK(r->kind == FileJob::Kind::Remove);
    CHECK(r->moved == 1);
    CHECK(r->failed == 1);
    CHECK(r->skipped == 0);
    CHECK_FALSE(r->error.empty());
    CHECK(fs::exists(dir / "Removed songs" / "x.mid"));
    CHECK_FALSE(files.take().has_value());
    CHECK_FALSE(files.busy());
    FileJob again; // a song already in the folder it is moved to is passed over, not counted as moved
    again.files = {{dir / "Songs" / "y.mid", dir / "Songs"}};
    files.request(again);
    files.wait_idle();
    const std::optional<FileResult> same = files.take();
    REQUIRE(same.has_value());
    CHECK(same->moved == 0);
    CHECK(same->skipped == 1);
}

TEST_CASE("versions: look-alike tunes stay apart; arrangements, keys and formats of one piece join") {
    const std::string tunes = std::string(ETUDE_SOURCE_DIR) + "/app/assets/melodies/";
    const std::string data = std::string(ETUDE_TEST_DATA_DIR) + "/";
    // A file as grouping sees one of the player's own (not marked as bundled).
    const auto own = [](const std::string& path) {
        const std::string text = read_file(path);
        const std::string name = fs::path(path).filename().string();
        const SongEntry e = entry_of(Bytes(text.begin(), text.end()), name);
        VersionSong s;
        s.title = e.title;
        s.composer = e.composer;
        s.file_name = name;
        s.half_stars = e.half_stars;
        s.melody = e.melody;
        return s;
    };
    struct Pair {
        std::string a, b;
        bool one_piece;
    };
    const Pair pairs[] = {
        {tunes + "sinterklaas-goed-heilig-man.abc", tunes + "stille-nacht.abc", false},
        {tunes + "oranges-and-lemons.abc", tunes + "wat-zeg-je-van-mijn-kippen.abc", false},
        {tunes + "lang-zal-hij-leven.abc", tunes + "lavenders-blue.abc", false},
        {tunes + "haenschen-klein.abc", tunes + "summ-summ-summ.abc", false},
        {tunes + "il-est-ne-le-divin-enfant.abc", tunes + "ein-maennlein-steht-im-walde.abc", false},
        {tunes + "juanita.abc", tunes + "o-moisikos.abc", false},
        // Every note of Twinkle falls on the beat: only the melody likeness, 0.84 under
        // kVersionClose, keeps this pair apart.
        {tunes + "twinkle-twinkle-little-star.mid", tunes + "alle-voegel-sind-schon-da.abc", false},
        // One tune, the second in note values half as far apart (and in another key).
        {tunes + "twinkle-twinkle-little-star.mid", tunes + "altijd-is-kortjakje-ziek.abc", true},
        {tunes + "brahms-lullaby-easy.mid", tunes + "brahms-lullaby.mid", true},
        {data + "lantern-waltz-easy.mid", data + "lantern-waltz.mid", true},
        {data + "lantern-waltz-easy.mid", data + "lantern-waltz-in-d.mid", true},
        {data + "lantern-waltz.mid", data + "lantern-waltz-in-d.mid", true},
        {data + "beethoven-op48-4-ehre-gottes.mxl",
         data + "beethoven-op48-4-ehre-gottes-musescore-export.mid", true},
    };
    for (const Pair& p : pairs) {
        CAPTURE(p.a);
        CAPTURE(p.b);
        const std::vector<VersionSong> songs{own(p.a), own(p.b)};
        CHECK(group_versions(songs).size() == (p.one_piece ? 1u : 0u));
    }
}

TEST_CASE("song key: a rename or a move is the same song, edited bytes are another") {
    const std::string key = song_key(0x1234abcdULL, "Songs/for-elise.mid");
    CHECK(key == "h:000000001234abcd");
    CHECK(song_key(0x1234abcdULL, "Songs/elsewhere/elise.mid") == key);
    CHECK(song_key(0x1234abceULL, "Songs/for-elise.mid") != key);
    CHECK(song_key(~0ULL, "x") == "h:ffffffffffffffff"); // all 64 bits count
}

TEST_CASE("restore: the saved song is the copy whose content hash matches, else it is reported changed") {
    TempDir t;
    const fs::path dir = t.path;
    fs::create_directories(dir / "library");
    fs::create_directories(dir / "elsewhere");
    const std::string bach = std::string(ETUDE_TEST_DATA_DIR) + "/bach-bwv846-prelude.mid";
    const std::string satie = std::string(ETUDE_TEST_DATA_DIR) + "/satie-gymnopedie-1.mid";
    const fs::path library = dir / "library" / "tune.mid";
    const fs::path absolute = dir / "elsewhere" / "tune.mid";
    const auto put = [](const std::string& from, const fs::path& to) { fs::copy_file(from, to, fs::copy_options::overwrite_existing); };
    SessionState saved;
    saved.song_path = "tune.mid";
    saved.song_abs_path = absolute.generic_string();
    saved.song_hash = load_song_file(bach).song.hash;
    SavedSongRestore::Request request;
    request.saved = saved;
    // Asked before the folders are listed, as at start-up: the saved library path still counts.
    request.library = SongLibrary({dir / "library"}).resolve_song(saved.song_path);
    request.absolute = split_song_path(saved.song_abs_path);
    request.options = [](const SongPath&) { return SongLoadOptions{}; };
    const auto restore = [&] {
        SongOpener opener;
        SavedSongRestore r;
        r.begin(opener, request);
        for (int frame = 0; frame < 5000; ++frame) {
            if (auto result = r.poll(opener)) {
                return *result;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        FAIL("the restore never answered");
        return SavedSongRestore::Result{};
    };
    put(satie, library); // the library's file changed since it was saved
    put(bach, absolute);
    SavedSongRestore::Result result = restore();
    CHECK(result.source == SongSource::Absolute);
    CHECK(result.probe.hash_matches);
    put(satie, absolute); // neither copy has the saved bytes
    result = restore();
    CHECK(result.source == SongSource::Library);
    CHECK_FALSE(result.probe.hash_matches);
    CHECK(plan_restore(saved, result.probe.found, result.probe.hash_matches, &result.load.song.song).outcome == RestoreOutcome::SongChanged);
    // A saved ABC tune is handed over with its address still on the path: the loader splits it.
    const fs::path tunes = dir / "elsewhere" / "tunes.abc";
    put(std::string(ETUDE_TEST_DATA_DIR) + "/abc-collection.abc", tunes);
    request.saved.song_hash = 0;
    request.library.reset();
    request.absolute = SongPath{tunes.generic_string() + "#X=2", {}};
    result = restore();
    CHECK(result.probe.loaded);
    REQUIRE(result.song);
    CHECK(result.song->path == tunes);
    CHECK(result.song->tune == "X=2");
}

TEST_CASE("library: the open song and a developer's song never move, '..' stays inside Songs, a delete keeps its folders") {
    TempDir t;
    const fs::path dir = t.path;
    const fs::path songs = dir / "Songs";
    const fs::path dev = dir / "dev";
    const fs::path data(ETUDE_TEST_DATA_DIR);
    fs::create_directories(songs);
    fs::create_directories(dev);
    fs::copy_file(data / "edge-pickup.mid", songs / "pickup.mid");
    fs::copy_file(data / "satie-gymnopedie-1.mid", songs / "satie.mid");
    fs::copy_file(data / "edge-fast-32nds.mid", dev / "fast.mid");
    SongLibrary library({songs, dev});
    library.scan();
    library.load_all_now();
    HistoryOptions options;
    options.sync_commits = false;
    options.log = [](std::string_view) {};
    HistoryStore history(dir, options);
    history.open();
    LibraryBinding binding(library, history, dir / "Removed songs");
    int frame = 0;
    // Frames of the loop until `done`; the library's rescan and the file jobs finish by themselves.
    const auto frames_until = [&](auto done) {
        do {
            const bool changed = library.poll();
            history.poll();
            binding.update(changed, 2'000'000'000);
            binding.catalogue().update_view(20000, static_cast<double>(++frame));
        } while (!done());
    };
    frames_until([&] { return !history.loading() && binding.catalogue().size() == 3; });
    const auto index = [&](std::string_view relative) {
        const std::optional<std::size_t> i = binding.catalogue().index_of(relative);
        REQUIRE(i.has_value());
        return *i;
    };
    const std::size_t fast = index("fast.mid");
    const std::size_t pickup = index("pickup.mid");
    CHECK_FALSE(binding.why_not_movable(fast).empty());
    CHECK(binding.why_not_movable(pickup).empty());
    binding.set_current(pickup);
    CHECK_FALSE(binding.why_not_movable(pickup).empty()); // the open song
    binding.set_current(std::nullopt);

    const std::size_t both[] = {pickup, fast};
    binding.move_songs(both, " Book 2/../ ");
    frames_until([&] { return binding.catalogue().index_of("Book 2/pickup.mid").has_value() && !binding.files_busy(); });
    CHECK(fs::exists(songs / "Book 2" / "pickup.mid"));
    CHECK(fs::exists(dev / "fast.mid"));
    CHECK_FALSE(fs::exists(dir / "pickup.mid"));

    const std::size_t moved = index("Book 2/pickup.mid");
    binding.remove_songs(std::span(&moved, 1));
    frames_until([&] { return binding.catalogue().size() == 2 && !binding.files_busy(); });
    CHECK(fs::exists(dir / "Removed songs" / "Book 2" / "pickup.mid"));
    CHECK_FALSE(fs::exists(songs / "Book 2" / "pickup.mid"));
}

TEST_CASE("library: a song whose reading throws fails alone, and the rest still load") {
    TempDir t;
    const fs::path data(ETUDE_TEST_DATA_DIR);
    fs::copy_file(data / "edge-pickup.mid", t.path / "a.mid");
    fs::copy_file(data / "satie-gymnopedie-1.mid", t.path / "b.mid");
    SongLibrary library({t.path}, [](std::span<const std::uint8_t> bytes, std::string_view name, const LibraryLoadOptions& options) {
        if (name == "a.mid") {
            throw std::bad_alloc();
        }
        return load_library_entry(bytes, name, options);
    });
    library.scan();
    library.start_loading();
    library.wait_until_settled();
    REQUIRE(library.size() == 2);
    CHECK(library.state().items[0].state == EntryState::Failed);
    CHECK(library.state().items[1].state == EntryState::Loaded);
}

TEST_CASE("opening: the answer of a load that was replaced while it ran is dropped") {
    std::promise<void> started;
    std::promise<void> release;
    std::shared_future<void> released = release.get_future().share();
    SongOpener opener([&](const fs::path& path, const SongLoadOptions&) {
        if (path.filename() == "old.mid") {
            started.set_value();
            released.wait();
        }
        return fake_song(path);
    });
    opener.request("old.mid", {});
    started.get_future().wait(); // the loader is inside the old load
    opener.request("new.mid", {});
    release.set_value();
    CHECK(take_answer(opener).path == "new.mid"); // never the older song
    CHECK_FALSE(opener.take().has_value());
}

TEST_CASE("opening: a load that throws is reported with the file's name, and the next one still loads") {
    SongOpener opener([](const fs::path& path, const SongLoadOptions&) -> SongFileLoad {
        if (path.filename() == "huge.mid") {
            throw std::bad_alloc();
        }
        return fake_song(path);
    });
    opener.request("/songs/huge.mid", {});
    const SongOpener::Opened failed = take_answer(opener);
    CHECK_FALSE(failed.load.ok);
    CHECK(failed.load.error.find("huge.mid") != std::string::npos);
    opener.request("b.mid", {});
    CHECK(take_answer(opener).load.ok);
}

TEST_CASE("usb import: songs from the stick land in the Inbox, names kept") {
    StickRig rig;
    write_file(rig.stick.path / "one.mid", tune_bytes("1"));
    write_file(rig.stick.path / "Lessons/two.mid", tune_bytes("2"));
    std::vector<std::string> seen;
    ImportHooks hooks;
    hooks.on_song = [&seen](std::size_t i, ui::SongMark mark) {
        seen.push_back(std::to_string(i) + (mark == ui::SongMark::None ? "start" : "done"));
    };
    const ImportResult r = import_songs(rig.job(), hooks);
    CHECK(r.end == ui::ImportEnd::Done);
    CHECK(r.copied == 2);
    CHECK(r.duplicates == 0);
    CHECK(r.failed == 0);
    CHECK(read_file(rig.songs.path / "Inbox/one.mid") == tune_bytes("1"));
    CHECK(read_file(rig.songs.path / "Inbox/two.mid") == tune_bytes("2")); // the Inbox is flat
    CHECK(seen == std::vector<std::string>{"0start", "0done", "1start", "1done"});
    CHECK(tree(rig.songs.path / "Inbox/.incoming").empty()); // no temporary file left
}

TEST_CASE("usb import: a song already in the library, by content, is skipped") {
    StickRig rig;
    write_file(rig.stick.path / "same.mid", tune_bytes("A"));
    write_file(rig.stick.path / "renamed.mid", tune_bytes("B"));
    write_file(rig.stick.path / "new.mid", tune_bytes("C"));
    // The library has A under another name in a collection, and B's size with other bytes.
    write_file(rig.songs.path / "Collection/old name.mid", tune_bytes("A"));
    write_file(rig.songs.path / "Collection/other.mid", tune_bytes("Z"));
    const ImportResult r = import_songs(rig.job(), {});
    CHECK(r.copied == 2);
    CHECK(r.duplicates == 1);
    CHECK(r.marks[2] == ui::SongMark::Duplicate); // same.mid: new.mid, renamed.mid, same.mid
    CHECK(tree(rig.songs.path / "Inbox") == ".incoming/\nnew.mid\nrenamed.mid\n");
}

TEST_CASE("usb import: a taken name becomes name (2)") {
    StickRig rig;
    write_file(rig.stick.path / "tune.mid", tune_bytes("new"));
    write_file(rig.songs.path / "Inbox/tune.mid", tune_bytes("old")); // another song, same name
    const ImportResult r = import_songs(rig.job(), {});
    CHECK(r.copied == 1);
    CHECK(read_file(rig.songs.path / "Inbox/tune.mid") == tune_bytes("old"));
    CHECK(read_file(rig.songs.path / "Inbox/tune (2).mid") == tune_bytes("new"));
}

TEST_CASE("usb import: the stick is only read") {
    StickRig rig;
    write_file(rig.stick.path / "a.mid", tune_bytes("1"));
    write_file(rig.stick.path / "sub/b.mid", tune_bytes("2"));
    const std::string before = tree(rig.stick.path);
    struct stat a{};
    struct stat sub{};
    REQUIRE(::stat((rig.stick.path / "a.mid").c_str(), &a) == 0);
    REQUIRE(::stat((rig.stick.path / "sub").c_str(), &sub) == 0);
    // A read-only stick: any attempt to write or make a file on it would fail the copy.
    fs::permissions(rig.stick.path / "sub", fs::perms::owner_read | fs::perms::owner_exec);
    fs::permissions(rig.stick.path, fs::perms::owner_read | fs::perms::owner_exec);
    fs::permissions(rig.stick.path / "a.mid", fs::perms::owner_read);
    const ImportResult r = import_songs(rig.job(), {});
    fs::permissions(rig.stick.path, fs::perms::owner_all);
    fs::permissions(rig.stick.path / "sub", fs::perms::owner_all);
    CHECK(r.copied == 2);
    CHECK(tree(rig.stick.path) == before);
    struct stat a2{};
    REQUIRE(::stat((rig.stick.path / "a.mid").c_str(), &a2) == 0);
    CHECK(a2.st_mtime == a.st_mtime);
    CHECK(read_file(rig.stick.path / "a.mid") == tune_bytes("1"));
}

TEST_CASE("usb import: a link on the stick is not followed") {
    StickRig rig;
    TempDir secret;
    write_file(secret.path / "secret.mid", tune_bytes("S"));
    fs::create_symlink(secret.path / "secret.mid", rig.stick.path / "linked.mid");
    ImportJob job;
    job.stick = rig.stick.path;
    job.songs_folder = rig.songs.path;
    job.songs = {"linked.mid"};
    const ImportResult r = import_songs(job, {});
    CHECK(r.end == ui::ImportEnd::Done); // the stick is there: the song alone failed
    CHECK(r.copied == 0);
    CHECK(r.failed == 1);
    CHECK_FALSE(fs::exists(rig.songs.path / "Inbox/linked.mid"));
}

TEST_CASE("usb import: a folder swapped for a link after the scan does not lead out of the stick") {
    StickRig rig;
    TempDir outside;
    write_file(outside.path / "secret.mid", tune_bytes("S"));
    write_file(rig.stick.path / "Lessons/secret.mid", tune_bytes("L"));
    write_file(rig.stick.path / "a/b/deep.mid", tune_bytes("D"));
    const ImportJob job = rig.job(); // scanned: Lessons/secret.mid, a/b/deep.mid
    fs::remove_all(rig.stick.path / "Lessons");
    fs::create_symlink(outside.path, rig.stick.path / "Lessons"); // a link now, same name
    fs::remove_all(rig.stick.path / "a/b");
    fs::create_symlink(outside.path, rig.stick.path / "a/b"); // a middle folder too
    write_file(outside.path / "deep.mid", tune_bytes("X"));
    const ImportResult r = import_songs(job, {});
    CHECK(r.end == ui::ImportEnd::Done);
    CHECK(r.copied == 0);
    CHECK(r.failed == 2);
    CHECK(tree(rig.songs.path / "Inbox").find(".mid") == std::string::npos);
}

TEST_CASE("usb import: a FIFO where a song was does not hold the copy") {
    StickRig rig;
    write_file(rig.stick.path / "a.mid", tune_bytes("A"));
    write_file(rig.stick.path / "b.mid", tune_bytes("B"));
    const ImportJob job = rig.job();
    fs::remove(rig.stick.path / "a.mid");
    REQUIRE(::mkfifo((rig.stick.path / "a.mid").c_str(), 0600) == 0);
    auto done = std::async(std::launch::async, [&] { return import_songs(job, {}); });
    REQUIRE(done.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
    const ImportResult r = done.get();
    CHECK(r.failed == 1);
    CHECK(r.copied == 1); // b.mid still comes in
    CHECK(r.marks[0] == ui::SongMark::Failed);
}

TEST_CASE("usb import: two songs that the hash cannot tell apart are told apart by their bytes") {
    StickRig rig;
    write_file(rig.stick.path / "a.mid", tune_bytes("1234"));
    write_file(rig.songs.path / "Collection/other.mid", tune_bytes("5678")); // same size, other bytes
    write_file(rig.songs.path / "Collection/same.mid", tune_bytes("1234"));
    write_file(rig.stick.path / "b.mid", tune_bytes("5679")); // same size as both, differs from both
    ImportHooks hooks;
    hooks.hash = [](std::uint64_t, const char*, std::size_t) { return std::uint64_t{7}; };
    const ImportResult r = import_songs(rig.job(), hooks);
    CHECK(r.marks[0] == ui::SongMark::Duplicate); // a.mid is in the library
    CHECK(r.marks[1] == ui::SongMark::Copied);    // b.mid is not, though every hash matches
    CHECK(read_file(rig.songs.path / "Inbox/b.mid") == tune_bytes("5679"));
}

TEST_CASE("stick scan: hidden files and folders, system folders and links are not entered") {
    TempDir stick;
    write_file(stick.path / ".hidden.mid", midi_bytes());
    write_file(stick.path / "._a.mid", midi_bytes());
    write_file(stick.path / ".Trashes/x.mid", midi_bytes());
    write_file(stick.path / "System Volume Information/x.mid", midi_bytes());
    write_file(stick.path / "real.mid", midi_bytes());
    TempDir outside;
    write_file(outside.path / "out.mid", midi_bytes());
    fs::create_symlink(outside.path, stick.path / "link");
    fs::create_symlink(outside.path / "out.mid", stick.path / "linked.mid");
    const StickScan scan = scan_stick(stick.path);
    REQUIRE(scan.songs.size() == 1);
    CHECK(scan.songs[0].path == "real.mid");
}

TEST_CASE("play summariser: sliced rebuild and incremental runs match summarise_plays") {
    auto mk = [](std::uint64_t hash, std::int64_t start, int graded, int hit, int speed = 100,
                 int transpose = 0, RunMode mode = RunMode::Flow,
                 HandFilter hands = HandFilter::Both) {
        RunRecord r;
        r.song_hash = hash;
        r.start_utc_s = r.end_utc_s = start;
        r.local_day = 20000 + static_cast<std::int32_t>(start);
        r.speed_percent = speed;
        r.transpose_semitones = transpose;
        r.mode = mode;
        r.hands = hands;
        r.all = {graded, hit};
        return r;
    };
    std::vector<RunRecord> runs = {
        mk(101, 1, 10, 6),                                            // 600
        mk(0, 2, 10, 10),                                             // zero hash ignored
        mk(101, 1, 10, 9),                                            // exact repeat ignored
        mk(101, 1, 10, 9, 80),                                        // different speed: counts (900)
        mk(102, 3, 4, 4),                                             // too short for a best
        mk(102, 4, 10, 7, 100, 2),                                    // 700
        mk(101, 5, 10, 8, 100, 0, RunMode::Wait, HandFilter::Right),  // 800
    };

    PlaySummariser s;
    s.reset();
    int steps = 0;
    while (s.step(runs, 2) == PlaySummariser::StepResult::Working) {
        CHECK(s.plays().empty()); // previous summary stays intact until the rebuild completes
        ++steps;
    }
    CHECK(steps >= 2);
    CHECK(s.caught_up(runs.size()));

    auto check_matches = [&](const std::unordered_map<std::uint64_t, SongPlays>& got,
                             std::span<const RunRecord> ref_runs) {
        const auto want = summarise_plays(ref_runs);
        REQUIRE(got.size() == want.size());
        for (const auto& [hash, p] : want) {
            const auto it = got.find(hash);
            REQUIRE(it != got.end());
            CHECK(it->second.runs == p.runs);
            CHECK(it->second.last_run_index == p.last_run_index);
            CHECK(it->second.last_day == p.last_day);
            CHECK(it->second.best_permille == p.best_permille);
        }
    };
    check_matches(s.plays(), runs);

    // Incremental additions: duplicate is ignored, new run updates only its hash.
    runs.push_back(mk(101, 1, 10, 10)); // repeat of first run
    std::vector<std::uint64_t> touched;
    CHECK(s.step(runs, 0, &touched) == PlaySummariser::StepResult::Idle);
    CHECK(touched.empty());

    runs.push_back(mk(102, 6, 10, 10)); // new best 1000 for song 102
    CHECK(s.step(runs, 0, &touched) == PlaySummariser::StepResult::Updated);
    CHECK(touched == std::vector<std::uint64_t>{102});
    check_matches(s.plays(), runs);

    // Profile switch: old summary stays readable while the new profile rebuilds in slices.
    const std::vector<RunRecord> other = {mk(201, 10, 10, 5), mk(201, 11, 10, 8),
                                          mk(202, 12, 10, 9)};
    s.reset();
    CHECK(s.step(other, 1) == PlaySummariser::StepResult::Working);
    CHECK(s.plays().contains(101));
    CHECK_FALSE(s.plays().contains(201));
    CHECK(s.step(other, 1) == PlaySummariser::StepResult::Working);
    CHECK(s.step(other, 1) == PlaySummariser::StepResult::Rebuilt);
    CHECK(s.caught_up(other.size()));
    check_matches(s.plays(), other);
}

TEST_CASE("library places: Main, Inbox, folders (folded) and groups stay in one fixed order") {
    std::vector<LibraryPlace> places{
        {LibraryPlaceKind::Group, "Zebra", {}, 20, 3, 1},
        {LibraryPlaceKind::Folder, "Traditional Songs", "Traditional Songs", 0, 66, 0},
        {LibraryPlaceKind::Inbox, "Inbox", {}, 0, 0, 0},
        {LibraryPlaceKind::Folder, "classical", "classical", 0, 4, 0},
        {LibraryPlaceKind::Main, "My songs", {}, 0, 0, 0},
        {LibraryPlaceKind::Group, "Alpha", {}, 10, 5, 0},
        {LibraryPlaceKind::Folder, "Études", "Études", 0, 2, 0},
    };
    sort_library_places(places);
    std::vector<std::string> got;
    for (const LibraryPlace& p : places) {
        got.push_back(p.name);
    }
    CHECK(got == std::vector<std::string>{"My songs", "Inbox", "classical", "Études",
                                          "Traditional Songs", "Alpha", "Zebra"});

    std::vector<std::string> folders{"Traditional Songs", "Folk/Dutch", "Inbox", "classical", ""};
    sort_folder_paths(folders);
    CHECK(folders ==
          std::vector<std::string>{"", "Inbox", "classical", "Folk/Dutch", "Traditional Songs"});

    CHECK(in_inbox("Inbox", false));
    CHECK(in_inbox("Inbox/Sub", false));
    CHECK(in_inbox("Classical", true));
    CHECK_FALSE(in_inbox("Classical", false));
}

TEST_CASE("library view: a background scan or download does not reorder a frozen list") {
    Fixture f;
    f.library.items = {song(1, "Bravo", 3, false, 8), song(2, "Delta", 3, false, 8)};
    f.cat.library_changed();
    REQUIRE(f.cat.sync(f.library, f.runs, f.prefs));
    f.cat.update_view(20000, 1.0);
    REQUIRE(f.cat.shown().size() == 2);
    CHECK(f.cat.song(f.cat.shown()[0]).title == "Bravo");
    CHECK(f.cat.song(f.cat.shown()[1]).title == "Delta");

    f.cat.set_order_frozen(true);
    // A new song lands alphabetically before Bravo during a rescan/download.
    f.library.items.insert(f.library.items.begin(), song(3, "Alpha", 3, false, 8));
    f.cat.library_changed();
    REQUIRE(f.cat.sync(f.library, f.runs, f.prefs));
    f.cat.update_view(20000, 2.0);
    REQUIRE(f.cat.shown().size() == 2);
    CHECK(f.cat.song(f.cat.shown()[0]).title == "Bravo");
    CHECK(f.cat.song(f.cat.shown()[1]).title == "Delta");

    // A player-initiated refresh brings the new song into its sorted place.
    f.cat.refresh_order();
    f.cat.update_view(20000, 3.0);
    REQUIRE(f.cat.shown().size() == 3);
    CHECK(f.cat.song(f.cat.shown()[0]).title == "Alpha");
    CHECK(f.cat.song(f.cat.shown()[1]).title == "Bravo");
    CHECK(f.cat.song(f.cat.shown()[2]).title == "Delta");
}
