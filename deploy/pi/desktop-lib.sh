# SPDX-License-Identifier: GPL-3.0-or-later
# Sourced by setup.sh: the desktop mode (--enable desktop). The Pi starts to the Raspberry Pi OS
# desktop and logs in, Etude opens full screen, and closing it leaves the desktop. Etude runs as the
# desktop's login user, through etude-desktop.service (so the update helper still counts its starts
# and goes back from a crash). The caller sets APP_USER (the login user), APP_HOME, UNIT_DIR, SCRIPT_DIR,
# XDG_SHARE, DESKTOP_WAS_INSTALLED and PREVIOUS_DESKTOP_USER before it calls anything here, and defines
# render_unit and install_root_file.

DESKTOP_LAUNCHER=/usr/local/bin/etude-desktop
OPEN_AT_START=/usr/local/bin/etude-open-at-start
SUDOERS_FILE=/etc/sudoers.d/etude-desktop
DESKTOP_UNITS=(etude-desktop.service etude-desktop-crash-screen.service)
KIOSK_UNITS=(etude.service etude-labwc.service)

# What the login user may ask root for: to start the one service, and nothing else. The unit and the
# helper it runs are root's files; the user can change neither.
desktop_sudoers() {
    local tmp
    [[ "$APP_USER" =~ ^[a-z_][a-z0-9_-]*$ ]] || die "the user name $APP_USER is not one the sudo rule takes"
    tmp="$(mktemp)"
    printf '# Written by deploy/pi/setup.sh (desktop mode). Change it there, not here.\n%s ALL=(root) NOPASSWD: /usr/bin/systemctl start etude-desktop.service\n' \
        "$APP_USER" >"$tmp"
    if command -v visudo >/dev/null 2>&1; then
        visudo -cf "$tmp" >/dev/null || die "sudo does not take the rule for $APP_USER (visudo -cf)"
    elif ((!DRY_RUN)); then
        die "no visudo here: is sudo installed?"
    fi
    install_root_file "$tmp" "$SUDOERS_FILE" 0440
    rm -f "$tmp"
}

# Boot to the desktop and log in by itself (raspi-config's "Desktop Autologin", B4).
desktop_boot() {
    if ! command -v raspi-config >/dev/null 2>&1; then
        warn "no raspi-config here: set Desktop Autologin yourself (System Options, Boot / Auto Login)"
    elif [[ "$(raspi-config nonint get_boot_cli 2>/dev/null)" == 1 &&
        "$(raspi-config nonint get_autologin 2>/dev/null)" == 0 ]]; then
        ok "boots to the desktop and logs in"
    else
        change "setting the Pi to boot to the desktop and log in (raspi-config, Desktop Autologin)"
        run raspi-config nonint do_boot_behaviour B4
    fi
}

desktop_install() {
    local changed=0 unit
    for unit in "${DESKTOP_UNITS[@]}"; do
        render_unit "$SCRIPT_DIR/$unit" "$UNIT_DIR/$unit"
        ((CHANGED)) && changed=1
    done
    if ((changed)); then
        run systemctl daemon-reload
    fi
    if ((!DRY_RUN)); then
        systemd-analyze verify "$UNIT_DIR/etude-desktop.service" "$UNIT_DIR/etude-desktop-crash-screen.service" ||
            warn "systemd-analyze verify reported the issues above; read them before relying on desktop mode"
    fi
    # The kiosk units are for a Pi that starts to Etude itself; both would fight for the screen.
    for unit in "${KIOSK_UNITS[@]}"; do
        if systemctl is-enabled --quiet "$unit" 2>/dev/null; then
            change "disabling $unit (desktop mode starts Etude from the desktop)"
            run systemctl disable "$unit"
        else
            ok "$unit is not enabled"
        fi
    done
    desktop_sudoers
    install_root_file "$SCRIPT_DIR/etude-desktop" "$DESKTOP_LAUNCHER" 0755
    install_root_file "$SCRIPT_DIR/etude-open-at-start" "$OPEN_AT_START" 0755
    install_root_file "$SCRIPT_DIR/etude-open-at-start.desktop" "$XDG_SHARE/applications/etude-open-at-start.desktop" 0644
    # Opening at start is on the first time. After that it is the player's switch: a rerun leaves it as it is.
    if ((DESKTOP_WAS_INSTALLED)); then
        ok "open at start is left as you set it (menu: Etude: Open at Start On/Off)"
    else
        change "turning on open at start for $APP_USER"
        run runuser -u "$APP_USER" -- env -u XDG_CONFIG_HOME "HOME=$APP_HOME" "$OPEN_AT_START" on
    fi
    # A window rule that toggles full screen for Etude (made by hand before this mode had --fullscreen) would
    # take it out of full screen again.
    if grep -qs 'identifier="etude"' "$APP_HOME/.config/labwc/rc.xml"; then
        warn "$APP_HOME/.config/labwc/rc.xml has a window rule for Etude: delete it, Etude opens full screen by itself"
    fi
    desktop_kiosk_data_note
    desktop_boot
}

# The kiosk's songs and history are in the `etude` user's home. Desktop mode reads the login user's own
# folder, so a Pi that moves over starts with an empty library and history: say how to copy them, never
# copy by itself.
desktop_kiosk_data_note() {
    local home kiosk_data
    home="$(getent passwd etude 2>/dev/null | cut -d: -f6 || true)"
    kiosk_data="${home:-/home/etude}/.local/share/io.github.techneissa.etude"
    [[ "$kiosk_data" != "$DATA_DIR" && ! -e "$DATA_DIR/history.db" ]] || return 0
    if [[ -s "$kiosk_data/history.db" ]] ||
        [[ -n "$(find "$kiosk_data/Songs" -type f -print -quit 2>/dev/null || true)" ]]; then
        warn "the kiosk's songs and history are in $kiosk_data. Etude on the desktop starts with an empty library and history."
        warn "To copy them, close Etude, then run: sudo mkdir -p $DATA_DIR && sudo cp -a $kiosk_data/. $DATA_DIR/ && sudo chown -R $APP_USER: $DATA_DIR"
    fi
}

# Back to a kiosk (--enable kmsdrm or labwc): what desktop mode installed goes. The boot setting stays; the
# kiosk unit needs the console (sudo raspi-config, System Options, Boot / Auto Login, Console Autologin).
desktop_remove() {
    local unit file
    for unit in "${DESKTOP_UNITS[@]}"; do
        if systemctl is-active --quiet "$unit" 2>/dev/null; then
            warn "$unit is running: it keeps running until it is closed"
        fi
        if [[ -e "$UNIT_DIR/$unit" ]]; then
            change "removing $UNIT_DIR/$unit"
            run rm -f "$UNIT_DIR/$unit"
        fi
    done
    for file in "$SUDOERS_FILE" "$DESKTOP_LAUNCHER" "$OPEN_AT_START" "$XDG_SHARE/applications/etude-open-at-start.desktop"; do
        if [[ -e "$file" ]]; then
            change "removing $file"
            run rm -f "$file"
        fi
    done
    # The open-at-start entry of the user desktop mode ran as (setup.sh's PREVIOUS_DESKTOP_USER).
    local home autostart
    home="$(getent passwd "$PREVIOUS_DESKTOP_USER" 2>/dev/null | cut -d: -f6 || true)"
    autostart="$home/.config/autostart/etude.desktop"
    if [[ -n "$home" ]] && grep -qx "Exec=$DESKTOP_LAUNCHER" "$autostart" 2>/dev/null; then
        change "removing $autostart"
        run rm -f "$autostart"
    fi
    run systemctl daemon-reload
    warn "the Pi still boots to the desktop: for the kiosk use sudo raspi-config (System Options, Boot / Auto Login, Console Autologin)"
}
