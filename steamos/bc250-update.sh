#!/bin/bash
# BC-250: installs the newest release from GitHub: the console side right away, the Pico's firmware follows over USB
# (bc250-page service). Started by the socket /run/bc250-update.sock (only the console's own user can open it): the Update
# button in the Decky panel, or `bc250 update`. Runs as root. Installed by steamos/install.sh.
REPO="${BC250_REPO_URL:-https://github.com/Dkhanas/bc250-power-controller}"
STATUS="${BC250_UPDATE_STATUS:-/run/bc250-update/status}"   # one line for the panel: what is going on / done / error TEXT
mkdir -p "$(dirname "$STATUS")"
exec 9>"$STATUS.lock"
echo ok   # answers the one who asked
flock -n 9 || exit 0   # already running
exec >&2
tell() { echo "$*" > "$STATUS.new"; chmod 644 "$STATUS.new"; mv "$STATUS.new" "$STATUS"; echo "$*"; }
fail() { tell "error $*"; exit 1; }
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT
tell "Downloading the update…"
tag="$(curl -fsSLI -m 30 -o /dev/null -w '%{url_effective}' "$REPO/releases/latest")" || fail "No internet connection. Try again later."
tag="${tag##*/}"
[[ "$tag" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "There is no release to install."
curl -fsSL -m 600 "$REPO/archive/refs/tags/$tag.tar.gz" | tar xz -C "$dir" --strip-components=1 || fail "The download broke off. Try again."
[ -f "$dir/steamos/install.sh" ] || fail "The download isn't complete. Try again."
tell "Installing…"
bash "$dir/steamos/install.sh" </dev/null 9>&- || fail "The installation failed. Run BC-250 Setup in Desktop Mode."
tell "done"
