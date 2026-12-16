<div align="center">

<img src="docs-public/icon.png" width="160" alt="Etude icon">

<h1>Etude</h1>

**Piano practice for a Raspberry Pi 5 with a touch screen.**

Plug in your keyboard and play along with falling notes, live sheet music, or both.

Free and open source. Made for touch first; a touch screen of 15 inches or larger is ideal.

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
<img src="docs-public/screenshots/sheet.png" alt="Sheet music only, with a moving cursor">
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
<img src="docs-public/screenshots/learn-scales.png" alt="The scale trainer showing C major with fingering">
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
<img src="docs-public/screenshots/medals.jpg" alt="Medals from wood to obsidian, with those closest to the next tier">
</td>
<td width="50%" valign="top">
<img src="docs-public/icons/palette.svg" width="20" height="20" align="top">&nbsp;<b>Effects</b><br>
Note styles, colours and hit effects.<br>
<img src="docs-public/screenshots/settings.png" alt="The Effects settings page with a live preview, colour palettes and a colour for each note">
</td>
</tr>
</table>

<details>
<summary>More screenshots</summary>

<p><b>Falling notes only</b><br><img src="docs-public/screenshots/falling.png" alt="Falling notes only"></p>
<p><b>Learn</b><br><img src="docs-public/screenshots/learn.png" alt="The Learn screen: Scales, Chords, Ear and Melodies"></p>
<p><b>Progress</b><br><img src="docs-public/screenshots/progress.png" alt="A practice calendar, an accuracy chart and the best score of each song"></p>

</details>

Also: play with a USB MIDI keyboard, the on-screen keys or a microphone (experimental). Open MIDI, MusicXML, MuseScore and ABC songs, and add them from a USB stick, a network folder or a phone. Everything works by touch, so the Pi needs no mouse or computer keyboard. Update from the app, with rollback.

## What you need

| Part | What to get |
| --- | --- |
| Computer | A Raspberry Pi 5 with 2 GB or more, the official active cooler and the official 27 W USB-C power supply. Etude uses about 150 MB of memory in a long practice session. A Pi 4 should work too; it is not tested yet. |
| Screen | Ideally a touch screen of 15 inches or larger; bigger ones work too. A touch screen is recommended; a mouse also works. Controls are sized in real millimetres, so they stay easy to tap on any size. |
| Storage | A 32 GB or larger A2 microSD card, or an NVMe drive |
| Keyboard | Any USB MIDI keyboard. The reference is the Yamaha PSR-E383 (61 keys). No keyboard? Play the on-screen keys, with 49, 61, 76 or 88 keys. |

Power each monitor from its own supply, not from the Pi's USB ports.

## Install on a Raspberry Pi

1. Flash **Raspberry Pi OS Lite (64-bit)** with Raspberry Pi Imager. Set a user, Wi-Fi and SSH in its settings.
2. Plug in the screen (and its touch cable, if it has one) and the keyboard, boot, and log in.
3. Install git:

   ```
   sudo apt-get install -y git
   ```

4. Get the code:

   ```
   git clone https://github.com/techneissa/etude.git
   ```

   ```
   cd etude
   ```

5. Read the setup plan first (it changes nothing):

   ```
   sudo deploy/pi/setup.sh --dry-run
   ```

6. Build, install and start Etude at boot:

   ```
   sudo deploy/pi/setup.sh --enable kmsdrm
   ```

   It installs the packages, builds in Release (the first build takes a while), installs the app to `/opt/etude` and starts it on the screen at every boot. The first build also downloads the piano samples (148 MB).

   Add `--share` to also share a song folder on your home network, for adding songs from a computer.
7. Reboot. Etude opens full screen; everything from here is by touch.

   ```
   sudo reboot
   ```

### Or: Etude on the Raspberry Pi desktop

If you flashed **Raspberry Pi OS with desktop** and want the desktop as well (other apps, screen sharing), use desktop mode in step 6:

```
sudo deploy/pi/setup.sh --enable desktop
```

Run it as the user you log in with, then reboot. The Pi starts to the desktop and logs in by itself, Etude opens full screen, and closing Etude leaves you on the desktop. Etude is in the app menu, and the menu entry **Etude: Open at Start On/Off** turns opening at start on or off. Etude runs as your own user, so its songs are in your home folder (`~/.local/share/io.github.techneissa.etude`), and updates and the network folder use that folder too. Run the same command again after an update of the code: it keeps desktop mode. `--enable kmsdrm` goes back to the kiosk.

On the desktop, Etude turns off the touch screen's mouse emulation in `~/.config/labwc/rc.xml` (the Pi's first-login script turns it on). With it on, every finger is a mouse click: Etude's own keyboard does not open and touch gestures stop working.

Hardware testing on the Pi is still going on. [deploy/pi/CHECKLIST.md](deploy/pi/CHECKLIST.md) lists the checks; if a step fails, please open an issue with its output.

## Using it

Add songs from the library: Get songs (free catalogues), a USB stick, a network folder, or your phone over Wi-Fi. They are kept in the `Songs` folder of the settings folder (on the Pi, Etude runs as its own `etude` user: `/home/etude/.local/share/io.github.techneissa.etude`; in desktop mode it is the same folder in your own home).

- **Top row:** the song library, Learn, the profile switcher and the settings (gear).
- **Bar:** tap the handle at the top for play, skip, hands, tempo, the practice mode (Flow, Wait or Follow) and the song's sections.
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
| `Q` | Flow, Wait or Follow mode |
| `Page Down` / `Page Up` | Next / previous song |
| `Esc` | Close the settings, then quit |

</details>

`etude --help` lists the other options.

## Build on Linux or macOS

The Pi is the target. Etude also builds on a Linux or macOS computer, for development and for trying it without a Pi; there it runs in a window, with a mouse or a trackpad standing in for touch.

You need a C++20 compiler, CMake 3.25 or newer, [Ninja](https://ninja-build.org) and [just](https://github.com/casey/just).

1. Install the tools.
   - **Linux (Debian, Ubuntu):**

     ```
     sudo apt install build-essential cmake ninja-build pkg-config libasound2-dev libudev-dev libdrm-dev libgbm-dev libegl-dev libgles-dev libx11-dev libxext-dev libxcursor-dev libxi-dev libxfixes-dev libxrandr-dev libxss-dev libxtst-dev libwayland-dev libxkbcommon-dev wayland-protocols libdecor-0-dev libcurl4-openssl-dev
     ```

     Optional: `sudo apt install mold` makes rebuilding after an edit to one `.cpp` file much faster.

   - **macOS:**

     ```
     xcode-select --install
     ```

     ```
     brew install cmake ninja just
     ```

2. Build everything:

   ```
   just build
   ```

3. Build and start the app:

   ```
   just run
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
