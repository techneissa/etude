<div align="center">

<img src="docs-public/icon.png" width="160" alt="Etude icon">

<h1>Etude</h1>

**A piano practice station: a Raspberry Pi 5, a touch screen and your keyboard, with notes falling to the keys.**

Free and open source. Made for touch first, on a screen of 13 inches or more (15 inches is ideal).

![platform](https://img.shields.io/badge/platform-Raspberry%20Pi%205%20%2B%20touch%20screen-informational)
![C++](https://img.shields.io/badge/C%2B%2B-20-blue)
![license](https://img.shields.io/badge/license-GPL--3.0-green)
[![CI](https://img.shields.io/github/actions/workflow/status/techneissa/etude/ci.yml?branch=main&label=CI)](https://github.com/techneissa/etude/actions/workflows/ci.yml)
[![release](https://img.shields.io/github/v/release/techneissa/etude)](https://github.com/techneissa/etude/releases)
[![stars](https://img.shields.io/github/stars/techneissa/etude)](https://github.com/techneissa/etude/stargazers)

<a href="https://buymeacoffee.com/techneissa"><img src="https://cdn.buymeacoffee.com/buttons/v2/default-yellow.png" alt="Buy Me a Coffee" height="40"></a>
<a href="https://ko-fi.com/P3E528MZS0"><img src="https://ko-fi.com/img/githubbutton_sm.svg" alt="Support me on Ko-fi" height="40"></a>

</div>

---

<p align="center"><img src="docs-public/screenshots/dual.png" alt="Sheet music above falling notes and the keyboard" width="900"></p>

## Features

<table>
<tr>
<td width="50%" valign="top">
<img src="docs-public/icons/play.svg" width="20" height="20" align="top">&nbsp;<b>Play</b><br>
Notes fall to the keys. Flow grades you, Wait waits.<br>
<img src="docs-public/screenshots/play.png" alt="A song playing with the toolbar shown, a grade on each note hit and the keys lit">
</td>
<td width="50%" valign="top">
<img src="docs-public/icons/monitor.svg" width="20" height="20" align="top">&nbsp;<b>Three views</b><br>
Falling notes, sheet music, or both.<br>
<a href="docs-public/screenshots/falling.png"><img src="docs-public/screenshots/falling.png" alt="Falling notes only" width="32%"></a> <a href="docs-public/screenshots/dual.png"><img src="docs-public/screenshots/dual.png" alt="Sheet music above falling notes" width="32%"></a> <a href="docs-public/screenshots/sheet.png"><img src="docs-public/screenshots/sheet.png" alt="Sheet music only, with a moving cursor" width="32%"></a>
</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src="docs-public/icons/library.svg" width="20" height="20" align="top">&nbsp;<b>Song library</b><br>
Search, sort and group your songs, or get free ones.<br>
<img src="docs-public/screenshots/library.png" alt="The song library as a grid of song cards with search and filters">
</td>
<td width="50%" valign="top">
<img src="docs-public/icons/target.svg" width="20" height="20" align="top">&nbsp;<b>Practice</b><br>
Loops, sections, practice lists, speed and one hand.<br>
<img src="docs-public/screenshots/practice.png" alt="The section band under the toolbar, with one section looping while the notes fall">
</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src="docs-public/icons/graduation-cap.svg" width="20" height="20" align="top">&nbsp;<b>Learn</b><br>
Scales, chords, ear training and melodies.<br>
<a href="docs-public/screenshots/learn.png"><img src="docs-public/screenshots/learn.png" alt="The Learn screen: Scales, Chords, Ear and Melodies" width="49%"></a> <a href="docs-public/screenshots/learn-scales.png"><img src="docs-public/screenshots/learn-scales.png" alt="The scale trainer showing C major with fingering" width="49%"></a>
</td>
<td width="50%" valign="top">
<img src="docs-public/icons/user.svg" width="20" height="20" align="top">&nbsp;<b>Profiles</b><br>
A profile for each player, with its own streak.<br>
<img src="docs-public/screenshots/profiles.png" alt="The profile switcher with four players and their streaks">
</td>
</tr>
<tr>
<td width="50%" valign="top">
<img src="docs-public/icons/trophy.svg" width="20" height="20" align="top">&nbsp;<b>Achievements</b><br>
Medals, streaks and progress charts.<br>
<a href="docs-public/screenshots/progress.png"><img src="docs-public/screenshots/progress.png" alt="A practice calendar, an accuracy chart and the best score of each song" width="49%"></a> <a href="docs-public/screenshots/medals.jpg"><img src="docs-public/screenshots/medals.jpg" alt="Medals from wood to obsidian, with those closest to the next tier" width="49%"></a>
</td>
<td width="50%" valign="top">
<img src="docs-public/icons/palette.svg" width="20" height="20" align="top">&nbsp;<b>Effects</b><br>
Note styles, colours and hit effects.<br>
<img src="docs-public/screenshots/settings.png" alt="The Effects settings page with a live preview, colour palettes and a colour for each note">
</td>
</tr>
</table>

Also: play with a USB MIDI keyboard, the on-screen keys or a microphone (experimental). Open MIDI, MusicXML, MuseScore and ABC songs, and add them from a USB stick, a network folder or a phone. Everything works by touch, so the Pi needs no mouse or computer keyboard. Update from the app, with rollback.

## What you need

| Part | What to get |
| --- | --- |
| Computer | Raspberry Pi 5 (4 GB or 8 GB) with the official active cooler and the official 27 W USB-C power supply |
| Screen | A touch monitor of 13 to 18.5 inches with HDMI and USB touch (one that shows up as a standard touch screen) |
| Storage | A 32 GB or larger A2 microSD card, or an NVMe drive |
| Keyboard | Any USB MIDI keyboard. The reference is the Yamaha PSR-E383 (61 keys). No keyboard? Play the on-screen keys. |

Power each monitor from its own supply, not from the Pi's USB ports.

## Install on a Raspberry Pi

1. Flash **Raspberry Pi OS Lite (64-bit)** with Raspberry Pi Imager. Set a user, Wi-Fi and SSH in its settings.
2. Plug in the touch monitor (HDMI and its USB touch cable) and the keyboard, boot, and log in.
3. Get the code and set it up:

   ```
   sudo apt-get install -y git
   git clone https://github.com/techneissa/etude.git && cd etude
   sudo deploy/pi/setup.sh --dry-run            # read the plan first
   sudo deploy/pi/setup.sh --enable kmsdrm      # build, install, start Etude at boot
   ```

   It installs the packages, builds in Release (the first build takes a while), installs the app to `/opt/etude` and starts it on the screen at every boot. The first build also downloads the piano samples (148 MB).
   Add `--share` to also share a song folder on your home network, for adding songs from a computer.
4. Reboot. Etude opens full screen; everything from here is by touch.

Hardware testing on the Pi is still going on. [deploy/pi/CHECKLIST.md](deploy/pi/CHECKLIST.md) lists the checks; if a step fails, please open an issue with its output.

## Using it

Add songs from the library: Get songs (free catalogues), a USB stick, a network folder, or your phone over Wi-Fi. They are kept in the `Songs` folder of the settings folder (on the Pi, Etude runs as its own `etude` user: `/home/etude/.local/share/io.github.techneissa.etude`).

- **Top row:** the song library, Learn, the profile switcher and the settings (gear).
- **Bar:** tap the handle at the top for play, skip, hands, tempo, Flow or Wait and the song's sections.
- **Sheet music:** the button beside the score switches between falling notes, sheet and both.
- **(i) buttons:** each setting explains itself.

<details>
<summary>With a computer keyboard (for development)</summary>

| Key | Action |
| --- | --- |
| `A S D F G H J K L ; '` | White keys from middle C (`W E T Y U O P`: black keys) |
| `Z` / `X` | Octave down / up |
| `Space` | Play / pause |
| `←` / `→` | Skip back / forward |
| `↑` / `↓` | Speed +5% / −5% |
| `[` `]` `\` | Loop start, loop end, clear loop |
| `1` `2` `3` | Right hand, left hand, both |
| `Q` | Flow / Wait mode |
| `Page Down` / `Page Up` | Next / previous song |
| `Esc` | Close the settings, then quit |

</details>

`etude --help` lists the other options.

## Build on Linux or macOS

The Pi is the target. Etude also builds on a Linux or macOS computer, for development and for trying it without a Pi; there it runs in a window, with a mouse or a trackpad standing in for touch.

You need a C++20 compiler, CMake 3.25 or newer, [Ninja](https://ninja-build.org) and [just](https://github.com/casey/just).

1. Install the tools.
   - **Linux (Debian, Ubuntu):** `sudo apt install build-essential cmake ninja-build pkg-config libasound2-dev libudev-dev libdrm-dev libgbm-dev libegl-dev libgles-dev libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxss-dev libxtst-dev libwayland-dev libxkbcommon-dev wayland-protocols libdecor-0-dev libcurl4-openssl-dev`
   - **macOS:** `xcode-select --install`, then `brew install cmake ninja just`.
2. Build and run:

   ```
   just build    # configure and build everything
   just run      # build and start the app
   ```

The first configure downloads the dependencies and the piano samples (148 MB, cached once per user). For a silent piano without the samples, configure with `-DETUDE_PIANO_FROM_SOURCE=OFF`. On macOS the settings folder is `~/Library/Application Support/io.github.techneissa.etude`; open a song directly with `etude --song FILE`.

## Roadmap

Next, for v1:

- [ ] Hardware tests on a Raspberry Pi 5 with a touch screen.
- [ ] Tests with real keyboards.

After that:

- [ ] Reliable microphone detection for chords and low notes.
- [ ] A second screen.
- [ ] Edit notes and record your own songs.
- [ ] Import from PDF, images and audio.
- [ ] Follow mode: the tempo eases down when you fall behind.
- [ ] Better touch handling, real-time priority and a fuller piano sound.
- [ ] Online friends and shared streaks.

## Contributing

- Open an issue before a large change; a small fix can go straight to a pull request.
- Build with `just build` and run `just test`.
- Format with `just format` before you push.
- The code rules are in [CONTRIBUTING.md](CONTRIBUTING.md).

## Licence and credits

Etude is free software under the GPL-3.0-or-later; see [LICENSE](LICENSE). The libraries, fonts, icons, music and sound it uses are listed in [CREDITS.md](CREDITS.md).
