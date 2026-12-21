#!/bin/bash
# BC-250 power controller - console side, one-time setup (re-run to update).
# For SteamOS, Bazzite, CachyOS, Fedora, Arch and other distros with systemd. Part 6 is only done on SteamOS.
#   curl -fsSL https://raw.githubusercontent.com/Dkhanas/bc250-power-controller/master/steamos/install.sh | sudo bash
#   ... | sudo bash -s check     is everything set up? (no changes; check all = every detail)
#   ... | sudo bash -s remove    remove everything this script installed
#
# Installs (all under /etc, which system updates keep):
#   1. Case button / auto-off = full shutdown (Desktop and Game Mode):
#      - sleep masked (sleep froze the BC-250; it would also turn the power key into sleep)
#      - logind HandlePowerKey=poweroff:  /etc/systemd/logind.conf.d/zz-bc250.conf
#      - KDE, GNOME and Steam hold the power key, so a listener catches the Pico's key directly:
#        /etc/bc250/powerkey.py + /etc/systemd/system/bc250-powerkey.service
#   2. Pico log port without sudo, always at /dev/bc250:  /etc/udev/rules.d/70-bc250.rules
#   3. `bc250` command (log, status, pair, autooff, wifi ...):  /etc/bc250/bc250, on PATH via ~/.bashrc
#      (SteamOS) or the link /usr/local/bin/bc250 (other distros: any shell, e.g. CachyOS' fish)
#   4. SSH keep-awake: while SSH is in use (not just open), or after `bc250 awake 2h`, tells the Pico "busy" every
#      minute (auto-off):
#      /etc/bc250/bc250-busy.sh + /etc/systemd/system/bc250-busy.service
#   5. Monitor: temps, fans, GPU clock (5 s) and memory/disk stalls, swap, GPU clock dips (1 s) -> ~/bc250-logs
#      (`bc250 temps`, `bc250 report`, `bc250 stutters`):
#      /etc/bc250/bc250-monitor.py + /etc/systemd/system/bc250-monitor.service
#   6. SteamOS only. Faster startup (~3 s): systemd-udev-settle masked (the toolkit's CU service pulls it in, it holds up the boot
#      for ~6 s), and the GPU governor waits for the GPU instead of crashing and retrying after 5 s:
#      /etc/systemd/system/cyan-skillfish-governor-smu.service.d/bc250-boot.conf
#      Boot logo kept until the TV shows the GPU's picture (~4 s; else a black screen, and Steam's startup movie is cut):
#      /etc/systemd/system/bc250-splash-hold.service
#      Game Mode gets 30 s to start instead of 5 s (after a long time off it can be slower, then SteamOS kills and
#      restarts it: looks like a console restart):  /etc/systemd/user/gamescope-session.service.d/bc250-timeout.conf
#      TV turns on with the console over HDMI-CEC (needs a DP->HDMI adapter that passes CEC; without one it does nothing):
#      /etc/systemd/user/bc250-tv-wake.service
#   7. Decky plugin "BC-250" (only if Decky Loader is installed): the Pico's settings in Game Mode's "..." menu:
#      ~/homebrew/plugins/bc250
#   8. Phone page while the console is on: SteamOS serves it and talks to the Pico over USB, the Pico's
#      Wi-Fi stays off. Also the link between the Pico and the Decky panel / the bc250 command:
#      /etc/bc250/bc250-page.py + /etc/systemd/system/bc250-page.service
#      "Use this console's Wi-Fi" for the Pico (reads the password of the Wi-Fi in use; root, started on demand):
#      /etc/bc250/bc250-wifi-read.py + /etc/systemd/system/bc250-wifi.socket, bc250-wifi@.service
#      A Pico without a saved network gets the console's Wi-Fi from this service, whenever it is plugged in.
#   9. Updates: the Pico's firmware (firmware/release: built by GitHub, put there by the updater / setup) goes to /etc/bc250/firmware.uf2; the service of part 8 sends it to a Pico
#      that has an older one. The Update button in the Decky panel / `bc250 update` install the newest GitHub release:
#      /etc/bc250/bc250-update.sh + /etc/systemd/system/bc250-update.socket, bc250-update@.service
set -e
ACTION="${1:-install}"
# --hash: a fingerprint of this steamos folder. The updater compares it with the installed one and skips the console part when
# nothing in it changed (only the Pico's firmware).
if [ "$ACTION" = --hash ]; then
    cd "$(dirname "$0")" && find . -type f ! -path '*/node_modules/*' ! -path '*/__pycache__/*' -print0 | LC_ALL=C sort -z |
        xargs -0 sha256sum | sha256sum | cut -c1-64
    exit
fi
[ "$(id -u)" = 0 ] || { echo "Run it with sudo."; exit 1; }
command -v systemctl >/dev/null && [ -d /run/systemd/system ] || { echo "This needs a distro with systemd."; exit 1; }
USER_NAME="${SUDO_USER:-root}"
if [ "$USER_NAME" = root ]; then   # started from a root shell: take the first normal user (deck on SteamOS)
    USER_NAME="$(getent passwd | awk -F: '$3 >= 1000 && $3 < 60000 { print $3, $1 }' | sort -n | head -n1 | cut -d' ' -f2)"
fi
USER_HOME="$(getent passwd "$USER_NAME" | cut -d: -f6)"
[ -n "$USER_NAME" ] && [ -n "$USER_HOME" ] || { echo "No normal user found. Run it with sudo as your own user."; exit 1; }
OS_ID="$(. /etc/os-release 2>/dev/null; echo "${ID:-unknown}")"
OS_NAME="$(. /etc/os-release 2>/dev/null; echo "${PRETTY_NAME:-${NAME:-Linux}}")"
is_steamos() { [ "$OS_ID" = steamos ]; }

D=/etc/bc250
LOGIND_CONF=/etc/systemd/logind.conf.d/zz-bc250.conf
PK_UNIT=/etc/systemd/system/bc250-powerkey.service
SLEEP_TARGETS="sleep.target suspend.target hibernate.target hybrid-sleep.target"
UDEV_RULE=/etc/udev/rules.d/70-bc250.rules
UNIT=/etc/systemd/system/bc250-busy.service
MON_UNIT=/etc/systemd/system/bc250-monitor.service
PAGE_UNIT=/etc/systemd/system/bc250-page.service
WIFI_SOCKET_UNIT=/etc/systemd/system/bc250-wifi.socket
WIFI_READ_UNIT=/etc/systemd/system/bc250-wifi@.service
PAGE_SOCK=/run/bc250-page/sock
FIREWALL_NOTE="$D/firewall"   # what we opened, so that remove closes only that
UPDATE_SOCKET_UNIT=/etc/systemd/system/bc250-update.socket
UPDATE_UNIT=/etc/systemd/system/bc250-update@.service
REPO_URL="${BC250_REPO_URL:-https://github.com/Dkhanas/bc250-power-controller}"
HERE=""   # our folder in the repo; empty when only this file was downloaded (curl | bash)
if [ -f "$0" ] && [ -f "$(dirname "$0")/decky/main.py" ]; then HERE="$(cd "$(dirname "$0")" && pwd)"; fi
SETTLE=systemd-udev-settle.service
GOV_DROPIN_DIR=/etc/systemd/system/cyan-skillfish-governor-smu.service.d
GOV_DROPIN="$GOV_DROPIN_DIR/bc250-boot.conf"
SPLASH_UNIT=/etc/systemd/system/bc250-splash-hold.service
GAMESCOPE_DROPIN=/etc/systemd/user/gamescope-session.service.d/bc250-timeout.conf
TV_UNIT=/etc/systemd/user/bc250-tv-wake.service
OLD_TV_UNIT=tv-wake.service   # the same service made by hand in the home folder, replaced
BASHRC="$USER_HOME/.bashrc"
CMD_LINK=/usr/local/bin/bc250   # not on SteamOS: /usr is read-only there
DECKY_PLUGINS="$USER_HOME/homebrew/plugins"
PLUGIN_FILES="plugin.json package.json main.py dist/index.js"
PATH_LINE='[ -d /etc/bc250 ] && case ":$PATH:" in *:/etc/bc250:*) ;; *) PATH="$PATH:/etc/bc250" ;; esac   # bc250 power controller'

DETAILS=""; { [ "$ACTION" = install ] || [ "${2:-}" = all ]; } && DETAILS=1   # installing, or check all: every line
PROBLEMS=0
ok()   { [ -z "$DETAILS" ] || printf '  \033[32m✓\033[0m %s\n' "$*"; }
info() { [ -z "$DETAILS" ] || printf '  - %s\n' "$*"; }
bad()  { printf '  \033[31m✗\033[0m %s\n' "$*"; PROBLEMS=$((PROBLEMS + 1)); }
todo() { printf '  \033[33m→\033[0m %s\n' "$*"; }
STEPS=5; STEP=0
step() { STEP=$((STEP + 1)); printf '\033[1m[%d/%d]\033[0m %s\n' "$STEP" "$STEPS" "$*"; }   # installing: what is happening now

# ------------------------------------------------------------------ check
do_check() {
    local pico="" have want _ i=0
    [ -z "$DETAILS" ] || echo "BC-250 power controller - console side ($OS_NAME):"
    if [ "$(systemctl is-enabled sleep.target 2>/dev/null || true)" = masked ]; then ok "sleep masked"
    else bad "sleep not masked (the power key could put the board to sleep, and sleep froze it)"; fi
    if grep -q 'HandlePowerKey=poweroff' "$LOGIND_CONF" 2>/dev/null; then ok "logind: power key = power off"
    else bad "logind power key setting missing"; fi
    if systemctl is-active --quiet bc250-powerkey; then ok "Pico power key listener running (case button = shutdown)"
    else bad "Pico power key listener not running (journalctl -u bc250-powerkey -n 20)"; fi
    if [ -f "$UDEV_RULE" ]; then ok "log port rule installed"; else bad "log port rule missing"; fi
    if [ -x "$D/bc250" ]; then ok "bc250 command installed"; else bad "bc250 command missing"; fi
    if [ "$CMD_LINK" -ef "$D/bc250" ]; then
        ok "bc250 on PATH ($CMD_LINK)"
    elif grep -qF '# bc250 power controller' "$BASHRC" 2>/dev/null; then
        ok "bc250 on PATH for $USER_NAME (new terminals)"
    else
        bad "bc250 not on PATH for $USER_NAME (use $D/bc250, or re-run the installer)"
    fi
    if systemctl is-active --quiet bc250-busy; then
        ok "SSH keep-awake running"
    else
        bad "SSH keep-awake not running (systemctl status bc250-busy)"
    fi
    if ! systemctl is-active --quiet bc250-page; then
        bad "phone page service not running (journalctl -u bc250-page -n 20)"
    else
        for i in {1..10}; do   # it needs a few seconds after a start
            pico="$(curl -s -m 8 --unix-socket "$PAGE_SOCK" http://bc250/api/status 2>/dev/null || true)"
            case "$pico" in *'"hosts"'*|*isn*|*newer*) break ;; esac
            if [ "$i" = 2 ]; then printf '  waiting for the Pico '; fi
            if [ "$i" -ge 2 ]; then printf '.'; fi
            sleep 1
        done
        if [ "$i" -ge 2 ]; then echo; fi
        case "$pico" in
            *'"hosts"'*)
                ok "the Pico answers, phone page at http://bc250.local"
                have="$(sed -n 's/.*"version":"\(v[^"]*\)","fw".*/\1/p' <<< "$pico")"
                want="$(cat "$D/version" 2>/dev/null || true)"
                if [ -n "$have" ] && [ -n "$want" ] && [ "$(printf '%s\n' "$have" "$want" | sort -V | tail -n1)" != "$have" ]; then
                    todo "The Pico gets its new firmware now (about a minute). Controllers stop for about 20 seconds then."
                fi ;;
            "")          bad "phone page service doesn't answer (journalctl -u bc250-page -n 20)" ;;
            *)           todo "$pico"; todo "After that you don't need to run this again, the rest happens by itself." ;;
        esac
    fi
    if systemctl is-active --quiet bc250-monitor; then
        ok "monitor running, logs in $USER_HOME/bc250-logs (bc250 report / bc250 stutters)"
    else
        bad "monitor not running (journalctl -u bc250-monitor -n 20)"
    fi
    command -v sensors >/dev/null || info "'sensors' not found: install lm_sensors to log temperatures and fans"
    grep -qs '^nct66' /sys/class/hwmon/hwmon*/name ||
        info "no fan sensor chip (nct6686) visible, so no fan speeds: its driver isn't loaded"
    if ! is_steamos; then
        info "faster startup and boot logo hold: SteamOS only, not used here"
    else
        if [ "$(systemctl is-enabled "$SETTLE" 2>/dev/null || true)" = masked ] && [ -f "$GOV_DROPIN" ]; then
            ok "faster startup set (udev-settle skipped, GPU governor waits for the GPU)"
        else
            bad "faster startup not set (re-run the installer)"
        fi
        if systemctl is-enabled --quiet bc250-splash-hold 2>/dev/null; then ok "boot logo kept until the TV shows a picture"
        else bad "boot logo hold not set (re-run the installer)"; fi
        if [ -f "$GAMESCOPE_DROPIN" ]; then ok "Game Mode gets 30 s to start (SteamOS: 5 s)"
        else bad "Game Mode start time limit not set (re-run the installer)"; fi
        if ! systemctl --global is-enabled --quiet bc250-tv-wake.service 2>/dev/null; then
            bad "TV wake not set (re-run the installer)"
        elif compgen -G "/dev/cec*" >/dev/null; then
            ok "TV turns on with the console (HDMI-CEC)"
        else
            info "TV wake set, but no HDMI-CEC here: the DP->HDMI adapter doesn't pass it, or isn't connected"
        fi
    fi
    if [ ! -d "$DECKY_PLUGINS" ]; then
        info "Decky Loader not installed, so no BC-250 panel in Game Mode (optional)"
    elif [ -f "$DECKY_PLUGINS/bc250/dist/index.js" ]; then
        ok "Decky plugin installed (Game Mode: ... button > plug icon > BC-250; needs firmware v1.0.0+)"
    else
        bad "Decky plugin missing (re-run the installer)"
    fi
    info "kernel $(uname -r)"
    if [ "$PROBLEMS" -gt 0 ]; then echo "$PROBLEMS problem(s), see above. First try: run the installer again."
    elif [[ "$pico" == *'"hosts"'* ]]; then echo "Everything works. On your phone (same Wi-Fi) open http://bc250.local"
    else echo "The console is ready."; fi
}

# ------------------------------------------------------------------ remove
do_remove() {
    systemctl disable --now bc250-busy bc250-powerkey bc250-monitor bc250-page bc250-wifi.socket bc250-update.socket >/dev/null 2>&1 || true
    if is_steamos; then systemctl unmask "$SETTLE" >/dev/null 2>&1 || true; fi
    systemctl disable bc250-splash-hold >/dev/null 2>&1 || true
    systemctl --global disable bc250-tv-wake.service >/dev/null 2>&1 || true
    rm -f "$TV_UNIT"
    rm -f "$SPLASH_UNIT" "$GAMESCOPE_DROPIN"; rmdir "$(dirname "$GAMESCOPE_DROPIN")" 2>/dev/null || true
    rm -f "$GOV_DROPIN"; rmdir "$GOV_DROPIN_DIR" 2>/dev/null || true
    firewall_close
    rm -f "$PAGE_UNIT" "$WIFI_SOCKET_UNIT" "$WIFI_READ_UNIT" "$D/bc250-page.py" "$D/bc250-wifi-read.py"
    rm -f "$UPDATE_SOCKET_UNIT" "$UPDATE_UNIT" "$D/bc250-update.sh" "$D/firmware.uf2" "$D/version" "$D/source" "$D/steamos-hash"
    rm -rf /var/lib/bc250-page
    rm -f "$UNIT" "$PK_UNIT" "$MON_UNIT" "$LOGIND_CONF" "$UDEV_RULE" \
          "$D/bc250" "$D/bc250-busy.sh" "$D/powerkey.py" "$D/bc250-monitor.py" "$D/install.sh"
    if [ "$(readlink "$CMD_LINK" 2>/dev/null || true)" = "$D/bc250" ]; then rm -f "$CMD_LINK"; fi
    rmdir "$D" 2>/dev/null || true
    [ -f "$BASHRC" ] && sed -i '/# bc250 power controller$/d' "$BASHRC"
    if [ -d "$DECKY_PLUGINS/bc250" ]; then
        rm -rf "$DECKY_PLUGINS/bc250"
        systemctl try-restart plugin_loader >/dev/null 2>&1 || true
    fi
    systemctl daemon-reload
    udevadm control --reload 2>/dev/null || true
    systemctl kill -s HUP systemd-logind 2>/dev/null || true
    echo "Logs are kept in $USER_HOME/bc250-logs."
    echo "Removed. Sleep stays masked (it froze the board); to undo that too: sudo systemctl unmask $SLEEP_TARGETS"
}

# ------------------------------------------------------------------ Decky plugin
# Decky is restarted only if something changed.
install_plugin() {
    [ -d "$DECKY_PLUGINS" ] || return 0
    local f changed=0
    for f in $PLUGIN_FILES; do
        cmp -s "$HERE/decky/$f" "$DECKY_PLUGINS/bc250/$f" && continue
        install -D -m 644 "$HERE/decky/$f" "$DECKY_PLUGINS/bc250/$f"
        changed=1
    done
    if [ "$changed" = 1 ]; then systemctl try-restart plugin_loader >/dev/null 2>&1 || true; fi
}

# ------------------------------------------------------------------ updates (part 9)
install_updates() {
    local fw
    install -m 755 "$HERE/bc250-update.sh" "$D/bc250-update.sh"
    fw="$(find "$HERE/../firmware/release" -maxdepth 1 -name 'bc250_power_v*.uf2' 2>/dev/null | sort -V | tail -n1)"
    if [ -n "$fw" ]; then
        install -m 644 "$fw" "$D/firmware.uf2"
        basename "$fw" .uf2 | sed 's/^bc250_power_//' > "$D/version"
        chmod 644 "$D/version"
    fi
    # which code this is (the Decky panel compares it with the dev branch): from the updater, else the git clone it runs from
    echo "${BC250_SOURCE:-$(git -c safe.directory='*' -C "$HERE/.." rev-parse HEAD 2>/dev/null || true)}" > "$D/source"
    chmod 644 "$D/source"
    cat > "$UPDATE_SOCKET_UNIT" <<EOF
[Unit]
Description=BC-250: start an update (only for $USER_NAME)

[Socket]
ListenStream=/run/bc250-update.sock
SocketUser=$USER_NAME
SocketMode=0600
Accept=yes

[Install]
WantedBy=sockets.target
EOF
    cat > "$UPDATE_UNIT" <<'EOF'
[Unit]
Description=BC-250: install the newest release
CollectMode=inactive-or-failed

[Service]
ExecStart=/bin/bash /etc/bc250/bc250-update.sh
StandardInput=socket
StandardOutput=socket
StandardError=journal
EOF
}

# ------------------------------------------------------------------ phone page (part 8)
# Distros with a running firewall: let the home network reach the page
firewall_open() {
    local s
    if systemctl is-active --quiet firewalld 2>/dev/null; then
        for s in http mdns; do
            firewall-cmd -q --permanent --query-service="$s" && continue
            firewall-cmd -q --permanent --add-service="$s" && echo "firewalld $s" >> "$FIREWALL_NOTE"
        done
        firewall-cmd -q --reload || true
    elif command -v ufw >/dev/null && ufw status 2>/dev/null | grep -q '^Status: active'; then
        for s in 80/tcp 5353/udp; do
            ufw status | grep -q "^$s .*ALLOW" && continue
            ufw allow "$s" >/dev/null && echo "ufw $s" >> "$FIREWALL_NOTE"
        done
    fi
    return 0
}
firewall_close() {
    local kind what
    [ -f "$FIREWALL_NOTE" ] || return 0
    while read -r kind what; do
        case "$kind" in
            firewalld) firewall-cmd -q --permanent --remove-service="$what" 2>/dev/null || true ;;
            ufw)       ufw delete allow "$what" >/dev/null 2>&1 || true ;;
        esac
    done < "$FIREWALL_NOTE"
    if systemctl is-active --quiet firewalld 2>/dev/null; then firewall-cmd -q --reload || true; fi
    rm -f "$FIREWALL_NOTE"
}
install_page() {
    install -m 755 "$HERE/bc250-page.py" "$HERE/bc250-wifi-read.py" "$D/"
    # After= : at shutdown units stop in the opposite order, so the network is still there while the page moves to the Pico
    cat > "$PAGE_UNIT" <<EOF
[Unit]
Description=BC-250 phone page while the console is on (passes it on to the Pico over USB)
After=network.target NetworkManager.service wpa_supplicant.service iwd.service dbus.service

[Service]
User=$USER_NAME
AmbientCapabilities=CAP_NET_BIND_SERVICE
CapabilityBoundingSet=CAP_NET_BIND_SERVICE
NoNewPrivileges=yes
ProtectSystem=strict
ProtectHome=yes
RuntimeDirectory=bc250-page
StateDirectory=bc250-page
ExecStart=/usr/bin/python3 /etc/bc250/bc250-page.py
TimeoutStopSec=20
Restart=always
RestartSec=2

[Install]
WantedBy=multi-user.target
EOF
    cat > "$WIFI_SOCKET_UNIT" <<EOF
[Unit]
Description=BC-250: the console's own Wi-Fi, for the Pico (only for $USER_NAME)

[Socket]
ListenStream=/run/bc250-wifi.sock
SocketUser=$USER_NAME
SocketMode=0600
Accept=yes

[Install]
WantedBy=sockets.target
EOF
    cat > "$WIFI_READ_UNIT" <<'EOF'
[Unit]
Description=BC-250: read the console's own Wi-Fi for the Pico
CollectMode=inactive-or-failed

[Service]
ExecStart=/usr/bin/python3 /etc/bc250/bc250-wifi-read.py
StandardInput=socket
StandardOutput=socket
StandardError=journal
EOF
    firewall_open
}

# ------------------------------------------------------------------ SteamOS startup (part 6)
# Only on SteamOS, where it was measured. Elsewhere something may need udev-settle (LVM, ZFS ...), and the boot logo
# hold would only cost 4 s.
steamos_startup() {
    # Faster startup. Both parts belong together: without the settle wait the governor starts before the GPU is
    #    ready. Masking (not editing the toolkit's unit) also holds when the toolkit writes its unit again; its CU
    #    service waits for the GPU by itself. Takes effect at the next start.
    systemctl mask "$SETTLE" >/dev/null 2>&1 || true
    mkdir -p "$GOV_DROPIN_DIR"
    cat > "$GOV_DROPIN" <<'EOF'
# BC-250 faster startup: wait for the GPU (up to 10 s), retry after 1 s. Installed by steamos/install.sh.
[Unit]
StartLimitIntervalSec=0

[Service]
ExecStartPre=/usr/bin/bash -c 'for _ in {1..100}; do compgen -G "/dev/dri/renderD*" >/dev/null && exit 0; sleep 0.1; done; exit 0'
RestartSec=1
EOF
    # the same fix made by hand earlier (override.conf): drop it only if it holds nothing else
    if [ -f "$GOV_DROPIN_DIR/override.conf" ] &&
       cmp -s <(grep -vE '^(#|$)' "$GOV_DROPIN") <(grep -vE '^(#|$)' "$GOV_DROPIN_DIR/override.conf"); then
        rm -f "$GOV_DROPIN_DIR/override.conf"
    fi
    # keep the boot logo until the GPU drives the screen, + 4 s for the TV to sync. Without it the logo stops before
    # the GPU is ready: black screen, and the TV is still syncing while Steam's startup movie plays.
    cat > "$SPLASH_UNIT" <<'EOF'
[Unit]
Description=BC-250: keep the boot logo until the TV shows a picture
Before=plymouth-deactivate.service plymouth-quit.service sddm.service

[Service]
Type=oneshot
RemainAfterExit=yes
TimeoutStartSec=20
ExecStart=/usr/bin/bash -c 'for _ in {1..100}; do grep -q amdgpu /proc/fb && break; sleep 0.1; done; sleep 4'

[Install]
WantedBy=graphical.target
EOF
    systemctl enable bc250-splash-hold >/dev/null 2>&1 || true   # enable only: it runs at the next start
    # Game Mode normally starts in under 1 s, but a cold start took over 5 s (19 Dec 2026): SteamOS then killed it, waited
    # 11 s and started it again.
    mkdir -p "$(dirname "$GAMESCOPE_DROPIN")"
    printf '# BC-250: installed by steamos/install.sh. SteamOS allows only 5 s.\n[Service]\nTimeoutStartSec=30\n' > "$GAMESCOPE_DROPIN"
    # TV on with the console: ask SteamOS' CEC service (cecd, on the user's bus) to wake it, once per start. Tries for
    # 1 min, as the adapter and cecd can come up later. No /dev/cec* = the adapter doesn't pass CEC: nothing to do.
    # Type=simple, so nothing waits for it.
    cat > "$TV_UNIT" <<'EOF'
[Unit]
Description=BC-250: turn the TV on over HDMI-CEC
ConditionUser=!@system

[Service]
Type=simple
ExecStart=/usr/bin/bash -c 'for _ in {1..30}; do if compgen -G "/dev/cec*" >/dev/null; then busctl --user call com.steampowered.CecDaemon1 /com/steampowered/CecDaemon1/Daemon com.steampowered.CecDaemon1.Daemon1 Wake && echo "TV wake sent" && exit 0; fi; sleep 2; done; compgen -G "/dev/cec*" >/dev/null && exit 1; echo "no HDMI-CEC adapter"; exit 0'

[Install]
WantedBy=default.target
EOF
    systemctl --global enable bc250-tv-wake.service >/dev/null 2>&1 || true   # enable only: it runs at the next start
    rm -f "$USER_HOME/.config/systemd/user/$OLD_TV_UNIT" \
          "$USER_HOME/.config/systemd/user/default.target.wants/$OLD_TV_UNIT"
}

# ------------------------------------------------------------------ install
do_install() {
    mkdir -p "$D" "$(dirname "$LOGIND_CONF")" "$(dirname "$UDEV_RULE")" "$(dirname "$UNIT")"
    step "Writing the files ..."

    # 1. case button / auto-off = full shutdown
    systemctl mask $SLEEP_TARGETS >/dev/null 2>&1 || true
    printf '[Login]\nHandlePowerKey=poweroff\nPowerKeyIgnoreInhibited=yes\n' > "$LOGIND_CONF"   # zz-: wins over suspendbutton.conf
    cat > "$D/powerkey.py" <<'PYEOF'
#!/usr/bin/env python3
# Shut down when the Pico power controller sends KEY_POWER (bypasses KDE/GNOME/Steam).
import os, select, struct, subprocess
NAME = "BC-250 Power Controller"
FMT = "llHHi"; SZ = struct.calcsize(FMT)
def find():
    devs, name = set(), ""
    for line in open("/proc/bus/input/devices"):
        if line.startswith("N: Name="):
            name = line.split("=", 1)[1].strip().strip('"')
        elif line.startswith("H: Handlers=") and NAME in name:
            devs |= {"/dev/input/" + h for h in line.split("=", 1)[1].split() if h.startswith("event")}
    return devs
fds = {}
while True:
    want = find()
    for p in [p for p in fds if p not in want]:
        os.close(fds.pop(p))
    for p in want - fds.keys():
        try: fds[p] = os.open(p, os.O_RDONLY | os.O_NONBLOCK)
        except OSError: pass
    ready, _, _ = select.select(list(fds.values()), [], [], 2)
    for fd in ready:
        try: data = os.read(fd, SZ * 64)
        except OSError:
            for p, f in list(fds.items()):
                if f == fd: os.close(fds.pop(p))
            continue
        for i in range(0, len(data) - SZ + 1, SZ):
            _, _, t, code, val = struct.unpack(FMT, data[i:i + SZ])
            if t == 1 and code == 116 and val == 1:
                print("Pico power key -> poweroff", flush=True)
                subprocess.run(["systemctl", "poweroff"])
PYEOF
    chmod 755 "$D/powerkey.py"
    printf '[Unit]\nDescription=BC-250 Pico power key -> shutdown\n\n[Service]\nExecStart=/usr/bin/python3 /etc/bc250/powerkey.py\nRestart=always\n\n[Install]\nWantedBy=multi-user.target\n' > "$PK_UNIT"

    # 2. log port: /dev/bc250, usable by the user without sudo
    cat > "$UDEV_RULE" <<EOF
# BC-250 power controller (Pico) log port. Installed by steamos/install.sh.
# Matched by the port's own name, not the USB IDs: with a controller connected the Pico has that
# controller's IDs. ModemManager must not send modem commands to it.
SUBSYSTEM=="tty", ATTRS{interface}=="BC-250 Power Controller log", SYMLINK+="bc250", OWNER="$USER_NAME", MODE="0660", ENV{ID_MM_PORT_IGNORE}="1", RUN+="/usr/bin/python3 $D/bc250-page.py --port-nowait \$devnode"
EOF

    # 3. bc250 command
    cat > "$D/bc250" <<'EOF'
#!/bin/bash
# bc250 - talk to the BC-250 power controller (Pico) over its USB log port. Installed by steamos/install.sh.
P=/dev/bc250
usage() {
    cat <<'USAGE'
bc250 log              show the Pico's log, then new lines live (Ctrl+C to stop)
bc250 status           one status line
bc250 pair             open the 60 s pairing window
bc250 autooff MIN|off  turn off after MIN minutes without use
bc250 awake 2h|30m|on  don't turn off for that long, e.g. for a long job (on = until it's shut down)
bc250 awake off        back to normal
bc250 awake            show it, and whether SSH is in use
bc250 wifi auto|off    the Pico's Wi-Fi (auto = on while the console is off)
bc250 wifi on          Wi-Fi on now for 30 min
bc250 net              network status
bc250 bt-restart       restart Bluetooth (controllers drop for a few seconds)
bc250 clear            clear the log
bc250 send TEXT        send any log-port command
bc250 update           install the newest version (console and Pico)
bc250 check            is everything set up? (sudo; bc250 check all = every detail)

bc250 temps            temperatures, fans, GPU clock, free memory now
bc250 report [D] [load]  temperature / fan summary, last D days (load = only while gaming)
bc250 stutters [D]     memory stalls, swap and GPU clock dips, last D days (2 = today + yesterday)
USAGE
}
S=/run/bc250-page/sock   # the bc250-page service talks to the Pico, we ask it
ask() { curl -sS --unix-socket "$S" "$@" 2>/dev/null || { echo "The bc250-page service isn't running. Run install.sh again."; exit 1; }; }
send() {   # send a command, then show what the Pico answered
    local out
    out=$(ask -m 10 --data-binary "$*" http://bc250/local/send) || { echo "$out"; exit 1; }
    if [ -n "$out" ]; then echo "$out" | tail -n "${LINES_OUT:-5}"; else echo "Sent (no answer in the log)."; fi
}
AWAKE=/run/bc250/awake   # read by bc250-busy.sh
awake() {
    local now end n
    now=$(cut -d. -f1 /proc/uptime)
    case "${1:-}" in
        "") ;;
        off) rm -f "$AWAKE" || exit 1 ;;
        on)  echo on > "$AWAKE" || exit 1 ;;
        *)  if [[ "$1" =~ ^([1-9][0-9]{0,3})(h|m)$ ]]; then
                n=${BASH_REMATCH[1]}
                [ "${BASH_REMATCH[2]}" = h ] && n=$((n * 60))
                echo $((now + n * 60)) > "$AWAKE" || exit 1
            else
                echo "Use a time like 2h or 30m, on, or off."; exit 1
            fi ;;
    esac
    case "${1:-}" in   # count as use right now too, the helper looks only once a minute
        ""|off) ;;
        *) [ -e "$P" ] && printf '\nbusy\n' | timeout 5 tee "$P" >/dev/null 2>&1 ;;
    esac
    end=$(cat "$AWAKE" 2>/dev/null)
    if [ "$end" = on ]; then echo "Awake: on until the console is shut down (bc250 awake off ends it)"
    elif [ -n "$end" ] && [ "$end" -gt "$now" ]; then echo "Awake: on for another $(((end - now + 59) / 60)) min"
    else echo "Awake: off"; fi
    bash /etc/bc250/bc250-busy.sh status
}
update() {
    local f=/run/bc250-update/status last="" now
    ask -m 20 -X POST http://bc250/local/update >/dev/null || exit 1
    sleep 1
    while true; do
        now=$(cat "$f" 2>/dev/null)
        [ "$now" = "$last" ] || { case "$now" in done) ;; *) echo "${now#error }" ;; esac; last=$now; }
        case "$now" in
            done) echo "Installed. The Pico follows in about a minute and finishes when you turn the console off."; return ;;
            error*) exit 1 ;;
        esac
        sleep 1
    done
}
case "${1:-}" in
    update)     update ;;
    awake)      awake "${2:-}" ;;
    log)        ask -N http://bc250/local/log ;;
    status|s)   LINES_OUT=1 send s ;;
    pair|p)     send p ;;
    bt-restart) send r ;;
    clear)      send c ;;
    net)        LINES_OUT=10 send net ;;
    autooff)    [ -n "${2:-}" ] || { usage; exit 1; }; send autooff "$2" ;;
    wifi)       [ -n "${2:-}" ] || { usage; exit 1; }; send wifi "$2" ;;
    send)       shift; [ -n "$*" ] || { usage; exit 1; }; send "$*" ;;
    check)      exec sudo bash /etc/bc250/install.sh check "${2:-}" ;;
    temps|now)  exec python3 /etc/bc250/bc250-monitor.py now ;;
    report)     shift; exec python3 /etc/bc250/bc250-monitor.py report "$@" ;;
    stutters)   shift; exec python3 /etc/bc250/bc250-monitor.py stutters "$@" ;;
    *)          usage ;;
esac
EOF
    chmod 755 "$D/bc250"
    install -m 644 "$HERE/install.sh" "$D/install.sh"   # for `bc250 check`
    if ! is_steamos && { [ ! -e "$CMD_LINK" ] || [ "$CMD_LINK" -ef "$D/bc250" ]; } &&
       mkdir -p "$(dirname "$CMD_LINK")" 2>/dev/null && ln -sfn "$D/bc250" "$CMD_LINK" 2>/dev/null; then
        :
    elif [ -f "$BASHRC" ] || [ -d "$USER_HOME" ]; then
        grep -qF '# bc250 power controller' "$BASHRC" 2>/dev/null || {
            echo "$PATH_LINE" >> "$BASHRC"
            chown "$USER_NAME": "$BASHRC" 2>/dev/null || true
        }
    fi

    # 4. SSH keep-awake
    cat > "$D/bc250-busy.sh" <<'EOF'
#!/bin/bash
# Tells the Pico every minute that the console is in use (auto-off) while one of these is true:
#   - something came in over an SSH connection in the last SSH_IDLE_MIN minutes (typing, a file copy ...).
#     A connection that is only open doesn't count, so a forgotten terminal can't keep the console on.
#   - `bc250 awake 2h` is running (for a long job you leave alone)
#   - bc250-steamos-setup.sh is running (must not be cut off)
SSH_IDLE_MIN=15
AWAKE=/run/bc250/awake   # written by `bc250 awake`: uptime in seconds when it ends, or "on". Gone after a restart.

# minutes since the last incoming data of the most recently used SSH connection; nothing if there is none
ssh_idle_min() {
    ss -HtniO state established '( sport = :22 )' 2>/dev/null | awk '
        { ms = match($0, /lastrcv:[0-9]+/) ? substr($0, RSTART + 8, RLENGTH - 8) + 0 : 0   # left out by ss = just now
          if (!n++ || ms < min) min = ms }
        END { if (n) print int(min / 60000) }'
}
awake() {
    local end now
    read -r end 2>/dev/null < "$AWAKE" || return 1
    [ "$end" = on ] && return 0
    now=$(cut -d. -f1 /proc/uptime)
    [ "$end" -gt "$now" ] 2>/dev/null
}
in_use() {
    awake && return 0
    pgrep -f '^([^ ]*/)?bash ([^ ]*/)?bc250-steamos-setup\.sh' >/dev/null && return 0
    local idle
    idle=$(ssh_idle_min)
    [ -n "$idle" ] && [ "$idle" -lt "$SSH_IDLE_MIN" ]
}
tell_pico() { [ -e /dev/bc250 ] && printf '\nbusy\n' | timeout 5 tee /dev/bc250 >/dev/null 2>&1; }

if [ "${1:-}" = status ]; then   # for `bc250 awake`
    idle=$(ssh_idle_min)
    if [ -z "$idle" ]; then echo "SSH: not connected"
    elif [ "$idle" -lt "$SSH_IDLE_MIN" ]; then echo "SSH: in use (last used $idle min ago)"
    else echo "SSH: connected, but not used for $idle min - doesn't keep the console on"; fi
    exit 0
fi
# After a start: tell the Pico when the console is ready (its page shows "Starting..." until then): SSH works
# (only if the SSH server is switched on; many distros have it off) and Steam's startup animation begins on the TV, or the desktop is there. Neither within
# ANIM_WAIT s after that (a Steam update): ready anyway. The Pico's Wi-Fi goes off 15 s after it, so don't send it early. Sent a few times, because the USB port goes away for a moment when a controller connects. In the
# background: `busy` goes on.
ANIM_WAIT=90
STEAM_LOG="$HOME/.local/share/Steam/logs/webhelper.txt"   # gets a "seamless boot ... present" line when the animation begins
log_size() { stat -c %s "$STEAM_LOG" 2>/dev/null || echo 0; }
animation_started() {   # $1 = size of the log when we started: only newer lines count
    local from=$1
    [ "$(log_size)" -lt "$from" ] && from=0   # Steam began a new file
    tail -c "+$((from + 1))" "$STEAM_LOG" 2>/dev/null | grep -aq 'seamless boot.*present'
}
desktop_up() { pgrep -u "$(id -u)" -x 'plasmashell|gnome-shell' >/dev/null; }
ssh_up() {   # listening, or not switched on at all (then there is nothing to wait for)
    [ -n "$(ss -Hltn '( sport = :22 )' 2>/dev/null)" ] && return 0
    local u
    for u in sshd.service sshd.socket ssh.service ssh.socket; do
        systemctl is-enabled --quiet "$u" 2>/dev/null && return 1
    done
    return 0
}
tell_ready() {
    local port=/dev/bc250 sent=0 ssh_at="" from
    from=$(log_size)
    for _ in {1..170}; do
        if [ -e "$port" ] && [ -n "$(ip route show default 2>/dev/null)" ] && ssh_up; then
            [ -n "$ssh_at" ] || ssh_at=$SECONDS
            if ! animation_started "$from" && ! desktop_up && [ $((SECONDS - ssh_at)) -lt "$ANIM_WAIT" ]; then sleep 1; continue; fi
            printf '\nready\n' | timeout 5 tee "$port" >/dev/null 2>&1 && sent=$((sent + 1))
            [ "$sent" -ge 4 ] && return
        fi
        sleep 1
    done
}
tell_ready &
while true; do
    if in_use; then tell_pico; fi
    sleep 60
done
EOF
    chmod 755 "$D/bc250-busy.sh"
    cat > "$UNIT" <<EOF
[Unit]
Description=Tell the BC-250 power controller when the console is ready and in use (SSH in use, or bc250 awake)

[Service]
# as the user, so that /run/bc250 (bc250 awake) is writable without sudo
User=$USER_NAME
RuntimeDirectory=bc250
RuntimeDirectoryPreserve=yes
ExecStart=/bin/bash /etc/bc250/bc250-busy.sh
Restart=always
RestartSec=10

[Install]
WantedBy=multi-user.target
EOF

    # 5. monitor (runs as the user, logs into ~/bc250-logs; same thermal CSV format as the old logger)
    cat > "$D/bc250-monitor.py" <<'MONEOF'
#!/usr/bin/env python3
"""
BC-250 monitor: logs temperatures, fans, GPU clock and power every 5 s, and memory/disk stalls,
swap and GPU clock every second, into ~/bc250-logs. Installed by the power controller's
steamos/install.sh as the bc250-monitor service (starts at boot, kept across system updates).

  bc250 temps                   current values once
  bc250 report [DAYS] [load]    temperature / fan summary (load = only time under GPU load)
  bc250 stutters [DAYS]         moments a game could have hitched: memory stalls, swap, GPU clock dips

DAYS counts calendar days back from today (1 = today, 2 = today and yesterday).
Logs: ~/bc250-logs/thermal-YYYY-MM-DD.csv (every 5 s, kept 30 days)
      ~/bc250-logs/perf-YYYY-MM-DD.csv    (every 1 s, kept 7 days)
"""
import csv, datetime as dt, glob, json, os, subprocess, sys, threading, time

FRONT = "Pump Fan"        # fan label in `sensors` for the front (heatsink) fan
BACK = "System Fan #1"    # fan label for the back (memory) fan
INTERVAL = 5              # seconds between thermal samples
KEEP_DAYS = 30            # thermal logs
PERF_KEEP_DAYS = 7        # 1 s perf logs (~5 MB a day)
LOAD_MHZ = 1000           # GPU clock above this = "under load"

# what `stutters` lists (per second)
STALL_MS = 20             # all tasks stuck waiting for memory for >= 20 ms in that second
IO_STALL_MS = 100         # all tasks stuck waiting for disk
SWAPIN_PAGES = 256        # 1 MB read back from swap
DIP_MHZ = 1000            # GPU clock fell below this ...
DIP_BEFORE_MHZ = 1500     # ... right after running above this

LOG_DIR = os.environ.get("BC250_LOG_DIR") or os.path.join(os.path.expanduser("~"), "bc250-logs")
FIELDS = ["time", "edge_c", "tctl_c", "sclk_mhz", "ppt_w",
          "front_rpm", "front_pct", "back_rpm", "back_pct"]
PERF_FIELDS = ["time", "mem_some_ms", "mem_full_ms", "io_full_ms", "cpu_some_ms",
               "swapin", "swapout", "majflt", "avail_mb", "swap_mb", "gpu_mhz", "gpu_busy"]


# ====================================================== thermal (every 5 s) ===
def sensors_json():
    try:
        out = subprocess.run(["sensors", "-j"], capture_output=True, text=True, timeout=10).stdout
        return json.loads(out)
    except Exception:
        return {}


def first_value(feature, prefix, suffixes=("_input", "_average")):
    if not isinstance(feature, dict):
        return None
    for suf in suffixes:
        for k, v in feature.items():
            if k.startswith(prefix) and k.endswith(suf):
                return v
    return None


def pwm_percent(chip_key, fan_key):
    """fanN_input -> pwmN of the same hwmon chip, as % (0-255 scale)."""
    n = "".join(c for c in fan_key.split("_")[0] if c.isdigit())
    base = chip_key.split("-")[0]
    for name_file in glob.glob("/sys/class/hwmon/hwmon*/name"):
        try:
            if open(name_file).read().strip() != base:
                continue
            with open(os.path.join(os.path.dirname(name_file), f"pwm{n}")) as f:
                return round(int(f.read().strip()) * 100 / 255)
        except Exception:
            continue
    return None


MAX_RPM = 10000   # tach misreads show up as 65535; no 120 mm fan here goes above ~3300


def sane_rpm(v):
    return round(v) if v is not None and 0 <= v <= MAX_RPM else None


def sample():
    s = sensors_json()
    row = dict.fromkeys(FIELDS)
    row["time"] = dt.datetime.now().isoformat(timespec="seconds")
    for chip, feats in s.items():
        if not isinstance(feats, dict):
            continue
        if chip.startswith("amdgpu"):
            row["edge_c"] = first_value(feats.get("edge"), "temp")
            f = first_value(feats.get("sclk"), "freq")
            row["sclk_mhz"] = round(f / 1e6) if f else None
            p = first_value(feats.get("PPT"), "power")
            row["ppt_w"] = round(p, 1) if p is not None else None
        elif chip.startswith("k10temp"):
            row["tctl_c"] = first_value(feats.get("Tctl"), "temp")
        for label, key in ((FRONT, "front"), (BACK, "back")):
            feat = feats.get(label)
            if isinstance(feat, dict):
                for k, v in feat.items():
                    if k.startswith("fan") and k.endswith("_input"):
                        row[f"{key}_rpm"] = sane_rpm(v)
                        row[f"{key}_pct"] = pwm_percent(chip, k)
                        break
    return row


# ========================================================= perf (every 1 s) ===
def read_psi(kind):
    """{'some': total_us, 'full': total_us} from /proc/pressure/<kind>."""
    out = {}
    try:
        for line in open(f"/proc/pressure/{kind}"):
            parts = line.split()
            out[parts[0]] = int(parts[-1].split("=", 1)[1])
    except Exception:
        pass
    return out


def read_vmstat():
    want = ("pswpin", "pswpout", "pgmajfault")
    d = {}
    try:
        for line in open("/proc/vmstat"):
            k, v = line.split()
            if k in want:
                d[k] = int(v)
    except Exception:
        pass
    return d


def read_mem():
    d = {}
    try:
        for line in open("/proc/meminfo"):
            k, v = line.split(":", 1)
            d[k] = int(v.split()[0])
    except Exception:
        return None, None
    avail = d.get("MemAvailable")
    swap = d["SwapTotal"] - d["SwapFree"] if "SwapTotal" in d and "SwapFree" in d else None
    return (avail // 1024 if avail is not None else None), (swap // 1024 if swap is not None else None)


def find_gpu():
    """(freq file, busy file) of the AMD GPU, either may be None."""
    for dev in sorted(glob.glob("/sys/class/drm/card[0-9]*/device")):
        try:
            if open(os.path.join(dev, "vendor")).read().strip() != "0x1002":
                continue
        except Exception:
            continue
        freq = next(iter(glob.glob(os.path.join(dev, "hwmon/hwmon*/freq1_input"))), None)
        busy = os.path.join(dev, "gpu_busy_percent")
        sclk = os.path.join(dev, "pp_dpm_sclk")
        return (freq or (sclk if os.path.exists(sclk) else None)), (busy if os.path.exists(busy) else None)
    return None, None


def read_gpu_mhz(path):
    if not path:
        return None
    try:
        if path.endswith("freq1_input"):
            return round(int(open(path).read()) / 1e6)
        for line in open(path):          # pp_dpm_sclk: "1: 1850Mhz *"
            if "*" in line:
                return int("".join(c for c in line.split(":", 1)[1] if c.isdigit()))
    except Exception:
        pass
    return None


def read_int(path):
    try:
        return int(open(path).read())
    except Exception:
        return None


def perf_forever():
    freq_file, busy_file = find_gpu()
    prev = None
    fh, fh_day, writer = None, None, None
    nxt = time.monotonic()
    while True:
        if not freq_file or not busy_file:   # started before amdgpu was ready: look again
            freq_file, busy_file = find_gpu()
        cur = {"mem": read_psi("memory"), "io": read_psi("io"), "cpu": read_psi("cpu"), "vm": read_vmstat()}
        if prev is not None:
            def d(kind, key, div=1000):
                a, b = cur[kind].get(key), prev[kind].get(key)
                return round((a - b) / div) if a is not None and b is not None else None
            avail, swap = read_mem()
            row = {"time": dt.datetime.now().isoformat(timespec="seconds"),
                   "mem_some_ms": d("mem", "some"), "mem_full_ms": d("mem", "full"),
                   "io_full_ms": d("io", "full"), "cpu_some_ms": d("cpu", "some"),
                   "swapin": d("vm", "pswpin", 1), "swapout": d("vm", "pswpout", 1),
                   "majflt": d("vm", "pgmajfault", 1), "avail_mb": avail, "swap_mb": swap,
                   "gpu_mhz": read_gpu_mhz(freq_file), "gpu_busy": read_int(busy_file) if busy_file else None}
            day = row["time"][:10]
            if day != fh_day:
                if fh:
                    fh.close()
                path = os.path.join(LOG_DIR, f"perf-{day}.csv")
                new = not os.path.exists(path)
                fh, fh_day = open(path, "a", newline=""), day
                writer = csv.DictWriter(fh, fieldnames=PERF_FIELDS)
                if new:
                    writer.writeheader()
            writer.writerow(row)
            fh.flush()
        prev = cur
        nxt += 1
        delay = nxt - time.monotonic()
        if delay < 0:                     # fell behind (system was stuck): don't try to catch up
            nxt, delay = time.monotonic(), 0
        time.sleep(delay)


def cleanup():
    now = time.time()
    for pattern, days in (("thermal-*.csv", KEEP_DAYS), ("perf-*.csv", PERF_KEEP_DAYS)):
        for old in glob.glob(os.path.join(LOG_DIR, pattern)):
            try:
                if os.path.getmtime(old) < now - days * 86400:
                    os.remove(old)
            except OSError:
                pass


def log_forever():
    os.makedirs(LOG_DIR, exist_ok=True)
    threading.Thread(target=perf_forever, daemon=True).start()
    last_cleanup = 0
    while True:
        row = sample()
        path = os.path.join(LOG_DIR, f"thermal-{row['time'][:10]}.csv")
        new = not os.path.exists(path)
        with open(path, "a", newline="") as f:
            w = csv.DictWriter(f, fieldnames=FIELDS)
            if new:
                w.writeheader()
            w.writerow(row)
        if time.time() - last_cleanup > 3600:
            cleanup()
            last_cleanup = time.time()
        time.sleep(INTERVAL)


# ================================================================ reports ===
def num(v):
    try:
        return float(v)
    except (TypeError, ValueError):
        return None


def load_rows(prefix, days):
    rows, today = [], dt.date.today()
    for d in reversed(range(days)):
        path = os.path.join(LOG_DIR, f"{prefix}-{today - dt.timedelta(days=d)}.csv")
        if os.path.exists(path):
            with open(path) as f:
                rows += list(csv.DictReader(f))
    return rows


def avg(xs):
    xs = [x for x in xs if x is not None]
    return sum(xs) / len(xs) if xs else None


def fmt(v, unit="", nd=0):
    return "  -  " if v is None else f"{v:.{nd}f}{unit}"


def pct(xs, q):
    xs = sorted(x for x in xs if x is not None)
    return xs[min(len(xs) - 1, int(len(xs) * q))] if xs else None


def report(days=1, load_only=False):
    rows = load_rows("thermal", days)
    if not rows:
        print(f"No thermal logs for the last {days} day(s). Is the monitor running? (bc250 check)")
        return
    if load_only:
        rows = [r for r in rows if (num(r["sclk_mhz"]) or 0) > LOAD_MHZ]
        if not rows:
            print(f"No time under GPU load in the last {days} day(s). Played yesterday? Try: bc250 report {days + 1} load")
            return
    col = {k: [num(r[k]) for r in rows] for k in FIELDS[1:]}
    for k in ("front_rpm", "back_rpm"):          # also clean misreads already in old logs
        col[k] = [sane_rpm(x) for x in col[k]]
    n = len(rows)
    hours = n * INTERVAL / 3600
    load_n = sum(1 for x in col["sclk_mhz"] if (x or 0) > LOAD_MHZ)
    title = "under GPU load only" if load_only else f"last {days} day(s)"
    print(f"\nBC-250 thermal report - {title}")
    print(f"  samples {n}  (~{hours:.1f} h logged, ~{load_n * INTERVAL / 3600:.1f} h under GPU load)\n")

    print(f"  {'':12}{'avg':>8}{'p95':>8}{'max':>8}")
    for k, name, u in (("edge_c", "GPU edge", "°C"), ("tctl_c", "CPU Tctl", "°C"),
                       ("sclk_mhz", "GPU clock", ""), ("ppt_w", "Power", "W"),
                       ("front_rpm", "Front RPM", ""), ("back_rpm", "Back RPM", "")):
        print(f"  {name:12}{fmt(avg(col[k]), u):>8}{fmt(pct(col[k], .95), u):>8}{fmt(max([x for x in col[k] if x is not None], default=None), u):>8}")

    edge = col["edge_c"]
    for lim in (80, 85, 90):
        t = sum(1 for x in edge if x is not None and x >= lim) * INTERVAL / 60
        print(f"  time with GPU >= {lim} °C: {t:.1f} min")

    print(f"\n  {'GPU edge':10}{'time':>7}{'front %':>9}{'front rpm':>11}{'back %':>8}{'back rpm':>10}{'clock':>7}")
    for lo in range(30, 100, 5):
        b = [r for r in rows if num(r["edge_c"]) is not None and lo <= num(r["edge_c"]) < lo + 5]
        if not b:
            continue
        g = lambda k: avg([sane_rpm(num(r[k])) if k.endswith("_rpm") else num(r[k]) for r in b])
        share = len(b) * 100 / n
        print(f"  {lo:>3}-{lo + 4:<3}°C{share:>6.1f}%{fmt(g('front_pct'), '%'):>9}{fmt(g('front_rpm')):>11}"
              f"{fmt(g('back_pct'), '%'):>8}{fmt(g('back_rpm')):>10}{fmt(g('sclk_mhz')):>7}")
    print("\n  Send this report to Claude to tune the fan curve.\n")


def stutters(days=1, limit=40):
    rows = load_rows("perf", days)
    if not rows:
        print(f"No 1-second logs for the last {days} day(s). Is the monitor running? (bc250 check)")
        return
    for r in rows:
        for k in PERF_FIELDS[1:]:
            r[k] = num(r[k])

    # flag each second, then join flagged seconds less than 3 s apart into one event
    events, cur = [], None
    for i, r in enumerate(rows):
        why = set()
        if (r["mem_full_ms"] or 0) >= STALL_MS:
            why.add("memory")
        if (r["swapin"] or 0) >= SWAPIN_PAGES:
            why.add("swap")
        if (r["io_full_ms"] or 0) >= IO_STALL_MS:
            why.add("disk")
        before = [p["gpu_mhz"] for p in rows[max(0, i - 5):i] if p["gpu_mhz"] is not None]
        if (r["gpu_mhz"] is not None and r["gpu_mhz"] < DIP_MHZ and before
                and min(before) >= DIP_BEFORE_MHZ):
            why.add("gpu clock dip")
        if not why:
            continue
        t = dt.datetime.fromisoformat(r["time"])
        if cur and (t - cur["end"]).total_seconds() <= 3:
            cur["end"] = t
            cur["why"] |= why
            cur["rows"].append(r)
        else:
            cur = {"start": t, "end": t, "why": why, "rows": [r],
                   "gpu_before": max(before) if before else None}
            events.append(cur)

    gaming = [r for r in rows if (r["gpu_mhz"] or 0) > LOAD_MHZ]
    s = lambda rs, k: sum(r[k] or 0 for r in rs)
    vals = lambda k: [r[k] for r in rows if r[k] is not None]
    print(f"\nBC-250 stutter check - last {days} day(s)")
    print(f"  {len(rows) / 3600:.1f} h logged, {len(gaming) / 3600:.1f} h under GPU load")
    print(f"  while gaming: memory full-stall {s(gaming, 'mem_full_ms') / 1000:.1f} s total, "
          f"swapped in {s(gaming, 'swapin') * 4 / 1024:.0f} MB, disk full-stall {s(gaming, 'io_full_ms') / 1000:.1f} s")
    print(f"  lowest free memory {fmt(min(vals('avail_mb'), default=None), ' MB')}, "
          f"most swap used {fmt(max(vals('swap_mb'), default=None), ' MB')}")
    if not events:
        print("\n  Nothing flagged: no memory stalls, swap-ins or GPU clock dips.")
        print("  If it still stuttered, it was most likely shader compilation (first time in a game or area).\n")
        return

    count = {}
    for e in events:
        for w in e["why"]:
            count[w] = count.get(w, 0) + 1
    print("  events: " + ", ".join(f"{k} {v}" for k, v in sorted(count.items(), key=lambda kv: -kv[1])))
    shown = events[-limit:]
    if len(events) > limit:
        print(f"  (showing the last {limit} of {len(events)})")
    print(f"\n  {'time':<9}{'len':>5}  {'mem stall':>9}{'swap in':>9}{'disk':>7}{'free':>8}  {'GPU MHz':<13} cause")
    for e in shown:
        rs = e["rows"]
        dur = int((e["end"] - e["start"]).total_seconds()) + 1
        gmin = min((r["gpu_mhz"] for r in rs if r["gpu_mhz"] is not None), default=None)
        gpu = f"{fmt(e['gpu_before'])}->{fmt(gmin)}" if e["gpu_before"] else fmt(gmin)
        free = min((r["avail_mb"] for r in rs if r["avail_mb"] is not None), default=None)
        print(f"  {e['start'].strftime('%H:%M:%S'):<9}{dur:>4}s  {s(rs, 'mem_full_ms'):>7.0f}ms"
              f"{s(rs, 'swapin') * 4 / 1024:>7.0f}MB{s(rs, 'io_full_ms'):>5.0f}ms{fmt(free, 'MB'):>8}  {gpu:<13} "
              + ", ".join(sorted(e["why"])))
    print("\n  Compare the times with when you noticed a stutter.")
    print("  memory / swap = RAM ran short (close other apps, lower texture quality);"
          " gpu clock dip = the GPU governor dropped the clock.\n")


def now():
    r = sample()
    print(f"  GPU {fmt(r['edge_c'], '°C')}  CPU {fmt(r['tctl_c'], '°C')}  clock {fmt(r['sclk_mhz'], ' MHz')}"
          f"  power {fmt(r['ppt_w'], ' W', 1)}")
    print(f"  front {fmt(r['front_rpm'], ' rpm')} ({fmt(r['front_pct'], '%')})"
          f"   back {fmt(r['back_rpm'], ' rpm')} ({fmt(r['back_pct'], '%')})")
    avail, swap = read_mem()
    print(f"  free memory {fmt(avail, ' MB')}   swap used {fmt(swap, ' MB')}")


if __name__ == "__main__":
    a = sys.argv[1:] or ["help"]
    days = next((int(x) for x in a[1:] if x.isdigit()), 1)
    if a[0] == "log":
        log_forever()
    elif a[0] == "now":
        now()
    elif a[0] == "report":
        report(days, "load" in a)
    elif a[0] == "stutters":
        stutters(days)
    else:
        print(__doc__)
MONEOF
    chmod 755 "$D/bc250-monitor.py"
    cat > "$MON_UNIT" <<EOF
[Unit]
Description=BC-250 monitor: temps, fans, memory stalls, GPU clock -> $USER_HOME/bc250-logs

[Service]
User=$USER_NAME
Environment=BC250_LOG_DIR=$USER_HOME/bc250-logs
ExecStart=/usr/bin/python3 /etc/bc250/bc250-monitor.py log
Nice=10
Restart=always
RestartSec=10

[Install]
WantedBy=multi-user.target
EOF
    step "Phone page and updates ..."
    if is_steamos; then steamos_startup; fi   # 6.
    install_page      # 8.
    install_updates   # 9.

    step "Starting the services (a few seconds) ..."
    systemctl daemon-reload
    systemctl enable bc250-busy bc250-powerkey bc250-monitor bc250-page bc250-wifi.socket bc250-update.socket >/dev/null 2>&1 || true
    systemctl start bc250-update.socket || true   # not restarted: this may be running from it
    systemctl restart bc250-busy bc250-powerkey bc250-monitor
    systemctl kill -s HUP systemd-logind 2>/dev/null || true   # re-read logind.conf.d
    udevadm control --reload 2>/dev/null || true
    udevadm trigger --subsystem-match=tty 2>/dev/null || true
    systemctl restart bc250-wifi.socket bc250-page || true   # after the udev rule: /dev/bc250 must belong to the user
    step "Updating the Decky panel (Game Mode may reload) ..."
    install_plugin   # 7.
    sleep 1
    bash "$HERE/install.sh" --hash > "$D/steamos-hash" 2>/dev/null || rm -f "$D/steamos-hash"   # for the updater
    step "Checking everything (up to 15 seconds) ..."
    do_check
}

# Only this file was downloaded (curl ... | sudo bash): get the rest too and run that one
download_and_install() {
    local dir rc=0
    dir="$(mktemp -d)"
    echo "Downloading ..."
    if curl -fsSL "$REPO_URL/archive/refs/heads/master.tar.gz" | tar xz -C "$dir" --strip-components=1 &&
       [ -f "$dir/steamos/decky/main.py" ]; then
        bash "$dir/steamos/install.sh" </dev/null || rc=$?
    else
        echo "The download failed. Is there an internet connection? Try again."
        rc=1
    fi
    rm -rf "$dir"
    return "$rc"
}

case "$ACTION" in
    install) if [ -n "$HERE" ]; then do_install; else download_and_install; fi ;;
    check)   do_check ;;
    remove)  do_remove ;;
    *)       echo "usage: install.sh [install|check|remove]"; exit 1 ;;
esac
