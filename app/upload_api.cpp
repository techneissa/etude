// SPDX-License-Identifier: GPL-3.0-or-later
#include "upload_api.hpp"

#include "etude/upload_network.hpp"
#include "etude/upload_rules.hpp"

#include <array>
#include <chrono>
#include <optional>
#include <utility>

namespace etude::app {

namespace {

constexpr std::uint32_t kPinRange = 10000;
// The largest multiple of 10000 below 2^32: a random number at or past it is drawn again, so
// every PIN is equally likely.
constexpr std::uint32_t kPinLimit = 4'294'960'000u;

std::string json_string(std::string_view text) { return "\"" + json_escape(text) + "\""; }

ApiReply error_reply(int status, std::string_view message) {
    ApiReply r;
    r.status = status;
    r.body = "{\"error\":" + json_string(message) + "}";
    return r;
}

std::string session_cookie(const std::string& token) {
    // Not Secure: the page is served over plain HTTP on the home network. Not readable by scripts,
    // and never sent with a request from another site.
    return std::string(kSessionCookie) + "=" + token +
           "; Path=/; HttpOnly; SameSite=Strict; Max-Age=" + std::to_string(kSessionIdleMs / 1000);
}

// The file name a link's song is stored under: the one it ended at, else the one that was pasted.
// Empty when neither names a song.
std::string link_song_name(std::string_view ended_at, std::string_view pasted) {
    for (const std::string_view url : {ended_at, pasted}) {
        std::string name = link_file_name(url);
        if (is_song_extension(lower_extension(name))) {
            return name;
        }
    }
    return {};
}

// A link as it is remembered: no spaces round it, no fragment.
std::string kept_address(std::string_view address) {
    address = address.substr(0, address.find('#'));
    const std::size_t first = address.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    return std::string(address.substr(first, address.find_last_not_of(" \t\r\n") - first + 1));
}

} // namespace

UploadApi::UploadApi(Options options)
    : options_(std::move(options)),
      service_(options_.songs, options_.removed, options_.open_song, options_.song_length),
      auth_("") {}

void UploadApi::start() {
    std::uint32_t r = options_.random32();
    while (r >= kPinLimit) {
        r = options_.random32();
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    auth_ = UploadAuth(pin_from_random(r % kPinRange));
    life_.start(now());
    progress_ = UploadProgress();
}

void UploadApi::stop() {
    const std::lock_guard<std::mutex> lock(mutex_);
    auth_.clear();
    life_.stop();
}

bool UploadApi::tick() {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (!life_.tick(now())) {
        return false;
    }
    auth_.clear();
    return true;
}

std::string UploadApi::pin() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return auth_.pin();
}

UploadStatus UploadApi::status() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return life_.status();
}

UploadMs UploadApi::remaining_ms() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return life_.remaining_ms(now());
}

std::string UploadApi::reason() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return life_.reason();
}

void UploadApi::fail(std::string reason) {
    const std::lock_guard<std::mutex> lock(mutex_);
    auth_.clear();
    life_.fail(std::move(reason));
}

std::string UploadApi::make_token() {
    std::array<std::uint8_t, 16> bytes{};
    for (std::size_t i = 0; i < bytes.size(); i += 4) {
        const std::uint32_t r = options_.random32();
        for (std::size_t k = 0; k < 4; ++k) {
            bytes[i + k] = static_cast<std::uint8_t>(r >> (8 * k));
        }
    }
    return token_from_bytes(bytes);
}

bool UploadApi::authorize(std::string_view cookie_header) {
    const std::string_view token = cookie_value(cookie_header, kSessionCookie);
    const std::lock_guard<std::mutex> lock(mutex_);
    const UploadMs t = now();
    if (life_.status() == UploadStatus::Off || life_.status() == UploadStatus::Error ||
        !auth_.check(token, t)) {
        return false;
    }
    life_.touch(t);
    return true;
}

ApiReply UploadApi::login(std::string_view pin) {
    const std::string token = make_token();
    const std::lock_guard<std::mutex> lock(mutex_);
    const UploadMs t = now();
    const LoginAnswer answer = auth_.login(pin, token, t);
    switch (answer.result) {
    case LoginResult::Ok: {
        life_.touch(t);
        ApiReply r;
        r.body = "{\"signed_in\":true}";
        r.set_cookie = session_cookie(answer.token);
        return r;
    }
    case LoginResult::Locked:
        return error_reply(429, "Too many tries. Wait " +
                                    std::to_string((answer.retry_ms + 999) / 1000) + " seconds.");
    case LoginResult::BadFormat:
    case LoginResult::WrongPin:
        break;
    }
    return error_reply(403, "That is not the PIN on the Pi's screen");
}

ApiReply UploadApi::logout(std::string_view cookie_header) {
    const std::string_view token = cookie_value(cookie_header, kSessionCookie);
    const std::lock_guard<std::mutex> lock(mutex_);
    auth_.logout(token);
    ApiReply r;
    r.body = "{\"signed_in\":false}";
    r.set_cookie = std::string(kSessionCookie) + "=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0";
    return r;
}

ApiReply UploadApi::session(std::string_view cookie_header) {
    const std::string_view token = cookie_value(cookie_header, kSessionCookie);
    const std::lock_guard<std::mutex> lock(mutex_);
    ApiReply r;
    const UploadMs t = now();
    // Asking is not use: the time left shown to the phone does not restart by being read.
    r.body = auth_.check(token, t) ? "{\"signed_in\":true,\"remaining_s\":" +
                                         std::to_string((life_.remaining_ms(t) + 999) / 1000) + "}"
                                   : "{\"signed_in\":false}";
    return r;
}

ApiReply UploadApi::files() {
    const Listing listing = service_.list();
    ApiReply r;
    r.body = "{\"files\":[";
    for (std::size_t i = 0; i < listing.files.size(); ++i) {
        const ListedFile& f = listing.files[i];
        r.body +=
            (i == 0 ? "" : ",") + std::string("{\"path\":") + json_string(f.path) +
            ",\"size\":" + std::to_string(f.size) + ",\"kind\":" + json_string(f.kind) +
            (f.length_s > 0.0 ? ",\"length\":" + std::to_string(static_cast<long>(f.length_s + 0.5))
                              : std::string()) +
            "}";
    }
    r.body += "],\"folders\":[";
    for (std::size_t i = 0; i < listing.folders.size(); ++i) {
        r.body += (i == 0 ? "" : ",") + json_string(listing.folders[i]);
    }
    r.body += std::string("],\"truncated\":") + (listing.truncated ? "true" : "false") + "}";
    return r;
}

ApiReply UploadApi::result_reply(const ServiceResult& result) {
    if (!result.ok) {
        return refused(result.error);
    }
    ApiReply r;
    r.body = result.path.empty() ? "{\"ok\":true}"
                                 : "{\"ok\":true,\"path\":" + json_string(result.path) + "}";
    return r;
}

ApiReply UploadApi::rename(std::string_view path, std::string_view new_name) {
    return result_reply(service_.rename(path, new_name));
}

ApiReply UploadApi::move(std::string_view path, std::string_view folder) {
    return result_reply(service_.move(path, folder));
}

ApiReply UploadApi::remove(std::string_view path) { return result_reply(service_.remove(path)); }

ApiReply UploadApi::link(std::string_view address, const std::function<bool()>& wanted) {
    if (options_.links == nullptr) {
        return error_reply(400, "Links are not downloaded here");
    }
    if (linking_.exchange(true)) {
        return error_reply(409, "Another link is still downloading");
    }
    struct Transfer { // also ends the transfer when an error is thrown
        UploadApi& api;
        explicit Transfer(UploadApi& a) : api(a) { api.transfer_begin(); }
        ~Transfer() {
            api.progress_idle();
            api.transfer_end();
            api.linking_ = false;
        }
    } const transfer(*this);
    return fetch_into_inbox(address, wanted);
}

ApiReply UploadApi::fetch_into_inbox(std::string_view address,
                                     const std::function<bool()>& wanted) {
    constexpr const char* kNotASong =
        "That link is not to a song file (MIDI, MusicXML, MuseScore or ABC)";
    const std::string pasted = kept_address(address);
    const std::string expected = link_file_name(pasted);
    progress_begin(expected.empty() ? std::string_view("a song") : std::string_view(expected), 0);
    const auto failed = [this](int status, std::string_view message) {
        progress_end(false);
        return error_reply(status, message);
    };
    if (pasted.size() > kMaxLinkBytes) {
        return failed(400, "That link is too long");
    }
    const std::optional<FileKind> kind = kind_of_name(expected);
    if (kind && *kind != FileKind::Song) {
        return failed(415, kNotASong);
    }
    const UploadMs end = now() + std::chrono::milliseconds(kFetchTotalLimit).count();
    bool late = false;
    const auto go_on = [&] {
        late = now() >= end;
        return !late && wanted();
    };
    const FetchResult fetched = options_.links->fetch_link(
        pasted, kMaxFetchedBytes, [&](std::uint64_t received, std::uint64_t total) {
            progress_set(received, total);
            return go_on();
        });
    // Asked again: a request cut or a time run out after the last bytes saves nothing either.
    if (!go_on()) {
        return failed(400, late ? "The site took too long" : "Cancelled");
    }
    if (!fetched.ok) {
        return failed(400, fetched.reason);
    }
    const std::string name = link_song_name(fetched.final_url, pasted);
    if (name.empty()) {
        return failed(415, kNotASong);
    }
    ServiceError error;
    const std::unique_ptr<UploadSink> sink = service_.begin_upload(name, &error);
    if (sink == nullptr) {
        return failed(error.status, error.message);
    }
    if (!sink->write(fetched.body.data(), fetched.body.size()) || !sink->finish()) {
        return failed(sink->error().status, sink->error().message);
    }
    progress_end(true);
    if (options_.linked) {
        options_.linked(sink->saved_as(), pasted);
    }
    return uploaded(name, sink->saved_as());
}

std::unique_ptr<UploadSink> UploadApi::begin_upload(std::string_view name, ServiceError* error) {
    return service_.begin_upload(name, error);
}

void UploadApi::transfer_begin() {
    const std::lock_guard<std::mutex> lock(mutex_);
    life_.transfer_begin(now());
}

void UploadApi::transfer_end() {
    const std::lock_guard<std::mutex> lock(mutex_);
    life_.transfer_end(now());
}

void UploadApi::touch() {
    const std::lock_guard<std::mutex> lock(mutex_);
    life_.touch(now());
}

void UploadApi::progress_begin(std::string_view name, std::uint64_t total) {
    const std::lock_guard<std::mutex> lock(mutex_);
    progress_.active = true;
    progress_.name = std::string(name);
    progress_.received = 0;
    progress_.total = total;
}

void UploadApi::progress_add(std::size_t bytes) {
    const std::lock_guard<std::mutex> lock(mutex_);
    progress_.received += bytes;
}

void UploadApi::progress_set(std::uint64_t received, std::uint64_t total) {
    const std::lock_guard<std::mutex> lock(mutex_);
    progress_.received = received;
    progress_.total = total;
}

void UploadApi::progress_end(bool stored) {
    const std::lock_guard<std::mutex> lock(mutex_);
    progress_.active = false;
    ++(stored ? progress_.completed : progress_.failed);
}

void UploadApi::progress_idle() {
    const std::lock_guard<std::mutex> lock(mutex_);
    progress_.active = false;
}

UploadProgress UploadApi::progress() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return progress_;
}

ApiReply UploadApi::uploaded(const std::string& name, const std::string& saved_as,
                             std::size_t ignored) {
    ApiReply r;
    r.body = "{\"ok\":true,\"name\":" + json_string(name) +
             ",\"saved_as\":" + json_string(saved_as) +
             (ignored > 0 ? ",\"ignored\":" + std::to_string(ignored) : std::string()) + "}";
    return r;
}

ApiReply UploadApi::refused(const ServiceError& error) {
    return error_reply(error.status, error.message);
}

} // namespace etude::app
