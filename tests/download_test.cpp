// SPDX-License-Identifier: GPL-3.0-or-later
// Downloads: HTTPS to listed hosts only, a song's file stays in its folder, a damaged or cut gzip is
// refused. A FolderFetcher stands in for the sites, so no test reaches one. Also the melody manifest's
// licence line and the launcher copy the player made.
#include "../app/desktop_entry.hpp"
#include "catalogue_service.hpp"
#include "upload_test_support.hpp"

#include "etude/gunzip_stream.hpp"
#include "etude/melody_manifest.hpp"
#include "etude/song_catalogue.hpp"
#include "etude/song_categories.hpp"
#include "etude/tar_archive.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <thread>

using namespace etude;
using namespace etude::app;
using namespace upload_test;

namespace {

using Bytes = std::vector<std::uint8_t>;

// gzip -9 of "hello\n" and of "named file\n" (the name a.txt in its header), mtime 0.
const Bytes kHello{0x1f, 0x8b, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0xff, 0xcb, 0x48, 0xcd,
                   0xc9, 0xc9, 0xe7, 0x02, 0x00, 0x20, 0x30, 0x3a, 0x36, 0x06, 0x00, 0x00, 0x00};
const Bytes kNamed{0x1f, 0x8b, 0x08, 0x08, 0x00, 0x00, 0x00, 0x00, 0x02, 0xff, 0x61, 0x2e,
                   0x74, 0x78, 0x74, 0x00, 0xcb, 0x4b, 0xcc, 0x4d, 0x4d, 0x51, 0x48, 0xcb,
                   0xcc, 0x49, 0xe5, 0x02, 0x00, 0xac, 0xb8, 0xbc, 0xf3, 0x0b, 0x00, 0x00, 0x00};

// What the whole-buffer and the streaming reader say about `gz`, handing the stream `piece` bytes at a time.
std::pair<GunzipError, GunzipError> both(const Bytes& gz, std::uint64_t limit, std::string* text = nullptr) {
    std::string out;
    std::size_t at = 0;
    const GunzipError streamed = gunzip_stream(
        [&](std::span<std::uint8_t> into) -> std::ptrdiff_t {
            const std::size_t n = std::min<std::size_t>({3, into.size(), gz.size() - at});
            std::copy_n(gz.begin() + static_cast<std::ptrdiff_t>(at), n, into.begin());
            at += n;
            return static_cast<std::ptrdiff_t>(n);
        },
        [&](std::span<const std::uint8_t> piece) {
            out.append(piece.begin(), piece.end());
            return true;
        },
        limit);
    const GunzipResult whole = gunzip(gz, limit);
    if (text && streamed == GunzipError::None) {
        *text = out == std::string(whole.data.begin(), whole.data.end()) ? out : "<differs>";
    }
    return {whole.error, streamed};
}

Bytes with(Bytes gz, std::size_t at, std::uint8_t value) {
    gz[at] = value;
    return gz;
}

} // namespace

TEST_CASE("gunzip: a good member is read, the size cap is on what comes out") {
    std::string text;
    CHECK(both(kHello, 6, &text) == std::pair(GunzipError::None, GunzipError::None));
    CHECK(text == "hello\n");
    CHECK(both(kNamed, 100, &text).first == GunzipError::None);
    CHECK(text == "named file\n");
    CHECK(both(kHello, 5) == std::pair(GunzipError::TooLarge, GunzipError::TooLarge));
}

TEST_CASE("gunzip: damaged or cut input is refused") {
    const Bytes cut_header(kHello.begin(), kHello.begin() + 5);
    const Bytes cut_data(kHello.begin(), kHello.end() - 9);
    const Bytes cut_trailer(kHello.begin(), kHello.end() - 3);
    Bytes two = kHello;
    two.insert(two.end(), kHello.begin(), kHello.end());
    Bytes endless_name = kNamed;
    std::fill(endless_name.begin() + 10, endless_name.begin() + 16, 'x');
    Bytes trailing = kHello;
    trailing.push_back(0);
    const struct {
        const char* what;
        Bytes gz;
    } bad[] = {
        {"empty", {}},
        {"not gzip", with(kHello, 0, 0x1e)},
        {"not deflate", with(kHello, 2, 7)},
        {"reserved flag", with(kHello, 3, 0x20)},
        {"cut in the header", cut_header},
        {"cut in the data", cut_data},
        {"cut in the trailer", cut_trailer},
        {"wrong CRC", with(kHello, kHello.size() - 8, kHello[kHello.size() - 8] ^ 0xff)},
        {"wrong size", with(kHello, kHello.size() - 4, 9)},
        {"flipped bit", with(kHello, 12, kHello[12] ^ 0x40)},
        {"endless name", endless_name},
        {"a byte after the member", trailing},
        {"a second member", two},
    };
    for (const auto& b : bad) {
        CAPTURE(b.what);
        const auto [whole, streamed] = both(b.gz, 100);
        CHECK(whole != GunzipError::None);
        CHECK(streamed != GunzipError::None);
    }
}

TEST_CASE("fetch: only https, only the catalogue's hosts, redirects stay on https") {
    const std::array<std::string_view, 1> hosts{"www.mutopiaproject.org"};
    CHECK(https_host("https://www.MutopiaProject.org/ftp/x.mid") == "www.mutopiaproject.org");
    CHECK(https_host("http://www.mutopiaproject.org/x").empty());
    CHECK(https_host("https://user@www.mutopiaproject.org/x").empty());
    CHECK(https_host("https://www.mutopiaproject.org:8443/x").empty());
    CHECK(fetch_allowed("https://www.mutopiaproject.org/ftp/x.mid", hosts));
    CHECK_FALSE(fetch_allowed("http://www.mutopiaproject.org/ftp/x.mid", hosts));
    CHECK_FALSE(fetch_allowed("https://evil.example/www.mutopiaproject.org", hosts));
    CHECK_FALSE(fetch_allowed("https://www.mutopiaproject.org.evil.example/x", hosts));
    CHECK(redirect_target("https://a.org/x/y", "/z") == "https://a.org/z");
    CHECK(redirect_target("https://a.org/x/y", "//b.org/q").empty());
    CurlFetcher curl; // refuses before it reaches out
    CHECK_FALSE(curl.fetch("http://www.mutopiaproject.org/", hosts, 1000, {}).ok);
    CHECK_FALSE(curl.fetch("https://example.org/", hosts, 1000, {}).ok);
}

TEST_CASE("link: the player's link reaches public addresses only, over https, at every hop") {
    // A fake resolver and fake requests: nothing reaches the network.
    const auto resolve = [](const std::string& host) -> std::vector<std::string> {
        if (host == "songs.example") {
            return {"93.184.215.14", "2606:2800:21f:cb07:6820:80da:af6b:8b2c"};
        }
        if (host == "home.example") {
            return {"192.168.1.20"};
        }
        if (host == "both.example") {
            return {"93.184.215.14", "10.0.0.5"};
        }
        if (host == "gone.example") {
            return {};
        }
        return {host}; // an address typed as the host
    };
    // This machine's own network, with addresses that look public.
    IpNetwork own;
    std::size_t length = 0;
    REQUIRE(parse_address("2a00:1450:4001:80b::1", own.address.data(), length));
    own.length = length;
    own.bits = 64;
    int requests = 0;
    std::string redirect;
    const auto follow = [&](const std::string& url) {
        requests = 0;
        return follow_link(url, resolve, std::span<const IpNetwork>(&own, 1), [&](const std::string& at) {
            FetchResult r;
            if (++requests == 1 && !redirect.empty()) {
                r.status = 302;
                r.final_url = redirect;
                return r;
            }
            r.ok = true;
            r.status = 200;
            r.final_url = at;
            return r;
        });
    };
    // Never asked for: private, local and special addresses, typed or resolved to.
    for (const char* host :
         {"127.0.0.1", "2130706433", "0177.0.0.1", "10.0.0.1", "10.255.255.255", "172.16.0.1", "172.31.255.255", "192.168.0.1",
          "169.254.169.254", "0.0.0.0", "100.64.0.1", "100.127.255.255", "224.0.0.1", "255.255.255.255",
          "[::1]", "[::]", "[fe80::1]", "[fc00::1]", "[fd12:3456::1]", "[ff02::1]", "[::ffff:192.168.1.1]",
          "[64:ff9b::a00:1]", "[2002:c0a8:101::1]", "[2a00:1450:4001:80b::99]", "home.example",
          "both.example"}) {
        CAPTURE(host);
        const FetchResult r = follow("https://" + std::string(host) + "/a.mid");
        CHECK_FALSE(r.ok);
        CHECK(r.reason == "That link points into your own network, not the internet");
        CHECK(requests == 0);
    }
    // Public, up to the edges of the private ranges.
    for (const char* host : {"songs.example", "172.15.255.255", "172.32.0.0", "100.63.255.255", "100.128.0.0",
                             "192.169.0.1", "[2606:4700::1111]", "[2a00:1450:4001:80c::1]"}) {
        CAPTURE(host);
        CHECK(follow("https://" + std::string(host) + "/a.mid").ok);
        CHECK(requests == 1);
    }
    for (const char* url : {"http://songs.example/a.mid", "ftp://songs.example/a.mid", "songs.example/a.mid",
                            "https://me:secret@songs.example/a.mid", "https://songs.example:8080/a.mid",
                            "https://gone.example/a.mid", "file:///etc/passwd"}) {
        CAPTURE(url);
        CHECK_FALSE(follow(url).ok);
        CHECK(requests == 0);
    }
    // A redirect is held to the same rules before it is followed.
    for (const char* to : {"http://songs.example/a.mid", "https://home.example/a.mid", "https://127.0.0.1/a.mid"}) {
        CAPTURE(to);
        redirect = to;
        CHECK_FALSE(follow("https://songs.example/a.mid").ok);
        CHECK(requests == 1);
    }
    // A redirect may be longer than a pasted link (a signed address), within reason.
    redirect = "https://songs.example/b.mid?signed=" + std::string(kMaxRedirectBytes - 100, 'a');
    CHECK(follow("https://songs.example/a.mid").ok);
    redirect = "https://songs.example/b.mid?signed=" + std::string(kMaxRedirectBytes, 'a');
    CHECK_FALSE(follow("https://songs.example/a.mid").ok);
    redirect = "https://93.184.215.14/b.mid";
    const FetchResult moved = follow("https://songs.example/a.mid");
    CHECK(moved.ok);
    CHECK(moved.final_url == redirect);
    // The socket is checked again as it opens (a name may resolve differently a moment later): none is
    // made for this machine's own address.
    CHECK(curl_get_public("https://127.0.0.1/a.mid", 1000, {}, {}).reason ==
          "That link points into your own network, not the internet");
}

TEST_CASE("catalogue: a song file comes only from under its catalogue, and is named inside its folder") {
    CatalogueEntry e;
    e.source = CatalogueId::OpenScoreLieder;
    const std::string base = "https://raw.githubusercontent.com/OpenScore/Lieder/main/scores/";
    e.url = base + "Abbott,_Jane_Bingham/_/Just_for_Today/lc6583477.mscx";
    CHECK(catalogue_file_allowed(e));
    for (const std::string& bad : {base + "../../../evil/main/x.mscx", base + "a/%2e%2e/lc1.mscx",
                                   base + "a%2fb/lc1.mscx", base + "a/lc1.mscx?x=1", base + "a\\..\\lc1.mscx",
                                   std::string("https://raw.githubusercontent.com/Evil/Lieder/main/scores/a/lc1.mscx"),
                                   std::string("http://raw.githubusercontent.com/OpenScore/Lieder/main/scores/a/lc1.mscx")}) {
        CAPTURE(bad);
        e.url = bad;
        CHECK_FALSE(catalogue_file_allowed(e));
    }
    e = CatalogueEntry{};
    e.composer = "Chopin";
    e.title = "Etudes, Opus 10: No. 1";
    e.url = "https://www.piano-midi.de/midis/chopin/chpn_op10_e01.MID?x=1";
    CHECK(catalogue_file_name(e) == "Chopin - Etudes, Opus 10_ No. 1.mid");
    e.composer.clear();
    e.title = "../a/b?";
    CHECK(catalogue_file_name(e) == "_a_b_.mid");
}

TEST_CASE("catalogue: a Lieder score is offered only where the server has its file") {
    // From OpenScore Lieder's data/scores.yaml and data/corpus_conversion.json (CC0),
    // https://github.com/OpenScore/Lieder. The second score has no file; the third is in a folder
    // the file list still names the old way; the last two composers' folders were renamed and
    // neither list says so.
    std::vector<CatalogueEntry> entries;
    parse_openscore_lieder(
        "6583477:\n  path: Abbott,_Jane_Bingham/_/Just_for_Today\n"
        "8707581:\n  path: Brahms,_Johannes/Marienlieder,_Op.22/1_Der_englische_Gruss\n"
        "6258870:\n  path: Faisst,_Clara_Mathilda/4_Lieder,_Op.11/01_Wanderlied\n"
        "6022316:\n  path: Hensel,_Fanny_(Mendelssohn)/3_Songs/1_Das_Heimweh\n"
        "6586675:\n  path: Barnard,_Charlotte_Alington_-_aka_Claribel/_/The_Brook\n",
        entries);
    REQUIRE(entries.size() == 5);
    keep_openscore_lieder_files("<html>moved</html>", entries);
    CHECK(entries.size() == 5);
    keep_openscore_lieder_files(
        R"([{"in": "../scores/Abbott,_Jane_Bingham/_/Just_for_Today/lc6583477.mscx"},
            {"in": "../scores/Faisst,_Clara_Mathilda/4_Lieder,_Op._11/1_Wanderlied/lc6258870.mscx"},
            {"in": "../scores/Hensel,_Fanny_(Mendelssohn)/3_Songs/1_Das_Heimweh/lc6022316.mscx"},
            {"in": "../scores/Barnard,_Charlotte_Alington_-_aka_Claribel/_/The_Brook/lc6586675.mscx"}])",
        entries);
    REQUIRE(entries.size() == 4);
    CHECK(entries[0].id == "6583477");
    CHECK(entries[1].url.ends_with("/4_Lieder,_Op.11/01_Wanderlied/lc6258870.mscx"));
    CHECK(entries[2].url.ends_with("/scores/Hensel,_Fanny/3_Songs/1_Das_Heimweh/lc6022316.mscx"));
    CHECK(
        entries[3].url.ends_with("/scores/Barnard,_Charlotte_Alington/_/The_Brook/lc6586675.mscx"));
    // A file list that does not come leaves the listing whole, and says so.
    TempDir temp;
    write_file(temp.path / "raw.githubusercontent.com/OpenScore/Lieder/main/data/scores.yaml",
               "6583477:\n  path: Abbott,_Jane_Bingham/_/Just_for_Today\n");
    FolderFetcher sites(temp.path.string());
    std::string reason;
    CHECK(fetch_catalogue_index(sites, CatalogueId::OpenScoreLieder, entries, reason, {}));
    CHECK(entries.size() == 1);
    CHECK_FALSE(reason.empty());
}

TEST_CASE(
    "catalogue: the listing's composer years are kept, and an old cache is read and refetched") {
    std::vector<CatalogueEntry> entries;
    bool more = false;
    parse_mutopia_page(read_file(fs::path(ETUDE_TEST_CATALOGUE_DIR) / "mutopia-solo-last.html"),
                       entries, more);
    REQUIRE(entries.size() == 6);
    CHECK(entries[0].composer_born == 1813); // Verdi
    CHECK(entries[5].composer_born == 1762); // Yaniewicz, dated by the listing alone
    CHECK(categories_of(entries[5]).era == SongEra::Classical);
    CHECK(categories_of(entries[5]).styles == category_bit(SongStyle::Popular));

    const std::string cache = write_catalogue_cache(CatalogueId::Mutopia, 5, entries);
    std::int64_t when = 0;
    std::vector<CatalogueEntry> back;
    REQUIRE(read_catalogue_cache(cache, CatalogueId::Mutopia, when, back));
    CHECK(when == 5);
    CHECK(back == entries);
    // A cache written before the year was kept: its songs stay searchable, and it is due again.
    const std::string old = "etude-catalogue\t1\tmutopia\t5\n"
                            "1\tValse\tR. Kumar\tClassical\tPublic domain\t\t\t"
                            "https://www.mutopiaproject.org/ftp/KumarR/valse/valse.mid\t\n";
    REQUIRE(read_catalogue_cache(old, CatalogueId::Mutopia, when, back));
    CHECK(when == 0);
    REQUIRE(back.size() == 1);
    // With no year and a composer the app does not know, the listing's period gives the era.
    CHECK(categories_of(back[0]).era == SongEra::Classical);
}

TEST_CASE("catalogue: the style and era of listed songs") {
    constexpr std::uint16_t kJazz = category_bit(SongStyle::Jazz);
    constexpr std::uint16_t kRag = category_bit(SongStyle::Rag);
    constexpr std::uint16_t kPopular = category_bit(SongStyle::Popular);
    constexpr std::uint16_t kFolk = category_bit(SongStyle::Folk);
    constexpr std::uint16_t kMarch = category_bit(SongStyle::March);
    constexpr std::uint16_t kWaltz = category_bit(SongStyle::Waltz);
    constexpr std::uint16_t kNocturne = category_bit(SongStyle::Nocturne);
    struct Row {
        const char* title;
        const char* composer;
        int born;
        const char* detail;
        std::uint16_t styles;
        SongEra era;
    };
    // Title, composer, year, opus and style as Mutopia's piano listing gives them.
    const Row rows[] = {
        {"Maple Leaf Rag", "S. Joplin", 1868, "Jazz", kJazz | kRag, SongEra::Modern},
        {"The Entertainer", "S. Joplin", 1868, "Jazz", kJazz, SongEra::Modern},
        {"The Washington Post", "J. P. Sousa", 1854, "March", kMarch, SongEra::Romantic},
        {"Nocturne", "J. Field", 1782, "H.37, Classical", kNocturne, SongEra::Romantic},
        {"Walzer h-moll", "F. F. Chopin", 1810, "Op. 69, No. 2, Romantic", kWaltz,
         SongEra::Romantic},
        {"The Countess of Farnham's Waltz", "Spagnoletti", 0, "Popular / Dance", kPopular | kWaltz,
         SongEra::Unknown},
        {"Valse", "R. Kumar", 1988, "Classical", kWaltz, SongEra::Contemporary},
        {"John Barleycorn", "Traditional", 0, "Folk", kFolk, SongEra::Unknown},
        // Set by hand, whatever year the listing gives.
        {"Prelude in C# minor", "S. Rachmaninoff", 1873, "Op. 3, No. 2, Romantic", 0,
         SongEra::Romantic},
        {"Sonatine I - Allegro", "F. Kuhlau", 1786, "O 20, No. 1: 1, Classical", 0,
         SongEra::Classical},
    };
    for (const Row& r : rows) {
        CAPTURE(r.title);
        CatalogueEntry e;
        e.title = r.title;
        e.composer = r.composer;
        e.composer_born = r.born;
        e.detail = r.detail;
        CHECK(categories_of(e).styles == r.styles);
        CHECK(categories_of(e).era == r.era);
    }
    std::vector<CatalogueEntry> lieder;
    parse_openscore_lieder(
        read_file(fs::path(ETUDE_TEST_CATALOGUE_DIR) / "openscore-lieder-slice.yaml"), lieder);
    const std::pair<std::uint16_t, SongEra> expected[] = {
        {0, SongEra::Modern},        // Debussy, Mandoline
        {kMarch, SongEra::Romantic}, // Holmes, Marche gauloise
        {0, SongEra::Romantic},      // Schubert, Der Erlkonig
        {0, SongEra::Romantic},      // Richard Strauss, Morgen!
        {kWaltz, SongEra::Unknown},  // Tegner, Walzer
    };
    REQUIRE(lieder.size() == std::size(expected));
    for (std::size_t i = 0; i < lieder.size(); ++i) {
        CAPTURE(lieder[i].title);
        CHECK(categories_of(lieder[i]).styles == expected[i].first);
        CHECK(categories_of(lieder[i]).era == expected[i].second);
    }
}

TEST_CASE("catalogue: a DCMLab corpus table lists its scores") {
    // Rows from schumann_kinderszenen and chopin_mazurkas metadata.tsv, the columns cut to those
    // read and a few beside them. https://github.com/DCMLab/dcml_corpora, CC BY-NC-SA 4.0.
    std::vector<CatalogueEntry> entries;
    parse_dcml_corpus(
        "piece\tcomposer\tworkTitle\tmovementNumber\tmovementTitle\tworkNumber\ttitle_text\n"
        "n01\tRobert Schumann\tKinderszenen\t1\tVon fremden Ländern und Menschen\tOp.15\t"
        "\"Von fremden Ländern und Menschen\n(Of Foreign Lands\tand \"\"Peoples\"\")\"\n"
        "BI105-2op30-2\tFrédéric Chopin\tMazurkas\t2\t\tOp. 30\t\"Mazurkas, Op. 30\"\r\n"
        "BI134\tFrédéric Chopin\tMazurka\t\t\tBI134\t\n",
        "schumann_kinderszenen", entries);
    REQUIRE(entries.size() == 3);
    CHECK(entries[0].title == "Kinderszenen: 1. Von fremden Ländern und Menschen");
    CHECK(entries[0].detail == "Op.15");
    CHECK(entries[0].url ==
          "https://raw.githubusercontent.com/DCMLab/schumann_kinderszenen/main/MS3/n01.mscx");
    CHECK(entries[0].licence == "CC BY-NC-SA 4.0");
    CHECK_FALSE(entries[0].credit.empty());
    CHECK(entries[1].title == "Mazurkas, Op. 30 No. 2");
    CHECK(entries[2].title == "Mazurka, BI134");
    // One corpus's table that does not come leaves the others' songs, and says so.
    TempDir temp;
    write_file(temp.path /
                   "raw.githubusercontent.com/DCMLab/schumann_kinderszenen/main/metadata.tsv",
               "piece\tcomposer\tworkTitle\tmovementNumber\tmovementTitle\tworkNumber\n"
               "n01\tRobert Schumann\tKinderszenen\t1\tVon fremden Ländern und Menschen\tOp.15\n");
    FolderFetcher sites(temp.path.string());
    std::string reason;
    CHECK(fetch_catalogue_index(sites, CatalogueId::Dcml, entries, reason, {}));
    CHECK(entries.size() == 1);
    CHECK_FALSE(reason.empty());
}

TEST_CASE("catalogue: only the songs known to read right are taken from every piano piece") {
    // A song whose singer the loader sets aside, then as the listing has them: one whose melody
    // it cannot tell, a solo piece, a choir hymn, a duet, and songs with a horn.
    const std::string html =
        read_file(fs::path(ETUDE_TEST_CATALOGUE_DIR) / "mutopia-piano-slice.html");
    std::vector<CatalogueEntry> entries;
    bool more = false;
    parse_mutopia_page(html, entries, more, MutopiaListing::Songs);
    parse_mutopia_page(html, entries, more, MutopiaListing::Songs); // each piece once
    REQUIRE(entries.size() == 1);
    CHECK(entries[0].url.ends_with("/Vocalise1.mid"));
    CHECK(entries[0].detail.starts_with("Voice"));
}

TEST_CASE("catalogue service: a download lands in the catalogue's folder and never replaces a file") {
    TempDir temp;
    const fs::path root = temp.path;
    write_file(root / "sites/www.mutopiaproject.org/cgibin/make-table.cgi",
        read_file(fs::path(ETUDE_TEST_CATALOGUE_DIR) / "mutopia-solo-last.html"));
    const std::string rondo = read_file(fs::path(ETUDE_TEST_DATA_DIR) / "satie-gymnopedie-1.mid");
    write_file(root / "sites/www.mutopiaproject.org/ftp/WanhalJ/O42/wanhal-rondo/wanhal-rondo.mid", rondo);
    write_file(root / "sites/www.mutopiaproject.org/ftp/Yaniewicz/leslanciers/leslanciers.mid", "<html>not a song</html>");
    CatalogueService::Options o;
    o.cache_dir = root / "cache";
    o.songs_dir = root / "songs";
    o.fetcher = std::make_unique<FolderFetcher>((root / "sites").string());
    o.debounce = std::chrono::milliseconds(20);
    o.now_utc_s = [] { return std::int64_t{1'760'000'000}; };
    CatalogueService s(std::move(o));
    const auto until = [&](auto done) {
        for (int i = 0; i < 3000; ++i) {
            s.poll();
            if (done()) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    };
    const auto entry = [&](std::string_view title) -> std::uint32_t {
        const CatalogueSnapshot* snap = s.snapshot();
        for (std::uint32_t i = 0; snap && i < snap->entries.size(); ++i) {
            if (snap->entries[i].title == title) {
                return i;
            }
        }
        return ~0u;
    };
    s.start();
    s.set_online(true);
    REQUIRE(until([&] { return entry("Rondo") != ~0u && entry("Les Lanciers") != ~0u; }));
    const std::uint32_t song = entry("Rondo");
    s.download(song);
    REQUIRE(until([&] { return s.file(song).state == CatalogueFile::State::Kept; }));
    const fs::path kept = root / "songs/Mutopia/J. Wanhal - Rondo.mid";
    CHECK(read_file(kept) == rondo);
    REQUIRE(s.take_download());
    s.forget(catalogue_entry_key(CatalogueId::Mutopia, "192")); // deleted from the library: can come again
    REQUIRE(until([&] { return s.file(song).state == CatalogueFile::State::None; }));
    s.download(song);
    REQUIRE(until([&] { return s.file(song).state == CatalogueFile::State::Kept; }));
    const auto again = s.take_download();
    REQUIRE(again);
    CHECK(again->path == root / "songs/Mutopia/J. Wanhal - Rondo (2).mid");
    CHECK(read_file(kept) == rondo);
    // A file that is not a song fails and is not kept.
    const std::uint32_t fake = entry("Les Lanciers");
    s.download(fake);
    REQUIRE(until([&] { return s.file(fake).state == CatalogueFile::State::Failed; }));
}

TEST_CASE("catalogue service: a MuseScore 2 score is not kept, and its entry stays marked") {
    TempDir temp;
    const fs::path root = temp.path;
    const fs::path lieder = root / "sites/raw.githubusercontent.com/OpenScore/Lieder/main";
    write_file(lieder / "data/scores.yaml",
               "6583477:\n  path: Abbott,_Jane_Bingham/_/Just_for_Today\n");
    const fs::path score = lieder / "scores/Abbott,_Jane_Bingham/_/Just_for_Today/lc6583477.mscx";
    write_file(score, "<museScore version=\"2.06\"><Score/></museScore>\n");
    // A new service on the same cache folder each time, which downloads the one song.
    const auto run = [&] {
        CatalogueService::Options o;
        o.cache_dir = root / "cache";
        o.songs_dir = root / "songs";
        o.fetcher = std::make_unique<FolderFetcher>((root / "sites").string());
        o.debounce = std::chrono::milliseconds(0);
        o.now_utc_s = [] { return std::int64_t{1'760'000'000}; };
        CatalogueService s(std::move(o));
        s.start();
        s.set_online(true);
        for (int i = 0; i < 3000 && (!s.snapshot() || s.snapshot()->entries.empty()); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            s.poll();
        }
        REQUIRE(s.snapshot());
        REQUIRE(s.snapshot()->entries.size() == 1);
        REQUIRE(s.wait_idle(std::chrono::seconds(30)));
        s.download(0);
        REQUIRE(s.wait_idle(std::chrono::seconds(30)));
        s.poll();
        CHECK(s.file(0).state == CatalogueFile::State::Failed);
        CHECK(s.file(0).unreadable);
        CHECK(s.file_reason(0) == kOlderScoreReason);
        CHECK_FALSE(s.take_download());
    };
    run();
    for (const auto& left : fs::recursive_directory_iterator(root / "cache/files")) {
        CHECK_FALSE(left.is_regular_file()); // no preview copy either
    }
    // A file that would be kept now stands at the address: the remembered entry never asks for it.
    write_file(score, "<museScore version=\"3.02\"><Score/></museScore>\n");
    run();
    CHECK_FALSE(fs::exists(root / "songs"));
}

TEST_CASE("melody manifest: a file with no licence line is refused") {
    const std::string tail = "path | one | Path one | sprout\ngoal | one | a.mid | First goal\n";
    CHECK(parse_melody_manifest("file | a.mid | Piece A | Someone | 1 | Own transcription | CC0-1.0\n" + tail).ok());
    CHECK_FALSE(parse_melody_manifest("file | a.mid | Piece A | Someone | 1 | Own transcription |\n" + tail).ok());
    CHECK_FALSE(parse_melody_manifest("file | a.mid | Piece A | Someone | 1 |\n" + tail).ok());
    CHECK(parse_melody_manifest("song | b.abc | Japan | An anthem | A print of 1893 | CC0-1.0\n")
              .ok());
    CHECK_FALSE(parse_melody_manifest("song | b.abc | Japan | An anthem | A print of 1893\n").ok());
}

TEST_CASE("launcher: a copy the player made is never touched") {
    TempDir t;
    const fs::path root = t.path;
    write_file(root / "system/applications/etude.desktop", "[Desktop Entry]\nExec=etude\nIcon=etude\n");
    const std::string theirs = "[Desktop Entry]\nName=My etude\nExec=/home/me/etude\nIcon=mine\n";
    const fs::path mine = root / "home/applications/etude.desktop";
    write_file(mine, theirs);
    DesktopFolders folders;
    folders.data_home = root / "home";
    folders.data_dirs = {root / "system"};
    const unsigned char png[] = {0x89, 'P', 'N', 'G'};
    CHECK(apply_launcher_colour(folders, etude::IconColour::Teal, png) == DesktopResult::Unchanged);
    CHECK(apply_launcher_colour(folders, etude::IconColour::Wine, png) == DesktopResult::Unchanged);
    CHECK(read_file(mine) == theirs);
}
