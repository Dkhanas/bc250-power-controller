#!/bin/bash
# BC-250: installs the newest release from GitHub (or, set to Testing in the Decky panel, the newest test build of the dev branch): the console side right away, the Pico's firmware follows over USB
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
CHANNEL="${BC250_CHANNEL_FILE:-/var/lib/bc250-page/channel}"   # set in the Decky panel: "dev" = testing
API="${BC250_API_URL:-https://api.github.com/repos/${REPO#https://github.com/}}"
if [ "$(cat "$CHANNEL" 2>/dev/null)" = dev ]; then
    # the newest test build of the dev branch: the pre-release "dev-build", its tag = the commit it was built from
    tag=dev-build
    sha="$(curl -fsSL -m 30 -H "User-Agent: bc250" "$API/git/ref/tags/$tag" | grep -o '"sha": *"[0-9a-f]\{40\}"' | head -n1 | grep -o '[0-9a-f]\{40\}')" ||
        fail "No test build on GitHub yet, or no internet connection."
    fw="$(curl -fsSL -m 30 -H "User-Agent: bc250" "$API/releases/tags/$tag" | grep -o '"name": *"bc250_power_v[^"]*\.uf2"' | head -n1 | grep -o 'bc250_power_v[^"]*\.uf2')" ||
        fail "The test build has no firmware file. Try again later."
    ref="$sha"
    export BC250_SOURCE="$sha"
else
    tag="$(curl -fsSLI -m 30 -o /dev/null -w '%{url_effective}' "$REPO/releases/latest")" || fail "No internet connection. Try again later."
    tag="${tag##*/}"
    [[ "$tag" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "There is no release to install."
    fw="bc250_power_$tag.uf2"
    ref="refs/tags/$tag"
    export BC250_SOURCE="$tag"
fi
curl -fsSL -m 600 "$REPO/archive/$ref.tar.gz" | tar xz -C "$dir" --strip-components=1 || fail "The download broke off. Try again."
# the Pico's firmware is built by GitHub and comes with the release, not in the source (install.sh takes it from firmware/release)
mkdir -p "$dir/firmware/release"
curl -fsSL -m 300 -o "$dir/firmware/release/$fw" "$REPO/releases/download/$tag/$fw" || fail "The download broke off. Try again."
# Only what changed: the Pico's firmware goes to /etc/bc250, and the bc250-page service sends it to the Pico only if it is a
# different one. The Pico goes first: installing the console part (install.sh) restarts the services and reloads the Decky panel.
D="${BC250_ETC:-/etc/bc250}"
PAGE="${BC250_PAGE_SOCKET:-/run/bc250-page/sock}"
page() { curl -s -m 8 --unix-socket "$PAGE" http://bc250/local/update 2>/dev/null; }
field() { python3 -c 'import json,sys; v=json.load(sys.stdin).get(sys.argv[1]); print("" if v is None else str(v).lower())' "$1" 2>/dev/null; }
want="$(basename "$fw" .uf2 | sed 's/^bc250_power_//')"
s="$(page)"
pico_part="$(field pico_part <<< "$s")"
[ -n "$(field pico <<< "$s")" ] || pico_part=false   # the Pico isn't there now: nothing to wait for
put_firmware() {
    install -m 644 "$dir/firmware/release/$fw" "$D/firmware.uf2.new" && mv "$D/firmware.uf2.new" "$D/firmware.uf2" &&
        echo "$want" > "$D/version" && echo "$BC250_SOURCE" > "$D/source" && chmod 644 "$D/version" "$D/source"
}
if [ -f "$D/version" ] && [ -f "$D/firmware.uf2" ]; then   # installed before: the Pico can go first
    tell "pico"
    put_firmware || fail "The installation failed. Run BC-250 Setup in Desktop Mode."
    if [ "$pico_part" = true ]; then
        for _ in $(seq 150); do   # up to 5 minutes: the Pico runs it, or it will finish at the next switch-off, or it failed
            s="$(page)"
            [ "$(field pico <<< "$s")" = "$want" ] && [ "$(field phase <<< "$s")" = 3 ] && break   # runs it, the service is done
            case "$(field step <<< "$s")" in ready|error) break ;; esac
            sleep 2
        done
    fi
fi
if [ "$(bash "$dir/steamos/install.sh" --hash)" != "$(cat "$D/steamos-hash" 2>/dev/null)" ]; then
    tell "Installing the console part…"
    bash "$dir/steamos/install.sh" </dev/null 9>&- || fail "The installation failed. Run BC-250 Setup in Desktop Mode."
fi
tell "done"
