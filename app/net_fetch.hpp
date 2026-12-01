// SPDX-License-Identifier: GPL-3.0-or-later
// Downloads: a file from a free song catalogue ("Get songs") or from a link the player pasted on
// the phone page, read whole into memory. Never on the frame thread.
//
// Rules every fetcher keeps: HTTPS only, the server's certificate checked against the system's
// trusted roots and its host name; a time limit to connect, a stall limit while reading and a limit
// on the whole request; at most `max_bytes`; a User-Agent that names the app; and at least
// `kFetchSpacing` between two requests to the same host.
//
// `fetch` reaches only the hosts it is given (a redirect to any other host or to plain HTTP fails).
// `fetch_link`, for the player's own link, reaches any host on the internet and nothing else: never
// this machine or its network, whatever the name resolves to.
#pragma once

#include "etude/upload_network.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace etude::app {

inline constexpr std::chrono::milliseconds kFetchSpacing{1000};
inline constexpr std::chrono::seconds kFetchConnectLimit{10};
// A read that brings nothing new for this long fails.
inline constexpr std::chrono::seconds kFetchStallLimit{20};
// A request that has not finished in this long fails, however it trickles in.
inline constexpr std::chrono::seconds kFetchTotalLimit{120};
inline constexpr int kFetchMaxRedirects = 3;
// The largest song file downloaded, from a catalogue or a link.
inline constexpr std::uint64_t kMaxFetchedBytes = 8u << 20;
// The longest link taken from the player, and the longest one a redirect of theirs may point at (a
// site's signed download address is long).
inline constexpr std::size_t kMaxLinkBytes = 500;
inline constexpr std::size_t kMaxRedirectBytes = 4096;
// The User-Agent sent with every request.
std::string_view fetch_user_agent();

struct FetchResult {
    bool ok = false;
    bool cancelled = false;
    int status = 0;      // the HTTP status, 0 when none came
    std::string body;    // when ok
    std::string reason;  // when not: a few words for the player ("No connection", "Not found")
    // When not: the technical cause, for a message that says what happened ("timed out after 15 s",
    // "could not resolve host"); empty when the fetcher has nothing more than `reason`.
    std::string detail;
    std::string final_url; // after redirects
};

// Called as bytes arrive: (received, total or 0 when unknown). False cancels the fetch.
using FetchProgress = std::function<bool(std::uint64_t received, std::uint64_t total)>;

class Fetcher {
  public:
    virtual ~Fetcher() = default;
    // Blocks until the file is in, fails or is cancelled. `hosts`: the hosts it may reach.
    virtual FetchResult fetch(std::string_view url, std::span<const std::string_view> hosts,
                              std::uint64_t max_bytes, const FetchProgress& progress) = 0;
    // The same for the player's own link (follow_link). A fetcher without it refuses.
    virtual FetchResult fetch_link(std::string_view url, std::uint64_t max_bytes,
                                   const FetchProgress& progress);
};

// The host of an https URL ("www.mutopiaproject.org"), lowercased; empty for any other URL (plain
// http, user info, no host, a port other than 443).
std::string https_host(std::string_view url);
// `url` is https and its host is one of `hosts` (exactly, case aside).
bool fetch_allowed(std::string_view url, std::span<const std::string_view> hosts);
// A redirect's Location read against the URL that gave it: an absolute URL as it is, "/path"
// on the same scheme and host; empty for anything else.
std::string redirect_target(std::string_view from, std::string_view location);
// The player's words for an HTTP status that is not a success.
std::string_view http_status_reason(int status);

// A host name's addresses as text; none when it does not resolve.
using HostResolver = std::function<std::vector<std::string>(const std::string& host)>;
// One GET that follows no redirect: a redirect comes back not ok, with its 3xx `status` and its
// target in `final_url`.
using LinkRequest = std::function<FetchResult(const std::string& url)>;

// The player's link, followed hop by hop. Every address on the way must be https on its usual port
// with no user name, and every address its host resolves to must be public (is_public_address) and
// outside the machine's own networks `own`; only then is `request` called.
FetchResult follow_link(std::string_view url, const HostResolver& resolve,
                        std::span<const IpNetwork> own, const LinkRequest& request);
// The name of the file a link points at: its path's last part, percent decoded. Empty when the text
// is no link follow_link takes or the path ends in '/'.
std::string link_file_name(std::string_view url);
// One GET of a link (a LinkRequest) over libcurl, with no proxy. The address of the connection it
// is about to open is checked again, so a name that resolves differently a moment later still
// cannot reach this machine or its network.
FetchResult curl_get_public(const std::string& url, std::uint64_t max_bytes,
                            const FetchProgress& progress, std::span<const IpNetwork> own);

// The system's HTTPS (libcurl, with the platform's certificates). Thread-safe: the pacing between
// requests is shared.
class CurlFetcher final : public Fetcher {
  public:
    CurlFetcher();
    ~CurlFetcher() override;
    FetchResult fetch(std::string_view url, std::span<const std::string_view> hosts,
                      std::uint64_t max_bytes, const FetchProgress& progress) override;
    FetchResult fetch_link(std::string_view url, std::uint64_t max_bytes,
                           const FetchProgress& progress) override;
};

// A developer's stand-in that reads files from a folder instead of the network, for the tests and
// the audit's Get songs screens (--catalogue-sites): "https://host/a/b.mid" is DIR/host/a/b.mid. A
// missing file is a 404. A song file arrives at `bytes_per_s` (0: all at once), in steps, with the
// progress called as for a real fetch; `fail_first` makes the first fetch of each URL fail with "No connection" (to show a retry).
// `hold(true)` keeps a song file half in, with the progress called again and again, until
// `hold(false)` or a cancel: a test then sees the Fetching state however slow the machine.
class FolderFetcher final : public Fetcher {
  public:
    explicit FolderFetcher(std::string folder, std::uint64_t bytes_per_s = 0,
                           bool fail_first = false);
    FetchResult fetch(std::string_view url, std::span<const std::string_view> hosts,
                      std::uint64_t max_bytes, const FetchProgress& progress) override;
    // Fetches asked for so far.
    int fetches() const { return fetches_.load(); }
    void hold(bool on) { hold_.store(on); }

  private:
    std::string folder_;
    std::uint64_t bytes_per_s_ = 0;
    bool fail_first_ = false;
    std::string failed_; // URLs failed once, '\n' separated
    std::atomic<int> fetches_{0};
    std::atomic<bool> hold_{false};
};

} // namespace etude::app
