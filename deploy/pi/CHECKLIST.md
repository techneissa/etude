# Pi hardware checklist

Nothing here has run on a Pi; **(untested)** marks guesses. **If a check fails, save its whole output
and note it** in the issue. Work at the Pi's console (tty1), not over SSH: KMSDRM needs it free. SSH is
fine for reading output. `display-spike` ends with `== Summary ==`, then `RESULT: PASS` or `FAIL`.

## Main checks

- [ ] **1. Power and cooling:** fit the official 27 W USB-C supply (5 V, 5 A) and the Active Cooler or a
  case with a fan; note what you used. Other supplies cap all USB at 600 mA, under 4.63 V logs
  under-voltage, the CPU slows from 80 °C, CPU and GPU throttle at 85 °C (a stress test with no cooler
  got there in about 200 s).
- [ ] **2. Flash and set up:** follow [Install on a Raspberry Pi](../../README.md#install-on-a-raspberry-pi),
  also setting a hostname, with HDMI 1 plus USB touch and no second monitor. Run these instead of its
  commands: there is no `--enable` yet, so nothing starts at boot while testing.
  ```
  sudo apt-get install -y git
  git clone https://github.com/techneissa/etude.git && cd etude
  sudo deploy/pi/setup.sh --dry-run     # read the plan first
  sudo deploy/pi/setup.sh
  ```
  Log out and in (new `video`, `render`, `input` groups).
  **Expect:** `Etude was not started. Next:`, and the binaries in `/opt/etude/current/bin` (`current`
  points into `/opt/etude/versions/`).
- [ ] **3. What SDL sees**
  ```
  /opt/etude/current/bin/display-spike --list
  ```
  **Expect:** `[PASS] displays`, with the touch monitor listed. Note each display `id` and how the
  UPERFECT panel shows under `touch devices` and `mice`.
- [ ] **4. One screen (KMSDRM):** touch the four corners and drag a finger. Escape quits.
  ```
  SDL_VIDEO_DRIVER=kmsdrm /opt/etude/current/bin/display-spike --seconds 20
  ```
  **Expect:** a red screen with the monitor's name, a white square under your finger, then
  `RESULT: PASS`: every line `PASS` except possibly `dual display` (SKIP) and `touch range` (SKIP until
  all corners are hit), renderer `opengles2`, `fps` about 60.
  **If not:** also save the `[TOUCH]` lines. If it fails to open, **(untested)** retry with
  `SDL_KMSDRM_REQUIRE_DRM_MASTER=0`, only to learn whether DRM master is the problem; it is not a fix.
- [ ] **5. Touch panel ranges:** pick the touch monitor, touch the top-left and bottom-right corners.
  ```
  sudo evtest
  ```
  **Expect:** `ABS_X`/`ABS_Y` (or `ABS_MT_POSITION_X/Y`) `Min`/`Max` lines at the top; note them.
  A max of 65535 on a smaller panel explains a `touch range` FAIL.
- [ ] **6. MIDI:** plug in the PSR-E383 by USB. `just midi-ports` in the repo also works (a Debug build).
  ```
  /opt/etude/current/bin/midi-ports
  ```
  **Expect:** the keyboard listed under inputs (`MIDI inputs`), matches a profile (`profile:` is not `none`), and comes
  back after you unplug, replug and rerun.
- [ ] **7. Power and heat state:** run before and after the benches below.
  ```
  vcgencmd get_throttled      # 0x0: no under-voltage or throttling since boot
  vcgencmd measure_temp
  cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
  ```
  **Expect:** `get_throttled` says `0x0`. Note all three values.
- [ ] **7a. Bench (OpenGL ES):** eight note styles at 1080p, about 200 notes, straight to the screen.
  ```
  SDL_VIDEO_DRIVER=kmsdrm /opt/etude/current/bin/etude --bench-all --window 1920x1080 --seconds 10 > ~/bench-gles.log 2>&1
  ```
  **Expect:** the log starts `bench: 1920x1080` and names `renderer opengles2`; every style's p95 under
  16.7 ms and the effects level `full`. Keep the log.
- [ ] **7b. Heat (about 20 runs, 25 minutes)**
  ```
  for i in $(seq 20); do SDL_VIDEO_DRIVER=kmsdrm /opt/etude/current/bin/etude --bench-all --window 1920x1080 --seconds 10 | grep -E '^(bench|solid|outline|glass|neon|candy|soft|pixel|ink) '; vcgencmd measure_temp; done > ~/bench-heat.log 2>&1
  vcgencmd get_throttled
  ```
  **Expect:** `get_throttled` still `0x0`, temperature under 80 °C, last run's numbers match the first.
  Keep `~/bench-heat.log`.
- [ ] **8. Service at boot (untested):** use `etude-labwc.service` if two screens (below) failed.
  ```
  sudo systemctl start etude.service       # takes over tty1
  journalctl -u etude.service -b           # read it over SSH if the screen is busy
  sudo systemctl stop etude.service
  ```
  Once the app shows up, enable it (`--enable labwc` for labwc) and reboot:
  ```
  sudo deploy/pi/setup.sh --enable kmsdrm
  ```
  **Expect:** the app appears after the reboot without a login.
  Undo later with `sudo systemctl disable etude.service`.
- [ ] **9. Network folder (untested):** `setup.sh` sets this up by default (and installs
  `etude-share.path` so the app can turn it on or make a new password without sudo). Check what
  Samba does with the file:
  ```
  testparm -s                                      # the [etude] share is listed, no warnings
  smbclient -L localhost -U etude                  # the share is there (use your login user in desktop mode)
  ```
  From a home-network computer open `\\etude.local\etude` (Windows) or `smb://etude.local/etude` (Mac,
  Linux) and drop in a song. Try as a guest (no password), and from another subnet or a VPN. Open
  Settings, Add songs, Network folder; tap **New password** and check the new password works; run
  `sudo systemctl stop smbd`, leave the page, open it again, and tap **Turn on**.
  **Expect:** it asks for the share user and password; the song and a "1 new song" toast within a few
  seconds; no answer to guest, other subnet or VPN; "Shared as Etude", then "Not set up", then
  "Setting up..." and back to "Shared as Etude" with no terminal command.
- [ ] **10. USB stick (untested):** plug in one with `.mid` files. Lite has no automounter: install
  `udisks2` and `udiskie`, or mount by hand:
  ```
  sudo mkdir -p /media/etude/NAME && sudo mount /dev/sda1 /media/etude/NAME
  ```
  Open Settings, Add songs, USB stick, then Import all. Also pull the stick during a copy.
  **Expect:** "NAME · N songs" within two seconds; Import all copies them into the Inbox; a pull stops
  the copy with a toast. Note anything left in the Inbox.
- [ ] **11. Memory soak (untested):** from the checkout, with the app stopped. Over an hour, drawn off
  screen, no keyboard needed.
  ```
  scripts/soak.sh --bin /opt/etude/current/bin/etude --out ~/soak
  dmesg | grep -i "killed process"
  ```
  **Expect:** every scenario exits 0, nothing killed, `~/soak/summary.tsv` close to the same script on
  another arm64 Linux machine (`peak_kb`, `growth_kb_per_loop_after_2`). It draws with SDL's software
  renderer, so these are not the numbers with the Pi's GPU.

## Desktop mode

After `sudo deploy/pi/setup.sh --enable desktop` on Raspberry Pi OS with the desktop, and a reboot.

- [ ] **Boot:** the Pi starts to the desktop, logs in, and Etude opens full screen. **Expect:** no
  window frame; the panel is hidden behind it. Close Etude (Alt+F4 on a keyboard): the desktop is there.
- [ ] **Menu:** the app menu has Etude (opens it) and "Etude: Open at Start On/Off". Run the second
  one, reboot: **Expect:** Etude does not open by itself. Run it again, reboot: it does.
- [ ] **Touch:** tap a text field. **Expect:** Etude's own keyboard opens, and the desktop's does not.
  `grep touch ~/.config/labwc/rc.xml` shows `mouseEmulation="no"`.
- [ ] **Crash screen:** `sudo systemctl kill -s SEGV etude-desktop.service`. **Expect:** the crash screen
  opens full screen; Restart opens Etude again.
- [ ] **Update:** About, Check for updates, Install (needs a newer release). **Expect:** Etude closes,
  opens again on the new version, About says so. `systemctl status etude-update.service` and
  `/opt/etude/update/status` say `ok`.

## Optional

- [ ] **Two screens:** add the second monitor (HDMI 2), reboot or replug.
  ```
  SDL_VIDEO_DRIVER=kmsdrm /opt/etude/current/bin/display-spike --list
  SDL_VIDEO_DRIVER=kmsdrm /opt/etude/current/bin/display-spike --displays 2 --seconds 20
  ```
  **Expect:** two windows, two colours with their monitor names, both animating (watch the frame rate),
  `fps` PASS for both, a white square where you touch. Note whether `window=` in the touch lines is the
  touch monitor.
  **If not:** a FAIL on the second `window` line means use labwc.
- [ ] **labwc kiosk (untested):** needed if two screens failed, worth one run for latency anyway. Both
  monitors, from the console:
  ```
  labwc -S "/opt/etude/current/bin/display-spike --displays 2 --seconds 20 > ~/spike-labwc.log 2>&1"
  cat ~/spike-labwc.log
  ```
  **Expect:** not seen yet; the same pass rules as two screens, `touch range` and `window=` too.
  **If not:** with no `-S` in `labwc --help`, use `-s` and stop it with `pkill labwc` over SSH.
- [ ] **`gpu` renderer on KMSDRM (untested):** SDL_gpu on Vulkan starts only if the window asks for
  Vulkan at creation (SDL issue 16511).
  ```
  SDL_VIDEO_DRIVER=kmsdrm SDL_RENDER_DRIVER=gpu /opt/etude/current/bin/etude --bench-all --window 1920x1080 --seconds 10 > ~/bench-gpu-kmsdrm.log 2>&1
  ```
  **Expect:** until the app does that on Linux, "Vulkan can't find any displays".
  **If not:** if it still fails after that change, save the full error with `SDL_LOGGING=*=debug` set.
- [ ] **`gpu` renderer under cage (untested):** needs no app change.
  ```
  sudo apt install cage
  cage -s -- env SDL_VIDEO_DRIVER=wayland SDL_RENDER_DRIVER=gpu /opt/etude/current/bin/etude --bench-all --window 1920x1080 --seconds 10 > ~/bench-gpu-cage.log 2>&1
  ```
  **Expect:** not seen yet; it should run. Keep the log.
- [ ] **120 Hz (untested)**
  ```
  kmsprint -m
  ```
  If 1920x1080 at 120 Hz is listed, add `video=HDMI-A-1:1920x1080@120` to `/boot/firmware/cmdline.txt`,
  reboot, run this, check its first line and quit. Then rerun bench 7a (copy its old log first).
  ```
  SDL_VIDEO_DRIVER=kmsdrm /opt/etude/current/bin/etude --latency-log
  ```
  **Expect:** a first line with `display 120.0 Hz`; bench p95 under 8.3 ms.
- [ ] **Frame pacing:** film the screen at 240 fps (phone slow-motion; 1 frame = 4.17 ms).
  ```
  /opt/etude/current/bin/display-spike --pacing 4 --seconds 30
  ```
  **Expect:** a corner square flashes one frame in 4; at 60 Hz exactly 16 camera frames apart
  (4 x 16.7 ms = 66.7 ms). Uneven gaps mean dropped frames.
- [ ] **Touch latency:** film fingertip and screen together at 240 fps. Tap about 20 times, some fast.
  ```
  /opt/etude/current/bin/display-spike --latency --seconds 60
  ```
  **Expect:** a black screen that flashes white on a tap, and a `[LAT]` line per flash.
  Count camera frames from fingertip on glass to the first white frame; record median, worst and the
  `[LAT]` numbers (the app's share: trigger to the end of the white `RenderPresent`, without the
  monitor). Do it under KMSDRM and labwc. If you can, repeat with the app in each bench setup that runs
  (a compositor should add about one frame).
- [ ] **Watchdog (untested on a Pi):** `WatchdogSec=60`, answered by the frame loop. With the app running,
  run the first command, use the app five minutes (idle, screen off, a large song), then freeze it with
  the last. Also check the first start after a boot (slow SD cards), and
  `sudo systemctl start etude.service` with the update units' drop-in removed.
  ```
  systemctl show -p WatchdogUSec -p NotifyAccess etude.service
  journalctl -u etude.service -b
  sudo kill -STOP $(systemctl show -p MainPID --value etude.service)
  ```
  **Expect:**
  - `1min` and `main` (`all` on labwc, where the app is its child).
  - No `Watchdog timeout` in the five minutes.
  - After the freeze, `Watchdog timeout (limit 1min)` within the minute and the app is back.
  - After a boot, the first frame inside the minute.
  - An `etude-helper-count-N.service` run per start in the app unit's journal (sandboxed `count`).
  - Without the drop-in it still starts, says `no sandbox` and counts what needs no sandbox in place.
- [ ] **labwc `NoNewPrivileges` (untested):** the labwc units lack `NoNewPrivileges=yes`, so a setuid
  helper like `fusermount3` could mount in the app user's home, which the helper's sandbox may write.
  Once a labwc session starts, add it to `etude-labwc.service` and `etude-labwc-crash-screen.service`.
  ```
  journalctl -u etude-labwc.service -b
  ```
  **Expect:** no `Operation not permitted`.
- [ ] **Names Windows cannot hold (untested):** on a Pi set up before the share's name mapping, run
  `sudo deploy/pi/setup.sh --share-only` first. Upload "Why? (take 2).mid" from the phone page, `ls` it
  on the Pi, then open the share from a Mac and, if you can, Windows.
  **Expect:** the `?` in `ls`; the song listed (the `?` may show as a box), it opens, copying it out and
  back keeps one file; `testparm -s` does not complain about `vfs objects`.
  **If not:** report a refused `catia:mappings` line or `fruit:encoding = native`.
- [ ] **Samba `include =` (untested):** `smb.conf` ends with an `include =` of a file with its own
  `[global]` section.
  ```
  testparm -s
  ```
  **Expect:** no complaint.

## What to send back

- Pi model, `cat /etc/os-release`, `uname -r`, monitors, power supply, cooler.
- `display-spike --list`, each `== Summary ==` block, `[TOUCH]` lines (`window=`), `evtest` headers
  (name, `ABS_*` Min/Max), `midi-ports` output and whether replugging worked.
- Throttle, temperature and governor before and after; bench logs; heat run's first and last numbers
  and highest temperature; whether 120 Hz was offered, and its bench.
- Latency median and worst in camera frames, `[LAT]` numbers (KMSDRM, labwc); whether pacing was even.
- Error text; `journalctl -u etude.service -b`; `testparm -s` output; any answer without a password;
  how "Why? (take 2).mid" looked on Mac and Windows; anything left in the Inbox after the pulled stick.
- `~/soak/summary.tsv` and the Pi's RAM size.
