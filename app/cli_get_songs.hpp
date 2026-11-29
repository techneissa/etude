// SPDX-License-Identifier: GPL-3.0-or-later
// The developer mode that tries the free song catalogues over the real network, with no window.
#pragma once

namespace etude::app {

// --get-songs-check [--files N]: fetches each enabled catalogue's listing and prints what came.
// With `files` above 0 it then fetches that many songs spread over each listing, into memory only,
// and loads each as the library does: a line for each failure with its stage, and a count for each
// catalogue. It writes no file. The process exit code: 1 when anything failed.
int run_get_songs_check(int files);

} // namespace etude::app
