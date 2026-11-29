#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# A memory soak, run by hand: drives a headless etude through long scripted sessions and records
# resident memory after every loop of each one. A line that keeps rising after the first loops is
# growth; one that levels off is a cache filling. Not part of any check.
#
#   scripts/soak.sh [--bin PATH] [--out DIR] [--loops N] [--shots] [SCENARIO...]
#
# Scenarios (default: all of them): play, mic, learn, getsongs, library, settings, sections, and
# session, which runs every one of those in one process.
#
#   --bin PATH   the app (default build/app/etude; on a Pi /opt/etude/current/bin/etude)
#   --out DIR    where the logs and tables go (default a new temporary folder)
#   --loops N    loops of each scenario (default 6)
#   --shots      also save a screenshot after each step of the first loop, to check that every
#                tap still lands where it should (the taps are positions in a 1366x768 window)
#
# SOAK_WRAP is put before the app (for example "heaptrack -o FILE"); the memory columns then read
# the app, found as that command's child.
#
# Out: DIR/summary.tsv (a row per scenario), DIR/loops/NAME-N.png (the screen after each loop),
# DIR/NAME.loops.tsv (resident memory after each loop),
# DIR/NAME.rss.tsv (a sample every half second) and DIR/NAME.log (what the app printed, which is
# where a sanitizer's report lands). Exit 1 if a scenario's app failed or did not finish.
#
# The app runs with its own temporary settings folder, a dummy audio device, SDL's software
# renderer and no network (Get songs reads scripts/test-data/catalogue). A scripted run is a developer run: settings are not
# saved and the practice history lives in memory, so those two disk paths are not exercised, and
# the history in memory grows with every run it records.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
bin="$root/build/app/etude"
out=""
loops=6
shots=0
scenarios=()
while [ $# -gt 0 ]; do
    case "$1" in
        --bin) bin=$2; shift 2 ;;
        --out) out=$2; shift 2 ;;
        --loops) loops=$2; shift 2 ;;
        --shots) shots=1; shift ;;
        -*) echo "soak: unknown option $1" >&2; exit 2 ;;
        *) scenarios+=("$1"); shift ;;
    esac
done
[ ${#scenarios[@]} -gt 0 ] || scenarios=(play mic learn getsongs library settings sections session)
[ -x "$bin" ] || { echo "soak: no app at $bin" >&2; exit 2; }
case "$loops" in '' | *[!0-9]* | 0) echo "soak: --loops wants a number of at least 1" >&2; exit 2 ;; esac
[ -n "$out" ] || out=$(mktemp -d)
mkdir -p "$out/loops"
out=$(cd "$out" && pwd)

export SDL_AUDIO_DRIVER=dummy
# SDL's software renderer: textures are in the app's own memory, and no graphics driver's
# allocations are mixed in, so runs on different machines compare.
export SDL_RENDER_DRIVER=${SDL_RENDER_DRIVER:-software}
export SDL_FRAMEBUFFER_ACCELERATION=${SDL_FRAMEBUFFER_ACCELERATION:-0}
# Only for an AddressSanitizer build. The app replaces a few forms of operator new and delete,
# which that check reads as mismatched pairs.
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=1:alloc_dealloc_mismatch=0}
export LSAN_OPTIONS=${LSAN_OPTIONS:-suppressions=$root/scripts/soak-lsan.supp:print_suppressions=1}
if [ "$(uname -s)" = Linux ] && [ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then
    export SDL_VIDEO_DRIVER=${SDL_VIDEO_DRIVER:-offscreen}
fi

work=$(mktemp -d)
app_pid=""
cleanup() {
    [ -z "$app_pid" ] || kill "$app_pid" 2>/dev/null || true
    rm -rf "$work"
}
trap cleanup EXIT

# ---- the script of a run: each step is an option for the app, at a frame ----
# The app runs 60 frames a second of both its own clock (--fake-clock-hz) and the wall's.
args=()
f=0        # the frame the next step happens on
step_no=0  # screenshots of the first loop are numbered
loop_no=0
scenario=""

wait_() { f=$((f + $1)); }
tap() { args+=(--tap "$f:$1"); wait_ "${2:-30}"; }          # X,Y [FRAMES after]
touch_() { args+=(--touch "$f:$1"); wait_ "${2:-20}"; }     # a finger
drag() { args+=(--fdrag "$f:$1:$2"); wait_ "${3:-40}"; }    # X,Y X2,Y2
key() { args+=(--key "$f:$1"); wait_ "${2:-12}"; }          # NAME [FRAMES after]
hold() { args+=(--key "$f:$1:$2"); }                        # NAME FRAMES, no wait (chords)
type_() { args+=(--type "$f:$1"); wait_ "${2:-40}"; }
restart() { key Home 20; key Space 30; } # back to the start, paused (Home plays)
search() { # TEXT: into the library's search field, over whatever it held
    tap 600,84 30
    tap 1154,84 30 # the field's clear cross
    tap 600,84 30
    type_ "$1" "${2:-90}"
}
note() { # NAME: a screenshot here in the first loop, with --shots
    if [ "$shots" = 1 ] && [ "$loop_no" = 1 ]; then
        step_no=$((step_no + 1))
        args+=(--shot "$f:$out/shots/$scenario/$(printf '%03d' "$step_no")-$1.png")
        wait_ 4
    fi
}

# Positions in a 1366x768 window on a 344x194 mm panel, the bar pinned.
LIBRARY=30,30 LEARN=90,30 PROFILE=180,30 GEAR=1336,30

# ---- the parts of a session: each starts and ends on the song screen, paused ----

# Songs in Flow and Wait with the stand-in player, typed keys and chords, screen keys, the song
# keys, the results card, "How it went", the replay, and many song switches.
part_play() {
    local i k
    # Switches: ten songs on and ten back, so the loop ends on the song it started on.
    for i in 1 2 3 4 5 6 7 8 9 10; do key PageDown 45; done
    note switched
    for i in 1 2 3 4 5 6 7 8 9 10; do key PageUp 45; done
    wait_ 60
    # Typed keys and chords, then fingers on the on-screen keys (one, then two at once).
    for k in A S D F G H J K L W E T Y U; do key "$k" 8; done
    for i in 1 2 3 4; do
        hold A 20; hold D 20; hold G 20; wait_ 30
        hold S 20; hold F 20; hold H 20; wait_ 30
    done
    for i in 620 650 680 710 740 770; do touch_ "$i,720" 14; done
    for i in 1 2 3; do
        args+=(--pinch "$f:560,720:760,720:600,720:800,720:20")
        wait_ 60
    done
    note keys
    # The song keys, each undone.
    key Up; key Up; key Down; key Down
    key M; key M; key M
    key 1; key 2; key 3
    key B; key B
    key "["; key Right 30; key "]"; key "\\"; restart
    # A run in Flow to its results card, its "How it went" page and the replay of it.
    key Space 520
    note card
    tap 1008,275 90 # How it went
    note how-it-went
    tap 196,494 90 # Watch replay
    key Space 150
    note replay
    key Escape 60 # back from the replay
    tap 1218,340 60 # done with the page
    tap 1018,505 60 # Done on the card
    restart
    key Space 520
    key Space 520 # the card's Replay, a second run
    tap 1018,505 60
    restart
    # A run in Wait.
    key Q; key Space 600
    note wait-run
    tap 1018,505 60
    key Q; restart
}

# The microphone path hears the WAV the whole run; Wait mode follows it.
part_mic() {
    local i
    for i in 1 2; do
        key Q 20
        key Space 600
        note mic-wait
        tap 1018,505 60 # Done on the results card
        key Q 20
        restart
    done
}

# Scales, chords, ear and melodies.
part_learn() {
    local k
    tap "$LEARN" 60
    note learn-gallery
    tap 338,243 60 # Scales
    tap 525,155    # Natural minor
    tap 208,278    # the key ring: G
    tap 374,155    # Major
    tap 811,719 240 # Listen
    note scales
    tap 975,719 150 # Practice
    for k in A S D F G H J K; do key "$k" 25; done
    wait_ 600
    note scale-drill
    tap 980,492 90 # back to the card
    tap 1128,92 60 # Chords
    tap 531,155    # Minor
    tap 826,719    # next inversion
    tap 953,719 200 # Listen
    tap 1100,719 150 # Practice
    for k in 1 2 3; do hold A 20; hold D 20; hold G 20; wait_ 60; done
    wait_ 600
    note chord-drill
    tap 980,492 90 # back to the card
    tap 1215,92 90 # Ear
    note ear
    for k in 1 2 3 4; do
        tap 173,562 90 # play the question
        tap 380,424 40 # answer keys
        tap 545,424 40
        tap 711,424 40
        tap 759,577 40 # Hint
        tap 926,577 60 # Next
    done
    tap 701,298 90 # Interval up
    tap 173,562 90
    tap 628,424 60
    tap 457,298 60 # back to Note
    note ear-answered
    tap 1307,92 90 # Melodies
    note melodies
    tap 198,304 240 # the first tune
    for k in D S A S D D D; do key "$k" 20; done
    note melody
    wait_ 900 # to the end of the piece
    note melody-end
    tap 1018,505 60
}

# Get songs from the local catalogue folder: search, a card's preview, download and cancel.
part_getsongs() {
    tap "$LIBRARY" 60
    search elise 150
    note get-search-elise
    tap 600,314 90 # the catalogue's row: its preview
    note get-preview-fetching
    wait_ 240
    note get-preview
    tap 1128,662 120 # hear it
    tap 1128,662 30
    tap 1196,162 60 # close
    search prelude 150
    note get-search-prelude
    tap 1316,584 20 # download
    note get-downloading
    tap 1316,584 60 # cancel
    note get-cancelled
    tap 600,450 300 # another row's preview
    note get-preview-2
    tap 1196,162 60
    tap 1154,84 30 # clear the search
    tap "$LIBRARY" 60 # close the library
    note get-closed
}

# The library: scroll, the three views, sort, search, a song's details and preview, a song opened.
part_library() {
    local i
    tap "$LIBRARY" 90
    note library
    for i in 1 2 3; do drag 683,600 683,200; done
    for i in 1 2 3; do drag 683,200 683,600; done
    tap 1324,84 40 # the view popover
    note view-popover
    key Escape 30
    tap 66,148 40 # sort
    note sort
    key Escape 30
    search lantern
    note search
    tap 150,196 90 # a song's details (its title, above the version chips)
    note details
    key Escape 60
    search hillside
    tap 246,336 150 # the card's play button: another song opens
    note opened
    key Space 120
    key Space 60
    tap "$LIBRARY" 90
    search "edge pickup"
    tap 246,336 150 # back to the short song
    note reopened
    restart
}

# Every settings page, values changed and changed back, the sheet view, profiles and progress.
part_settings() {
    local i
    tap "$GEAR" 60
    tap 231,104 40 # Notes
    for i in 347 403 519 577 636 694 752 460; do tap "$i,322" 20; done
    tap 875,194; tap 1076,194; tap 977,194
    note notes
    tap 231,161 40 # Effects
    tap 580,336; tap 755,336; tap 930,336; tap 405,336
    tap 566,424; tap 355,424
    tap 1130,100 40; tap 1038,100 40
    note effects
    tap 231,218 40 # View
    tap 573,158 150 # Show: Sheet
    tap 1055,158; tap 975,158 # the bar style
    tap 708,214; tap 708,214 # chord name off and on
    note view
    key Escape 90 # the sheet view, engraved
    note sheet
    for i in 1 2 3 4 5; do key PageDown 90; done
    for i in 1 2 3 4 5; do key PageUp 90; done
    key Space 300
    key Space 20
    restart
    tap "$GEAR" 60
    tap 231,218 40
    tap 647,158 150 # Both
    key Escape 90
    note both
    for i in 1 2 3; do key PageDown 90; done
    for i in 1 2 3; do key PageUp 90; done
    tap "$GEAR" 60
    tap 231,218 40
    tap 497,158 60 # Falling
    tap 231,274 40 # Practice
    tap 392,181; tap 509,181
    tap 662,350; tap 581,350
    tap 956,272; tap 837,272
    tap 956,442; tap 837,442
    note practice
    tap 231,331 60 # Input
    note input
    tap 231,388 40 # Configs
    tap 461,336 40 # save the current look
    tap 463,202 40 # apply it
    note configs
    tap 231,444 60 # Add songs
    note add-songs
    tap 231,501 60 # About
    note about
    key Escape 60
    tap "$PROFILE" 40
    tap 314,213 90 # another profile
    note profile-2
    tap "$PROFILE" 40
    tap 195,213 90 # back to the first
    tap "$PROFILE" 40
    tap 407,325 90 # Progress and household
    note progress
    tap 1189,96 60; tap 1298,96 60; tap 1078,96 60
    tap 37,96 60   # back
    tap "$LIBRARY" 60 # close what the back button leaves open
    note settings-closed
}

# The section editor and the band's practice list: cut, undo, join, delete, add all, clear.
part_sections() {
    local x
    tap 1106,87 40 # cut at the playhead
    key Right 20; key Right 20
    tap 1106,87 40
    tap 1163,87 40 # the practice list
    note list
    tap 1163,87 40
    tap 1333,87 90 # the editor
    note editor
    for x in 300 600 900; do
        tap "$x,338" 30
        tap 56,717 40 # Split
    done
    note editor-split
    for _ in 1 2 3; do tap 1198,103 30; done # Undo
    tap 450,338 30
    tap 1216,717 40 # Join
    tap 1198,103 30
    tap 450,338 30
    tap 1308,717 40 # Delete
    tap 1198,103 30
    for _ in 1 2 3 4 5; do tap 1198,103 20; done
    note editor-undone
    tap 1318,103 60 # close
    restart
    note sections-closed
}

parts_of() {
    case "$1" in
        session) echo "play mic learn getsongs library settings sections" ;;
        play | mic | learn | getsongs | library | settings | sections) echo "$1" ;;
        *) echo "soak: no scenario $1" >&2; exit 2 ;;
    esac
}

# A WAV of a C major scale played slowly on a plain additive tone.
make_wav() { # FILE SECONDS
    python3 -I - "$1" "$2" <<'EOF'
import math, struct, sys, wave
path, seconds = sys.argv[1], int(sys.argv[2])
rate = 48000
phrase = bytearray()
for midi in (60, 62, 64, 65, 67, 69, 71, 72):
    hz = 440.0 * 2.0 ** ((midi - 69) / 12.0)
    for i in range(int(rate * 0.6)):
        t = i / rate
        env = min(1.0, t * 200.0) * math.exp(-3.0 * t) if t < 0.45 else 0.0
        v = sum(a * math.sin(2 * math.pi * hz * h * t) for h, a in ((1, 0.6), (2, 0.25), (3, 0.1)))
        phrase += struct.pack("<h", int(20000 * env * v))
with wave.open(path, "wb") as w:
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(rate)
    for _ in range(seconds * rate * 2 // len(phrase) + 1):
        w.writeframes(bytes(phrase))
EOF
}

# VmRSS and VmHWM of a process, in KB ("0 0" once it is gone). macOS has no peak: it is left 0.
memory_of() {
    if [ -r "/proc/$1/status" ]; then
        awk '/^VmRSS:/ { r = $2 } /^VmHWM:/ { h = $2 } END { print r + 0, h + 0 }' "/proc/$1/status" 2>/dev/null || echo "0 0"
    else
        local r
        r=$(ps -o rss= -p "$1" 2>/dev/null || true)
        echo "$((r + 0)) 0"
    fi
}

printf 'scenario\tloops_done\tstart_kb\tpeak_kb\tend_kb\tgrowth_kb_per_loop_after_2\texit\n' > "$out/summary.tsv"
failed=0
for scenario in "${scenarios[@]}"; do
    parts=$(parts_of "$scenario")
    dir="$work/$scenario"
    mkdir -p "$dir/Songs"
    cp "$root"/tests/data/*.mid "$root"/tests/data/*.musicxml "$root"/tests/data/*.mxl \
        "$root"/tests/data/*.mscz "$root"/tests/data/*.mscx "$root"/tests/data/*.abc "$dir/Songs/"
    printf '[app]\nbar_style = strip\nbar_pinned = true\nget_songs_online = true\n' > "$dir/settings.conf"
    [ "$shots" = 0 ] || mkdir -p "$out/shots/$scenario"

    args=() f=120 step_no=0
    markers=()
    for loop_no in $(seq 1 "$loops"); do
        for part in $parts; do "part_$part"; done
        wait_ 60
        markers+=("$out/loops/$scenario-$loop_no.png")
        args+=(--shot "$f:$out/loops/$scenario-$loop_no.png")
        wait_ 30
    done
    args+=(--quit-frame "$f")

    extra=(--robot --profiles-demo --ear-seed 5 --catalogue-sites "$root/scripts/test-data/catalogue"
        --catalogue-speed 400)
    # The app holds the whole recording in memory (about 0.2 MB a second), so only the mic
    # scenario gets one as long as its run; in the session the microphone hears the first minute.
    case "$scenario" in
        mic) wav_s=$((f / 60 + 30)) ;;
        session) wav_s=60 ;;
        *) wav_s=0 ;;
    esac
    if [ "$wav_s" -gt 0 ]; then
        make_wav "$work/$scenario.wav" "$wav_s"
        extra+=(--mic-wav "$work/$scenario.wav" --input both)
    fi

    log="$out/$scenario.log"
    printf 'seconds\trss_kb\thwm_kb\n' > "$out/$scenario.rss.tsv"
    printf 'loop\tseconds\trss_kb\n' > "$out/$scenario.loops.tsv"
    echo "soak: $scenario, $loops loops, about $((f / 60)) s"
    # shellcheck disable=SC2086
    ${SOAK_WRAP:-} "$bin" --headless --settings-dir "$dir" --window 1366x768 --panel-mm 344x194 \
        --fake-clock-hz 60 --song "$dir/Songs/edge-pickup.mid" "${extra[@]}" "${args[@]}" \
        > "$log" 2>&1 &
    app_pid=$!

    began=$(date +%s)
    next=0 peak=0 start=0 last=0
    while kill -0 "$app_pid" 2>/dev/null; do
        pid=$app_pid
        if [ -n "${SOAK_WRAP:-}" ]; then
            # The wrapper may be a shell script: the app is the descendant running $bin.
            pid=$(pgrep -f -- "--settings-dir $dir " | while read -r p; do
                [ "$(readlink "/proc/$p/exe" 2>/dev/null)" = "$(readlink -f "$bin")" ] && echo "$p"
            done | head -1) || true
            [ -n "$pid" ] || pid=$app_pid
        fi
        read -r rss hwm <<< "$(memory_of "$pid")"
        now=$(($(date +%s) - began))
        if [ "$rss" -gt 0 ]; then
            printf '%s\t%s\t%s\n' "$now" "$rss" "$hwm" >> "$out/$scenario.rss.tsv"
            [ "$rss" -le "$peak" ] || peak=$rss
            [ "$hwm" -le "$peak" ] || peak=$hwm
            [ "$start" -gt 0 ] || [ "$now" -lt 2 ] || start=$rss
            if [ "$next" -lt "$loops" ] && [ -e "${markers[$next]}" ]; then
                next=$((next + 1))
                last=$rss
                printf '%s\t%s\t%s\n' "$next" "$now" "$rss" >> "$out/$scenario.loops.tsv"
                echo "soak: $scenario loop $next/$loops: $((rss / 1024)) MB"
            fi
        fi
        sleep 0.5
    done
    status=0
    wait "$app_pid" || status=$?
    app_pid=""
    # A least-squares slope over the loops after the second, when the caches have filled.
    growth=$(awk 'NR > 1 && $1 > 2 { n++; x += $1; y += $3; xx += $1 * $1; xy += $1 * $3 }
        END { if (n > 1) printf "%.0f", (n * xy - x * y) / (n * xx - x * x); else print "-" }' \
        "$out/$scenario.loops.tsv")
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$scenario" "$next" "$start" "$peak" "$last" "$growth" "$status" \
        >> "$out/summary.tsv"
    if [ "$status" -ne 0 ] || [ "$next" -lt "$loops" ]; then
        echo "soak: $scenario failed (exit $status after $next of $loops loops); see $log" >&2
        failed=1
    fi
done
cat "$out/summary.tsv"
echo "soak: results in $out"
exit "$failed"
