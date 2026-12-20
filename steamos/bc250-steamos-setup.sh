#!/usr/bin/env bash
# =============================================================================
#  BC-250 SteamOS setup / maintenance script
#  Combines: Preview channel, space rules, AIC8800D80 Wi-Fi/BT driver,
#  GPU governor built in $HOME, rpf16rj toolkit, sleep block, power key,
#  audio fix, lock, verification, and the after-update routine.
#  Power key / Pico side + monitor: runs install.sh from the same folder
#  (steamos/ in the bc250-power-controller repo; --pico-online for the GitHub version).
#
#  Lives in the repo: github.com/Dkhanas/bc250-power-controller, steamos/bc250-steamos-setup.sh
#  On the BC-250:  git clone https://github.com/Dkhanas/bc250-power-controller.git ~/bc250-power-controller
#                  (update later: git -C ~/bc250-power-controller pull)
#
#  Run as the normal user (deck) in Desktop Mode -> Konsole, NOT with sudo:
#     cd ~/bc250-power-controller/steamos
#     ./bc250-steamos-setup.sh all          # fresh install, rerun after each reboot
#     ./bc250-steamos-setup.sh post-update  # after every SteamOS update
#     ./bc250-steamos-setup.sh verify       # checks only
#     ./bc250-steamos-setup.sh help         # list of single stages
#
#  Not covered (do by hand): BIOS, re-imaging, first-boot network fix,
#  toolkit menu choices (8 cores, 38 CU, Mild profile), CoolerControl curve.
# =============================================================================
set -euo pipefail

# ---------------------------------------------------------------- settings ---
WIFI_COUNTRY="PL"
WIFI_REPO="https://github.com/shenmintao/aic8800d80.git"
WIFI_BRANCH="legacy-mcu1"
WIFI_DIR="$HOME/aic8800d80"
WIFI_LOCAL=""          # set by --local <path>: build from that folder, no git
WIFI_ONLINE=0          # --online: post-update downloads the driver from GitHub instead
GOV_REPO="https://aur.archlinux.org/cyan-skillfish-governor-smu.git"
GOV_DIR="$HOME/cyan-skillfish-governor-smu"
GOV_SERVICE="cyan-skillfish-governor-smu.service"
TOOLKIT_REPO="https://github.com/rpf16rj/bc250-steamos-real-toolkit.git"
TOOLKIT_DIR="$HOME/bc250-steamos-real-toolkit"
BACKUP_DIR="$HOME/bc250-backup"
PACMAN_CACHE="$HOME/pacman-cache"
STATE_FILE="$HOME/.bc250-setup-state"
PICO_URL="https://raw.githubusercontent.com/Dkhanas/bc250-power-controller/master/steamos/install.sh"
PICO_DIR="$HOME/bc250-power-controller"   # git clone of the power controller repo (optional)
PICO_LOCAL=""          # --pico-local <path>: install.sh, or the repo folder, to use
PICO_ONLINE=0          # --pico-online: download install.sh from GitHub instead of a local copy
PICO_INSTALLER=""      # chosen by pick_pico
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"   # steamos/ of the repo when run from there
BOOT_MENU="off"       # GRUB menu at startup: off = straight into SteamOS, on = toolkit recovery menu (1 s)
TOOLKIT_MENU_CONF="$HOME/.bc250-toolkit/recovery-menu.conf"   # read by /etc/grub.d/42_bc250-recovery
MIN_FREE_MB=1000      # want this much free on / before big steps
FLOOR_FREE_MB=200     # stop below this

# ----------------------------------------------------------------- helpers ---
c_ok=$'\e[32m'; c_warn=$'\e[33m'; c_err=$'\e[31m'; c_hd=$'\e[1;36m'; c_off=$'\e[0m'
say()  { echo "${c_hd}==> $*${c_off}"; }
ok()   { echo "${c_ok}  ✔ $*${c_off}"; }
warn() { echo "${c_warn}  ! $*${c_off}"; }
die()  { echo "${c_err}  ✘ $*${c_off}" >&2; exit 1; }
ask()  { local a; read -r -p "  ? $* [y/N] " a; [[ "$a" =~ ^[Yy]$ ]]; }
pause(){ read -r -p "  Press Enter to continue..." _; }

done_stage() { grep -qx "$1" "$STATE_FILE" 2>/dev/null; }
mark_done()  { grep -qx "$1" "$STATE_FILE" 2>/dev/null || echo "$1" >> "$STATE_FILE"; }

free_mb() { df -BM --output=avail / | tail -1 | tr -dc '0-9'; }

check_space() {
  local f; f=$(free_mb)
  echo "  System partition: ${f} MB free"
  if (( f < FLOOR_FREE_MB )); then
    die "Less than ${FLOOR_FREE_MB} MB free on /. Run: $0 clean"
  elif (( f < MIN_FREE_MB )); then
    warn "Under ${MIN_FREE_MB} MB free. Cleaning pacman cache..."
    clean_cache
  fi
}

clean_cache() {
  yes | sudo pacman -Scc >/dev/null 2>&1 || true
  rm -rf "${PACMAN_CACHE:?}"/* 2>/dev/null || true
  ok "Cache cleaned, $(free_mb) MB free on /"
}

unlock() { sudo steamos-readonly disable >/dev/null 2>&1 || true; }
lock()   { sudo steamos-readonly enable  >/dev/null 2>&1 || true; ok "System locked (read-only)"; }

kernel_ok() { uname -r | grep -q 'neptune-72'; }

headers_pkg() {
  local k; k=$(pacman -Qqo "/usr/lib/modules/$(uname -r)" 2>/dev/null | head -1 || true)
  [[ -n "$k" ]] && echo "${k}-headers" || echo "linux-neptune-72-headers"
}

preflight() {
  [[ $EUID -ne 0 ]] || die "Run as the normal user (deck), not with sudo."
  [[ -f /etc/os-release ]] && grep -qi steamos /etc/os-release || die "This is not SteamOS."
  sudo -v || die "sudo needs a password. Set one with: passwd"
  ping -c1 -W3 archlinux.org >/dev/null 2>&1 || warn "No internet? Plug in Ethernet or the old dongle."
  mkdir -p "$PACMAN_CACHE" "$BACKUP_DIR"
}

# ------------------------------------------------------------------ stages ---
stage_preview() {
  say "1. Preview channel + update"
  if kernel_ok; then ok "Kernel $(uname -r) already 7.2.x"; mark_done preview; return; fi
  sudo steamos-select-branch preview
  sudo steamos-update || true
  warn "Restart now. Then: Switch to Desktop, double-click BC-250 Setup (or run this script again)."
  ask "Reboot now?" && sudo reboot
  exit 0
}

stage_prep() {
  say "2. Unlock system, pacman keys, build tools, kernel headers"
  kernel_ok || die "Kernel is $(uname -r), not 7.2.x. Run: $0 preview"
  check_space
  unlock
  sudo pacman-key --init
  sudo pacman-key --populate archlinux holo
  local hp; hp=$(headers_pkg)
  echo "  Headers package: $hp"
  sudo pacman -S --needed --noconfirm --cachedir "$PACMAN_CACHE" \
       base-devel git glibc linux-api-headers "$hp"
  [[ -n "$(ls -A "/usr/lib/modules/$(uname -r)/build" 2>/dev/null)" ]] \
       || die "Kernel headers missing in /usr/lib/modules/$(uname -r)/build"
  clean_cache
  ok "Build environment ready"
  mark_done prep
}

# does $1 look like an aic8800d80 driver folder?
wifi_dir_ok() { [[ -d "$1/drivers/aic8800" && -d "$1/fw" && -f "$1/aic.rules" ]]; }

# post-update default: build Wi-Fi from the local folder (the AIC dongle has no driver yet,
# so the network may be down). Missing folder -> ask for a path or permission to download.
pick_wifi_local() {
  (( WIFI_ONLINE )) && return 0
  [[ -n "$WIFI_LOCAL" ]] && return 0
  if wifi_dir_ok "$WIFI_DIR"; then WIFI_LOCAL="$WIFI_DIR"; return 0; fi
  warn "No Wi-Fi driver folder at $WIFI_DIR"
  local a p
  while true; do
    echo "    1) I have it elsewhere - enter the path"
    echo "    2) Download it from GitHub now (needs network: old dongle or Ethernet)"
    echo "    3) Stop here (copy the folder to $WIFI_DIR, then rerun)"
    read -r -p "  ? Choose [1/2/3] " a
    case "$a" in
      1) read -r -p "  ? Path to the aic8800d80 folder: " p
         p="${p/#\~/$HOME}"; p="${p%/}"
         if [[ -n "$p" ]] && wifi_dir_ok "$p"; then WIFI_LOCAL="$(cd "$p" && pwd)"; return 0; fi
         warn "Not an aic8800d80 folder (needs drivers/aic8800, fw/, aic.rules): ${p:-<empty>}" ;;
      2) if [[ -e "$WIFI_DIR" && ! -d "$WIFI_DIR/.git" ]]; then
           WIFI_DIR="$WIFI_DIR-$(date +%Y%m%d-%H%M)"
           warn "Something else is at the default path; downloading into $WIFI_DIR"
         fi
         return 0 ;;
      3) die "Stopped. Put the driver folder at $WIFI_DIR (or rerun with --local <path>)" ;;
      *) warn "Type 1, 2 or 3" ;;
    esac
  done
}

stage_wifi() {
  say "3. AIC8800D80 Wi-Fi/BT driver (branch $WIFI_BRANCH)"
  check_space
  unlock
  if [[ -n "$WIFI_LOCAL" ]]; then
    # --local: use a folder cloned before, no network, no git changes
    WIFI_DIR="${WIFI_LOCAL%/}"
    wifi_dir_ok "$WIFI_DIR" \
      || die "--local $WIFI_DIR: not an aic8800d80 folder (needs drivers/aic8800, fw/, aic.rules)"
    if [[ -d "$WIFI_DIR/.git" ]]; then
      local br; br=$(git -C "$WIFI_DIR" rev-parse --abbrev-ref HEAD 2>/dev/null || echo "?")
      [[ "$br" == "$WIFI_BRANCH" ]] \
        || die "--local $WIFI_DIR is on branch '$br', not $WIFI_BRANCH (main breaks Bluetooth). Fix: git -C $WIFI_DIR checkout $WIFI_BRANCH"
      ok "Using local driver $WIFI_DIR (branch $br, $(git -C "$WIFI_DIR" log -1 --format=%h 2>/dev/null || echo '?')), no git pull"
    else
      warn "Using local driver $WIFI_DIR (not a git folder: can't check it's $WIFI_BRANCH)"
    fi
  elif [[ -d "$WIFI_DIR/.git" ]]; then
    git -C "$WIFI_DIR" fetch --all --quiet
    git -C "$WIFI_DIR" checkout "$WIFI_BRANCH"
    git -C "$WIFI_DIR" pull --quiet || true
  else
    git clone "$WIFI_REPO" "$WIFI_DIR"
    git -C "$WIFI_DIR" checkout "$WIFI_BRANCH"
  fi
  if [[ -z "$WIFI_LOCAL" ]]; then
    [[ "$(git -C "$WIFI_DIR" rev-parse --abbrev-ref HEAD)" == "$WIFI_BRANCH" ]] \
         || die "Not on $WIFI_BRANCH (main branch breaks Bluetooth)"
  fi
  sudo rm -rf /lib/firmware/aic8800*
  sudo cp -r "$WIFI_DIR"/fw/aic8800* /lib/firmware/
  sudo cp "$WIFI_DIR/aic.rules" /usr/lib/udev/rules.d/
  ( cd "$WIFI_DIR/drivers/aic8800" && make clean && make && sudo make install )
  sudo modprobe aic8800_fdrv || warn "modprobe failed - reboot with the dongle plugged in"
  sudo steamos-wifi-set-backend wpa_supplicant || true
  sudo iw reg set "$WIFI_COUNTRY" || true
  clean_cache
  ok "Wi-Fi driver installed. After reboot: plug AIC dongle, connect to the 5 GHz network, unplug old dongle."
  mark_done wifi
}

stage_governor() {
  say "4. GPU governor (built in home, installed from package)"
  check_space
  unlock
  local pkg
  # shellcheck disable=SC2010
  pkg=$(ls -t "$BACKUP_DIR"/cyan-skillfish-governor-smu-*.pkg.tar.zst 2>/dev/null | grep -v -- '-debug-' | head -1 || true)
  if [[ -n "$pkg" && "${1:-}" != "--rebuild" ]]; then
    echo "  Using backup package: $(basename "$pkg")"
  else
    if ! command -v cargo >/dev/null 2>&1; then
      [[ -f "$HOME/.cargo/env" ]] || curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs \
           | sh -s -- -y --profile minimal
      # shellcheck disable=SC1091
      source "$HOME/.cargo/env"
    fi
    if [[ -d "$GOV_DIR/.git" ]]; then git -C "$GOV_DIR" pull --quiet || true
    else git clone "$GOV_REPO" "$GOV_DIR"; fi
    ( cd "$GOV_DIR" && rm -f ./*.pkg.tar.zst && CARGO_BUILD_JOBS=2 makepkg -d --noconfirm ) || {
      warn "Build failed - installing glibc/linux-api-headers and retrying"
      sudo pacman -S --needed --noconfirm --cachedir "$PACMAN_CACHE" glibc linux-api-headers
      ( cd "$GOV_DIR" && CARGO_BUILD_JOBS=2 makepkg -d --noconfirm )
    }
    # shellcheck disable=SC2010
    pkg=$(ls -t "$GOV_DIR"/*.pkg.tar.zst | grep -v -- '-debug-' | head -1)
    cp "$pkg" "$BACKUP_DIR/"
    ok "Package backed up to $BACKUP_DIR"
  fi
  sudo pacman -U --noconfirm "$pkg"
  sudo systemctl enable --now "$GOV_SERVICE"
  systemctl is-active --quiet "$GOV_SERVICE" && ok "Governor active" || die "Governor not running"
  clean_cache
  mark_done governor
}

stage_toolkit() {
  say "5. rpf16rj toolkit (Install All)"
  check_space
  unlock
  if [[ -d "$TOOLKIT_DIR/.git" ]]; then git -C "$TOOLKIT_DIR" pull --quiet || true
  else git clone "$TOOLKIT_REPO" "$TOOLKIT_DIR"; fi
  cat <<'EOF'

  Answers for the toolkit prompts:
    Reinstall GPU governor ............ N  (already installed)
    --audio --no-ss --gfx1013 ......... keep
    --dsc / HDMI 2.1 PCON ............. y with DP->HDMI adapter, N with native DP
    cs_legacy_8core_metrics=1 ......... y  (stock P3.00 BIOS)
    hdmi_hpd_debounce_delay_ms=1500 ... y for TV over HDMI, N for DP monitor
    AC-3 audio test fails ............. skip; later menu 13R (revert AC-3)
    CoolerControl desktop GUI ......... skip (use https://localhost:11987)
    Your tuning: 8-core unlock, CU manager 38 CU + service, profile "Mild (undervolt)"

  If it starts compiling, watch space in a 2nd tab:  df -h /
  Below ~200 MB: Ctrl+C, then  ./bc250-steamos-setup.sh clean  and rerun.
  When it asks to reboot: reboot, then run this script again.

EOF
  pause
  ( cd "$TOOLKIT_DIR" && sudo ./start.sh )
  clean_cache
  if ask "Did Install All finish (no more reboots/steps pending)?"; then mark_done toolkit
  else warn "Rerun '$0 all' after the reboot to continue the toolkit."; exit 0; fi
}

GOV_CFG="/etc/cyan-skillfish-governor-smu/config.toml"
GOV_BASE="$BACKUP_DIR/governor-strong.toml"     # original toolkit Strong table
GOV_CUSTOM="$BACKUP_DIR/governor-custom.toml"   # your tuned table (re-applied after updates)

# gov_table <cfg>: print the table, plus the undervolt vs. the saved Strong table if there is one
gov_table() {
  python3 - "$1" "$GOV_BASE" <<'PYEOF'
import os,re,sys
PT=r"frequency\s*=\s*(\d+)\s*\n\s*voltage\s*=\s*(\d+)"
s=open(sys.argv[1]).read()
mx=re.search(r"\[frequency-range\][^\[]*max\s*=\s*(\d+)",s)
pts=re.findall(PT,s)
print("  max", mx.group(1) if mx else "?", "MHz | " + "  ".join(f"{f}@{v}mV" for f,v in pts))
if pts and os.path.isfile(sys.argv[2]):
    base={int(f):int(v) for f,v in re.findall(PT,open(sys.argv[2]).read())}
    f,v=max((int(f),int(v)) for f,v in pts)
    if f in base:
        d=base[f]-v
        what=f"uv {d}" if d>0 else ("uv 0 (plain Strong)" if d==0 else f"{-d} mV ABOVE Strong")
        print(f"  Undervolt: {what}  ({f} MHz: {v} mV, Strong {base[f]} mV)")
    else:
        print(f"  Undervolt: ? (Strong table has no {f} MHz point)")
PYEOF
}

# uv <mV>: Strong table minus <mV> on all points >= 1000 MHz (500 MHz stays >= 700 mV)
stage_uv() {
  local off="${1:-}"
  [[ "$off" =~ ^[0-9]+$ ]] || die "Usage: $0 uv <mV>   e.g. $0 uv 25   (0 = back to plain Strong)"
  (( off <= 100 )) || die "More than 100 mV is not sensible on this chip."
  if [[ ! -f "$GOV_BASE" ]]; then
    grep -qE 'max\s*=\s*1850' "$GOV_CFG" \
      || die "Select Strong in the toolkit first (Performance Profiles -> 5), then rerun."
    sudo cp "$GOV_CFG" "$GOV_BASE"; sudo chown "$USER": "$GOV_BASE"
    ok "Saved toolkit Strong table as $GOV_BASE"
  fi
  python3 - "$off" "$GOV_BASE" > "$GOV_CUSTOM" <<'PYEOF'
import re,sys
off=int(sys.argv[1]); s=open(sys.argv[2]).read()
def fix(m):
    f,v=int(m.group(1)),int(m.group(2))
    return f"frequency = {f}\nvoltage = {v if f < 1000 else max(700, v-off)}"
print(re.sub(r"frequency\s*=\s*(\d+)\s*\n\s*voltage\s*=\s*(\d+)",fix,s),end="")
PYEOF
  stage_gpu
  if (( off == 0 )); then ok "Plain Strong active"; else ok "Strong undervolt -${off} mV active"; fi
  cat <<'EOF'
  Test: Superposition 1080p Extreme (~4600) + 30 min game, no green flashes/artifacts/freezes.
  Stable -> try a bigger value.  Problem -> go back to the last stable value.
EOF
}

# gpu: put your saved table back (after Install All / toolkit profile change / update)
stage_gpu() {
  [[ -f "$GOV_CUSTOM" ]] || { warn "No custom GPU table saved (create one with: $0 uv 25)"; return 0; }
  sudo cp "$GOV_CUSTOM" "$GOV_CFG"
  sudo systemctl restart "$GOV_SERVICE"
  systemctl is-active --quiet "$GOV_SERVICE" || die "Governor did not start - restore: sudo cp $GOV_BASE $GOV_CFG"
  ok "Custom GPU table applied:"; gov_table "$GOV_CFG"
}

# ---- Pico power controller: SteamOS side (power key, log port, bc250 command, SSH keep-awake, monitor)
# Everything lives in the repo's steamos/install.sh. Local copy by default (after an update
# the network may be down): the one next to this script first; --pico-local <path> picks one,
# --pico-online takes GitHub's.
pico_ok() { [[ -f "$1" ]] && grep -q 'do_check()' "$1" 2>/dev/null; }

pick_pico() {
  PICO_INSTALLER=""
  if (( PICO_ONLINE )); then
    local tmp="$HOME/.cache/bc250-install.sh"
    mkdir -p "$HOME/.cache"
    say "Power controller: downloading install.sh from GitHub"
    if curl -fsSL --max-time 30 "$PICO_URL" -o "$tmp" && pico_ok "$tmp"; then
      PICO_INSTALLER="$tmp"; ok "Using the GitHub version"; return 0
    fi
    warn "Download failed (network?) - trying a local copy instead"
  fi
  if [[ -n "$PICO_LOCAL" ]]; then
    local p="$PICO_LOCAL"
    [[ -d "$p" && -f "$p/steamos/install.sh" ]] && p="$p/steamos/install.sh"
    [[ -d "$p" && -f "$p/install.sh" ]] && p="$p/install.sh"
    pico_ok "$p" || die "--pico-local $PICO_LOCAL: no power-controller install.sh there"
    PICO_INSTALLER="$p"; ok "Using $p"; return 0
  fi
  local c
  for c in "$SCRIPT_DIR/install.sh" "$PICO_DIR/steamos/install.sh" /etc/bc250/install.sh; do
    if pico_ok "$c"; then PICO_INSTALLER="$c"; ok "Power controller: using $c"; return 0; fi
  done
  warn "No local power-controller install.sh ($SCRIPT_DIR, $PICO_DIR/steamos, /etc/bc250)"
  local a p
  while true; do
    echo "    1) I have it elsewhere - enter the path (install.sh or the repo folder)"
    echo "    2) Download it from GitHub now (needs network)"
    echo "    3) Skip the power controller for now"
    read -r -p "  ? Choose [1/2/3] " a
    case "$a" in
      1) read -r -p "  ? Path: " p
         p="${p/#\~/$HOME}"; p="${p%/}"
         [[ -d "$p" && -f "$p/steamos/install.sh" ]] && p="$p/steamos/install.sh"
         [[ -d "$p" && -f "$p/install.sh" ]] && p="$p/install.sh"
         if pico_ok "$p"; then PICO_INSTALLER="$p"; return 0; fi
         warn "Not the power-controller install.sh: ${p:-<empty>}" ;;
      2) PICO_ONLINE=1; pick_pico; return $? ;;
      3) warn "Skipped: the case button may not shut down. Later: $0 pico"; return 1 ;;
      *) ;;
    esac
  done
}

stage_pico() {
  say "Power controller (Pico): power key, log port, bc250 command, SSH keep-awake, monitor"
  pick_pico || return 0
  sudo bash "$PICO_INSTALLER"
  # no extra copies in $HOME: the repo clone is the source, install.sh keeps its own in /etc/bc250
  [[ -f "$BACKUP_DIR/install.sh" ]] && rm -f "$BACKUP_DIR/install.sh" && ok "Removed old copy $BACKUP_DIR/install.sh"
  return 0
}

grub_cfg() { [[ -f /boot/grub/grub.cfg ]] && echo /boot/grub/grub.cfg || echo /efi/EFI/steamos/grub.cfg; }

# GRUB menu at startup. SteamOS hides it (/etc/default/grub: timeout 0, hidden), but the toolkit's
# /etc/grub.d/42_bc250-recovery shows it for BC250_TIMEOUT s when BC250_MENU=on in its prefs file.
# The toolkit's Install All (post-update) can bring it back, so finish sets it again.
stage_bootmenu() {
  local want="${1:-$BOOT_MENU}" conf="$TOOLKIT_MENU_CONF" cfg changed=0
  [[ "$want" == on || "$want" == off ]] || die "Usage: $0 bootmenu on|off"
  say "Boot menu (GRUB) at startup: $want"
  if [[ ! -f /etc/grub.d/42_bc250-recovery ]]; then
    ok "No toolkit recovery menu - SteamOS default (hidden) applies"; return 0
  fi
  if sudo test -f "$conf"; then
    if ! sudo grep -qx "BC250_MENU=$want" "$conf"; then
      if sudo grep -q '^BC250_MENU=' "$conf"; then
        sudo sed -i "s/^BC250_MENU=.*/BC250_MENU=$want/" "$conf"
      else
        echo "BC250_MENU=$want" | sudo tee -a "$conf" >/dev/null
      fi
      changed=1
    fi
  else
    sudo mkdir -p "$(dirname "$conf")"
    printf '# BC-250 recovery menu prefs - parsed by the grub.d script at grub-mkconfig time.\nBC250_MENU=%s\nBC250_TIMEOUT=1\n' \
      "$want" | sudo tee "$conf" >/dev/null
    changed=1
  fi
  # rebuild also when the prefs are right but the boot config was made with the old setting
  cfg=$(grub_cfg)
  if [[ "$want" == off ]] && sudo grep -q 'timeout_style=menu' "$cfg" 2>/dev/null; then changed=1; fi
  if [[ "$want" == on ]] && ! sudo grep -q 'timeout_style=menu' "$cfg" 2>/dev/null; then changed=1; fi
  if (( ! changed )); then ok "Boot menu already $want"; return 0; fi
  if sudo update-grub >/dev/null 2>&1; then
    ok "Boot menu $want (boot config rebuilt)"
    [[ "$want" == off ]] && echo "  Recovery entries are still there, just hidden. Show them again: $0 bootmenu on"
  else
    warn "update-grub failed - run: sudo update-grub"
  fi
  return 0
}

stage_finish() {
  say "6. Sleep block, power key, audio, boot menu, lock"
  unlock
  sudo systemctl mask sleep.target suspend.target hibernate.target hybrid-sleep.target
  ok "Sleep/suspend/hibernate masked (sleep froze the board)"
  stage_bootmenu
  stage_pico
  local card
  card=$(pactl list cards short 2>/dev/null | awk '/pci-0000_01_00\.1/{print $2; exit}' || true)
  if [[ -n "$card" ]]; then
    if ask "No AV receiver/soundbar? Switch audio to plain stereo (fixes ticking)?"; then
      pactl set-card-profile "$card" output:hdmi-stereo && ok "Audio set to stereo"
      warn "Also run toolkit menu 13R once so AC-3 doesn't come back."
    fi
  else
    warn "GPU audio card not found (check after reboot: pactl list cards short)"
  fi
  lock
  cat <<'EOF'

  Still by hand:
    - Game Mode -> Settings -> Power: auto-suspend = Never
    - CoolerControl (https://localhost:11987): both nct6686 fans on one Graph profile,
      source = 8 s average of CPU Tctl, quiet curve for Strong + uv 50:
        50°C 22% | 60°C 28% | 65°C 38% | 75°C 50% | 80°C 56% | 85°C 75% | 88°C 100%
    - Test the case button (short press) in Desktop Mode and Game Mode
    - Power controller check any time: bc250 check
    - Temperatures / stutters after a game: bc250 report 2 load, bc250 stutters 2
EOF
  mark_done finish
}

stage_verify() {
  say "Verification"
  local k; k=$(uname -r)
  kernel_ok && ok "Kernel $k" || warn "Kernel $k (expected neptune-72)"
  local f; f=$(free_mb); (( f > FLOOR_FREE_MB )) && ok "/ free: ${f} MB" || warn "/ free: ${f} MB"
  systemctl is-active --quiet "$GOV_SERVICE" && ok "Governor active" || warn "Governor NOT active"
  [[ -f "$GOV_CFG" ]] && gov_table "$GOV_CFG"
  if [[ -f "$GOV_CUSTOM" ]]; then
    cmp -s "$GOV_CUSTOM" "$GOV_CFG" && ok "Custom GPU table in use" \
      || warn "Custom GPU table NOT in use (toolkit reset it?) - fix: $0 gpu"
  fi
  local gpu; gpu=$(vulkaninfo --summary 2>/dev/null | grep -m1 deviceName | sed 's/.*= *//' || true)
  [[ "$gpu" == *RADV* ]] && ok "Vulkan: $gpu" || warn "Vulkan: ${gpu:-not found} (expected RADV)"
  local clocks; clocks=$(cat /sys/class/drm/card*/device/pp_dpm_sclk 2>/dev/null | wc -l || echo 0)
  (( clocks > 1 )) && ok "GPU clock levels: $clocks" || warn "GPU clock fixed? ($clocks levels)"
  local n; n=$(nproc); [[ "$n" == 16 ]] && ok "CPU threads: 16 (8 cores)" || warn "CPU threads: $n (expected 16)"
  if [[ -x "$TOOLKIT_DIR/bc250-cu-live-manager.sh" ]]; then
    echo "  CU status (expect 38/40):"
    ( cd "$TOOLKIT_DIR" && sudo ./bc250-cu-live-manager.sh status 2>/dev/null | grep -iE '[0-9]+ */ *40' | head -3 ) || true
  fi
  echo "  Memory: $(free -h | awk '/Mem:/{print $2}') total (expect ~15-16G)"
  if ip link show wlan0 >/dev/null 2>&1; then
    local fr; fr=$(iw dev wlan0 link 2>/dev/null | awk '/freq/{print $2; exit}' || true)
    [[ "$fr" == 5* ]] && ok "Wi-Fi on 5 GHz ($fr MHz)" || warn "Wi-Fi freq: ${fr:-not connected} (want 5 GHz)"
  else warn "wlan0 missing (rebuild Wi-Fi: $0 wifi)"; fi
  bluetoothctl list 2>/dev/null | grep -q Controller && ok "Bluetooth controller present" || warn "No Bluetooth controller"
  [[ "$(systemctl is-enabled sleep.target 2>/dev/null || true)" == masked ]] && ok "Sleep masked" || warn "Sleep not masked"
  if [[ -f /etc/grub.d/42_bc250-recovery ]]; then
    local bm; bm=$(sudo grep -q 'timeout_style=menu' "$(grub_cfg)" 2>/dev/null && echo on || echo off)
    [[ "$bm" == "$BOOT_MENU" ]] && ok "Boot menu $bm" || warn "Boot menu $bm (want $BOOT_MENU - fix: $0 bootmenu $BOOT_MENU)"
  fi
  local pk; pk=$(busctl get-property org.freedesktop.login1 /org/freedesktop/login1 org.freedesktop.login1.Manager HandlePowerKey 2>/dev/null || true)
  [[ "$pk" == *poweroff* ]] && ok "logind power key = poweroff" || warn "logind power key: ${pk:-unknown}"
  if [[ -f /etc/bc250/install.sh ]]; then
    sudo bash /etc/bc250/install.sh check || true
  else
    warn "Power controller SteamOS side not installed (fix: $0 pico)"
  fi
  sensors 2>/dev/null | grep -iE 'edge|Tctl|fan' || true
  echo "  Also check: idle 60-70 W at the wall, sound over DP, 30 min game without green dots."
}

post_update() {
  say "After SteamOS update - plug in the OLD dongle or Ethernet first"
  pause
  preflight
  stage_prep
  pick_wifi_local
  stage_wifi
  stage_governor
  say "Toolkit: run Install All again (governor N)"
  stage_toolkit
  say "Re-apply your custom GPU table (Install All resets the profile)"
  stage_gpu
  stage_finish
  stage_verify
}

run_all() {
  preflight
  done_stage preview  || stage_preview
  done_stage prep     || stage_prep
  done_stage wifi     || stage_wifi
  done_stage governor || stage_governor
  done_stage toolkit  || stage_toolkit
  done_stage finish   || stage_finish
  stage_verify
  say "All done. Back up ~/bc250-backup off the board."
}

usage() {
  cat <<EOF
Usage: $0 <command> [--local <path>]
  all            fresh install, resumable (rerun after every reboot)
  post-update    after each SteamOS update (Wi-Fi, governor, toolkit, finish, verify)
                 Wi-Fi is built from ~/aic8800d80 by default (no git); --online downloads it instead
  verify         checks only
  preview | prep | wifi | governor [--rebuild] | toolkit | finish | pico   single stage
                 (pico = power controller: power key, log port, bc250 command, SSH keep-awake,
                  monitor (bc250 temps / report / stutters); powerkey does the same)
  uv <mV>        Strong with undervolt, e.g. uv 25 (saved, re-applied after updates; uv 0 = plain Strong)
  gpu            re-apply your saved GPU table
  bootmenu on|off  show / hide the GRUB menu at startup (default: $BOOT_MENU; finish and
                 post-update set it to that again, the toolkit's Install All can turn it back on)
  clean         clear pacman cache, show free space
  reset          forget progress (state file)

  --local <path> Wi-Fi: build the AIC driver from a folder you cloned before (no git clone/pull).
                 Works with wifi, all and post-update, e.g.  $0 wifi --local ~/aic8800d80
  --online       post-update: download/update the driver from GitHub instead of the local folder

  Power controller (pico / finish / all / post-update) uses a local install.sh by default:
  next to this script ($SCRIPT_DIR), then $PICO_DIR/steamos, then /etc/bc250 (asks if none).
  --pico-local <path>  use this install.sh, or the repo folder it is in
  --pico-online        download the latest install.sh from GitHub
EOF
}

# global options (anywhere on the line)
args=()
while (( $# )); do
  case "$1" in
    --local)   [[ -n "${2:-}" ]] || die "Usage: --local <path to aic8800d80 folder>"
               WIFI_LOCAL="$2"; shift 2 ;;
    --local=*) WIFI_LOCAL="${1#*=}"; shift ;;
    --online)  WIFI_ONLINE=1; shift ;;
    --pico-local)   [[ -n "${2:-}" ]] || die "Usage: --pico-local <install.sh or repo folder>"
                    PICO_LOCAL="${2/#\~/$HOME}"; shift 2 ;;
    --pico-local=*) PICO_LOCAL="${1#*=}"; PICO_LOCAL="${PICO_LOCAL/#\~/$HOME}"; shift ;;
    --pico-online)  PICO_ONLINE=1; shift ;;
    *)         args+=("$1"); shift ;;
  esac
done
set -- "${args[@]+"${args[@]}"}"
if [[ -n "$WIFI_LOCAL" ]]; then
  WIFI_LOCAL="${WIFI_LOCAL/#\~/$HOME}"
  [[ -d "$WIFI_LOCAL" ]] || die "--local: folder not found: $WIFI_LOCAL"
  WIFI_LOCAL="$(cd "$WIFI_LOCAL" && pwd)"
fi

case "${1:-help}" in
  all)          run_all ;;
  post-update)  post_update ;;
  verify)       stage_verify ;;
  preview)      preflight; stage_preview ;;
  prep)         preflight; stage_prep ;;
  wifi)         preflight; stage_wifi ;;
  governor)     preflight; stage_governor "${2:-}" ;;
  toolkit)      preflight; stage_toolkit ;;
  finish)       preflight; stage_finish ;;
  pico|powerkey) preflight; stage_pico ;;
  uv)           preflight; stage_uv "${2:-}" ;;
  gpu)          preflight; stage_gpu ;;
  bootmenu)     preflight; unlock; stage_bootmenu "${2:-$BOOT_MENU}"; lock ;;
  clean)        clean_cache ;;
  reset)        rm -f "$STATE_FILE"; ok "Progress reset" ;;
  *)            usage ;;
esac
