# Console side: one-time setup (SteamOS, Bazzite, CachyOS ...)

**Easiest:** download [BC-250 Setup](https://github.com/Dkhanas/bc250-power-controller/releases/latest/download/BC-250-Setup.desktop)
on the console (Desktop Mode) and double-click it. It asks for what it needs and suggests one of:

| | For |
|---|---|
| 1 Power button, controllers and phone page | a console that already works; also to update |
| 2 Everything from scratch | a freshly installed SteamOS: runs `bc250-steamos-setup.sh all`, goes on after each restart |
| 3 Repair after a SteamOS update | runs `bc250-steamos-setup.sh post-update` |

For 2 and 3 the console needs a cable or an old Wi-Fi stick, because the driver for its own Wi-Fi isn't there yet. The graphics
toolkit still asks its own questions; the answers are shown.

**Or one command** for number 1, in Konsole or over SSH:
```
curl -fsSL https://raw.githubusercontent.com/Dkhanas/bc250-power-controller/master/steamos/install.sh | sudo bash
```
The last line says if everything works, or what to do.

## Updates
**Update** in the Decky panel, or `bc250 update`: installs the newest GitHub release with the firmware GitHub built for it
(`bc250-update.sh`, runs as root, only your user can start it). The console part right away; the Pico's firmware goes over USB into its
free slot and the Pico restarts into it, the console stays on (controllers stop for about 20 s). If the new firmware doesn't run, the Pico
goes back by itself. Going back to the previous firmware on the phone page stays: the same version isn't sent again.

**Testing:** Decky panel → *Update* → *Get* → *Test versions (dev branch)*. Then the Update button follows the newest test build of the `dev` branch
(`v1.0.1.dev-a1b2c3d` ...: the version and the last commit that changed the firmware), which GitHub makes from every push there.

An update only touches what changed: the Pico only gets a different firmware, and the console part (services, Decky panel) is only
installed again when something in `steamos/` changed (GitHub publishes a fingerprint of `steamos/`, `steamos-hash.txt`, with every
build). The panel says before which part an update touches, and shows both versions at the bottom. With both, the Pico goes first:
installing the console part reloads the Decky panel. Back to *Stable*: the next release replaces it.

`install.sh` from a clone (`git pull`) installs the console part only; the Pico's firmware isn't in git any more.

## What it installs
Everything goes into `/etc` (plus one line in `~/.bashrc` on SteamOS, or the link `/usr/local/bin/bc250` elsewhere), which
system updates keep. Pico firmware updates don't
touch it. So it's a one-time step; run the same command again to update it.

| What | Why | Files |
|---|---|---|
| **Case button = full shutdown** | Sleep is masked (it froze the BC-250), logind's power key = power off, and because KDE, GNOME and Steam hold the power key, a small listener catches the Pico's key directly. So a short press of the case button (or the firmware's auto-off) really shuts down, in Desktop and Game Mode, and the Pico then switches the PSU off. | `/etc/systemd/logind.conf.d/zz-bc250.conf`, `/etc/bc250/powerkey.py`, `/etc/systemd/system/bc250-powerkey.service`, sleep targets masked |
| **Log port without sudo** | The Pico's log port is always `/dev/bc250` and your user can use it directly. | `/etc/udev/rules.d/70-bc250.rules` |
| **`bc250` command** | Shortcuts for the log port, see below. | `/etc/bc250/bc250` (on PATH via `~/.bashrc` on SteamOS, `/usr/local/bin/bc250` elsewhere) |
| **SSH keep-awake** | While you use SSH, tells the Pico "busy" every minute, so *Turn off when not used* doesn't shut the console down under you. A connection that is only open stops counting 15 minutes after the last thing you typed or copied (an SSH client set to send keep-alives always counts). For a long job you leave alone: `bc250 awake 2h`. | `/etc/bc250/bc250-busy.sh`, `/etc/systemd/system/bc250-busy.service` |
| **Monitor** | Logs temperatures, fans, GPU clock and power every 5 s, and memory/disk stalls, swap and GPU clock every second, so stutters and fan noise can be traced afterwards (`bc250 report`, `bc250 stutters`). | `/etc/bc250/bc250-monitor.py`, `/etc/systemd/system/bc250-monitor.service`, logs in `~/bc250-logs` |
| **Decky plugin** | The Pico's settings in Game Mode, see below. Only if Decky Loader is installed. | `~/homebrew/plugins/bc250` |
| **Faster startup** (SteamOS only) | Saves about 3 s. Skips `systemd-udev-settle` (the toolkit's CU service pulls it in and it held up the boot for ~6 s) and lets the GPU governor wait for the GPU instead of crashing and retrying after 5 s. | `systemd-udev-settle` masked, `/etc/systemd/system/cyan-skillfish-governor-smu.service.d/bc250-boot.conf` |
| **Boot logo without the long black screen** (SteamOS only) | Keeps the boot logo until the GPU drives the screen, plus 4 s for the TV to sync, so Steam's startup movie plays from the start with sound. Game Mode starts about 4 s later, so it uses up what "Faster startup" saves. One ~4 s black moment stays while the TV syncs. Change `sleep 4` in the file for a faster TV. | `/etc/systemd/system/bc250-splash-hold.service` |
| **Game Mode start limit** (SteamOS only) | SteamOS kills and restarts Game Mode if it isn't up in 5 s, which can happen after a long time off and looks like a restart. Now 30 s. | `/etc/systemd/user/gamescope-session.service.d/bc250-timeout.conf` |
| **TV turns on with the console** (SteamOS only) | Wakes the TV over HDMI-CEC once SteamOS has started. Needs an active DP->HDMI adapter that passes CEC (`ls /dev/cec*` shows one) and CEC switched on in the TV (Sony: Bravia Sync). Without such an adapter it does nothing. Log: `journalctl --user -b -u bc250-tv-wake`. | `/etc/systemd/user/bc250-tv-wake.service` |

## Which systems
`install.sh` works out the system by itself; the command is the same everywhere. It needs systemd and Python 3.

| | SteamOS | Bazzite, CachyOS, Fedora, Arch, others |
|---|---|---|
| Case button, log port, `bc250`, SSH keep-awake, monitor, Decky plugin | yes | yes |
| Faster startup, boot logo hold | yes | no: they fix SteamOS boot problems |
| TV turns on with the console | yes | no: it uses SteamOS' own CEC service |
| `bc250-steamos-setup.sh` (below) | yes | no: use your distro's BC-250 guide for the GPU governor and drivers |

Only SteamOS has been tested on a real BC-250 so far. The folder is called `steamos` so that old links keep working.
Fan speeds in `bc250 temps` need the board's sensor driver (`nct6686` in `sensors`); without it those columns stay empty.

## Full BC-250 setup: `bc250-steamos-setup.sh` (SteamOS only)
The script for the whole board lives here too: Preview channel, AIC8800D80 Wi-Fi/BT driver, GPU governor,
rpf16rj toolkit, undervolt (`uv`, `gpu`), audio, lock, `verify`, and the after-update routine. It runs this
`install.sh` (the one next to it) in `pico`, `finish` and `post-update`. Nothing is copied into your home folder:
keep the repo cloned on the BC-250 and run it from there.
```
git clone https://github.com/Dkhanas/bc250-power-controller.git ~/bc250-power-controller
cd ~/bc250-power-controller/steamos
./bc250-steamos-setup.sh help          # all, post-update, verify, pico, uv 25, gpu ...
git -C ~/bc250-power-controller pull   # update
```
Run it as `deck`, not with sudo. Data it makes on the board (the built governor package, your GPU tables) stays in
`~/bc250-backup`.

## The `bc250` command
Open a new terminal after installing.
```
bc250 log              the Pico's log, then new lines live (Ctrl+C to stop)
bc250 status           one status line
bc250 pair             open the 60 s pairing window
bc250 autooff 60       turn off after 60 min without use (or: bc250 autooff off)
bc250 awake 2h         don't turn off for 2 h, e.g. for a long job (or: 30m, on, off)
bc250 wifi auto        the Pico's Wi-Fi: auto (on while the console is off) | off   (bc250 wifi on = on now, 30 min)
bc250 net              network status
bc250 bt-restart       restart Bluetooth
bc250 clear            clear the log
bc250 send TEXT        any other log-port command
bc250 update           install the newest version (console and Pico)
bc250 check            is everything set up? (bc250 check all = every detail)
```

These work any time (they only read the monitor's logs):
```
bc250 temps            temperatures, fans, GPU clock and free memory now
bc250 report 2 load    temperature / fan summary for today and yesterday, only while gaming
bc250 stutters 2       memory stalls, swap-ins and GPU clock dips, today and yesterday
```
`stutters` lists each moment with its time, so you can compare it with when a game hitched:
**memory / swap** = RAM ran short, **gpu clock dip** = the GPU governor dropped the clock under load.
Nothing listed but it still hitched = most likely shader compilation. Logs: `~/bc250-logs/thermal-*.csv`
(5 s, 30 days) and `perf-*.csv` (1 s, 7 days, ~5 MB a day).

## Phone page while the console is on
Firmware v1.0.0 or newer. The `bc250-page` service shows `http://bc250.local` while the console is on and passes everything on to the
Pico over USB, so the Pico's Wi-Fi can stay off. At shutdown it waits until the Pico is on your Wi-Fi (at most 10 s), then the
Pico goes on with the page. The PIN applies here too. Port 80 must be free.
- It is the only program that reads `/dev/bc250`; the Decky panel and the `bc250` command ask it (`/run/bc250-page/sock`, only for
  your user). `sudo cat /dev/ttyACM0` at the same time takes answers away from it: use `bc250 log`.
- **The Pico's Wi-Fi:** a Pico without a network gets the one this console uses, as soon as it is plugged in (nothing to click). The
  password is read by a small root helper, started only then, and goes over USB. The Pico needs 2.4 GHz.
- **Pico not connected, or old firmware:** the page, Decky and `bc250 check` say so and what to do.
- Look inside: `journalctl -u bc250-page`.

## Decky plugin
Game Mode: **...** button, plug icon, **BC-250**. Needs [Decky Loader](https://decky.xyz) and firmware v1.0.0 or newer.
Shows the controllers (battery, Xbox signal), temperatures, every fan (a third one appears once it is connected) and VRAM in use (the part set aside for graphics plus what it borrows from RAM), free RAM (yellow, then red when little is left) and free disk space, pairs a new controller, and changes "Turn off when not
used", sounds and the Pico's Wi-Fi. It asks the `bc250-page` service, which talks to the Pico over USB.

**Phone page:** says if the Pico's Wi-Fi works. **Test connection** tries it; if it doesn't work, the button is **Use this console's
Wi-Fi**. **Choose another Wi-Fi** shows a list: pick one, type its password. A network is saved only if it works. If the Pico's Wi-Fi
doesn't work, a message on the TV says so once after a start.

**Update** (bottom of the panel): shows what's installed, and **Update** when there is a new version (the console looks every 6 hours and at
every start; **Check for updates** in the same place looks now). *Get* picks Stable or Test versions. While it runs the panel shows the steps (download, console, Pico, Pico restarts). The console
stays on; the controllers stop for about 20 seconds at the last step, then press their middle button.

**If the Pico hangs** while the console is on, it restarts by itself; a message on the TV says the controllers stopped, and when to
press their middle button.

**Turn off when not used:** the top of the panel shows the time left, and a message appears on the TV **10, 5 and 1 minute**
before the console turns off, also over a game. Any controller button keeps it on. Game Mode only, not in Desktop Mode.

Source: `steamos/decky` (`main.py` = background part, `src/index.tsx` = panel). `dist/index.js` is the built panel and is
committed, so the BC-250 needs no Node. After changing `src/`: `npm install && npm run check && npm run build`.

## Check / remove
```
bc250 check                                   # or: ... install.sh | sudo bash -s check
curl -fsSL https://raw.githubusercontent.com/Dkhanas/bc250-power-controller/master/steamos/install.sh | sudo bash -s remove
```
Removing takes out the power-key setup (so the case button stops shutting down) but leaves sleep masked, because sleep
froze the board. It only removes its own files.

## SSH keep-awake: how it reaches the Pico
- Over USB (`/dev/bc250`): sends `busy`.
- SSH use is read from the connections to port 22 (`ss`: time since the last incoming data), checked every 60 s. The limit is
  `SSH_IDLE_MIN` (15) in `bc250-busy.sh`.
- After each start the same helper sends `ready` over USB once SSH works and Steam's startup animation begins on the TV (seen in
  Steam's `webhelper.txt` log; in Desktop Mode, when the desktop is there; else 90 s after SSH). The Pico's page shows "Starting…" until then.

## Why the Pico can't do this itself
Over USB the Pico is only a controller, a power key and a log port; it can't run anything on the BC-250.
