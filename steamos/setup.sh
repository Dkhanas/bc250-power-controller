#!/bin/bash
# BC-250 Setup: the one thing to start, for everything. Double-click "BC-250 Setup" (steamos/BC-250-Setup.desktop), or run it in
# a terminal as your normal user. It looks at the console, suggests what to do, and can be started again at any time (after a
# restart it goes on where it was).
REPO="${BC250_REPO_URL:-https://github.com/Dkhanas/bc250-power-controller}"
HOME_DIR="$HOME/.local/share/bc250"   # our copy of the repo, replaced at every start
DESKTOP="$(xdg-user-dir DESKTOP 2>/dev/null || echo "$HOME/Desktop")"
STATE="$HOME/.bc250-setup-state"      # progress of bc250-steamos-setup.sh
GOV=cyan-skillfish-governor-smu.service
b=$'\e[1m'; n=$'\e[0m'
stop() { echo; echo "$*"; exit 1; }

[ "$(id -u)" != 0 ] || stop "Start it as your normal user, without sudo."
echo "${b}BC-250 Setup${n}"; echo

# ---- password: sudo needs one, SteamOS comes without
if [ "$(passwd -S 2>/dev/null | awk '{ print $2 }')" = NP ]; then
    echo "First choose a password for this console. You type it blind (nothing shows), twice."
    until passwd; do echo "Once more:"; done
    echo
fi
echo "Type the console's password if asked (nothing shows while you type)."
sudo -v || stop "That password didn't work. Start again."

# ---- files: this folder if it is a copy of the repo, else the newest release (before the first one: master)
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [ ! -f "$here/decky/main.py" ]; then
    echo "Downloading ..."
    tag="$(curl -fsSLI -m 30 -o /dev/null -w '%{url_effective}' "$REPO/releases/latest")" ||
        stop "No internet connection. Connect the console (cable or Wi-Fi) and start again."
    tag="${tag##*/}"
    get() {
        rm -rf "$HOME_DIR.new"; mkdir -p "$HOME_DIR.new"
        curl -fsSL "$REPO/archive/refs/$1.tar.gz" | tar xz -C "$HOME_DIR.new" --strip-components=1 && [ -f "$HOME_DIR.new/steamos/setup.sh" ]
    }
    if [[ "$tag" == v* ]] && get "tags/$tag"; then
        # the Pico's firmware is built by GitHub and comes with the release
        mkdir -p "$HOME_DIR.new/firmware/release"
        curl -fsSL -o "$HOME_DIR.new/firmware/release/bc250_power_$tag.uf2" "$REPO/releases/download/$tag/bc250_power_$tag.uf2" ||
            echo "(The Pico's firmware didn't download: the Update button brings it later.)"
    else
        get heads/master || stop "The download broke off. Start again."
    fi
    rm -rf "$HOME_DIR"; mv "$HOME_DIR.new" "$HOME_DIR"
    here="$HOME_DIR/steamos"
fi
if [ -d "$DESKTOP" ]; then install -m 755 "$here/BC-250-Setup.desktop" "$DESKTOP/BC-250-Setup.desktop"; fi

# ---- what does this console need?
stage() { grep -qx "$1" "$STATE" 2>/dev/null; }
choice=1
if grep -qi steamos /etc/os-release; then
    working=0; systemctl is-active --quiet "$GOV" && working=1
    if [ -f "$STATE" ] && ! stage finish; then choice=2                   # stopped half way (restart)
    elif stage finish && [ "$working" = 0 ]; then choice=3               # was complete: a SteamOS update removed the drivers
    elif [ "$working" = 0 ]; then choice=2                               # fresh SteamOS
    fi
    mark() { if [ "$choice" = "$1" ]; then echo "   <- suggested"; fi; }
    echo
    echo "What do you want to do?"
    echo "  ${b}1${n}  Power button, controllers and phone page (the Pico)$(mark 1)"
    echo "  ${b}2${n}  Everything from scratch: drivers, graphics and 1$(mark 2)"
    echo "  ${b}3${n}  Repair after a SteamOS update$(mark 3)"
    while true; do
        read -r -p "Press Enter for the suggestion, or type 1, 2 or 3: " a || a=""
        case "$a" in "") break ;; 1|2|3) choice="$a"; break ;; esac
    done
fi

# ---- Decky: the BC-250 panel in Game Mode
if [ ! -d "$HOME/homebrew/plugins" ] && command -v steam >/dev/null; then
    read -r -p "Install Decky too? It adds the BC-250 panel to Game Mode. [Y/n] " a || a=n
    if [[ ! "$a" =~ ^[Nn] ]]; then
        curl -fsSL https://github.com/SteamDeckHomebrew/decky-installer/releases/latest/download/install_release.sh | sh ||
            echo "Decky wasn't installed. The rest goes on; start BC-250 Setup again to retry."
    fi
fi

echo
case "$choice" in
    1) sudo bash "$here/install.sh" ;;
    2) if stage finish; then rm -f "$STATE"; fi   # really from the start
       bash "$here/bc250-steamos-setup.sh" all --pico-local "$here" ;;
    3) bash "$here/bc250-steamos-setup.sh" post-update --pico-local "$here" ;;
esac
rc=$?
echo
if [ "$rc" = 0 ]; then echo "${b}Finished.${n} If it asked for a restart: afterwards double-click BC-250 Setup again."
else echo "${b}It stopped early.${n} Read the last lines above, then double-click BC-250 Setup again."; fi
exit "$rc"
