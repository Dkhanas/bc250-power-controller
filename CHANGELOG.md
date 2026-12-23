# Release notes

Each GitHub Release shows the section of the same name below. How to flash: [`firmware/README.md`](firmware/README.md#flash-it).
Paired controllers and settings survive an update.

## Next version (on dev)
- **Decky shows VRAM in use**, above the fans: used / total in GB. It counts the part set aside for graphics plus what the graphics
  chip borrows from RAM, where games really live on the BC-250. Not tested on the console yet.
- **Decky shows free RAM**, next to VRAM: yellow below 1.2 GB, red below 0.7 GB, when games start to stutter. **Free disk space** is
  at the bottom of the panel. Not tested on the console yet.

## v1.1.0 — 2026-12-21
- **Decky: everything about updates in one place**, at the bottom of the panel: what's installed, the Update or Check for updates
  button, and *Get*: Stable versions or Test versions (dev branch). More space between the blocks.
- Decky: the front and back fan always show, also while they stand still.
- **Test builds are named after the version and the last commit that changed the firmware**: `v1.0.1.dev-a1b2c3d`, instead of
  "dev 1a2b3c4".
- **An update only touches what changed.** Only the console part changed: the Pico isn't updated, the controllers don't stop. Only
  the firmware changed: the console part isn't installed again (no Decky reload). The panel says before which part an update
  touches ("Console only", "Pico only", "Console and Pico"), and shows both versions at the bottom. With both, the Pico goes first,
  then the console part (that one reloads the Decky panel).
- **Home Assistant is removed** (it was hidden already). A broker and login saved on the Pico are wiped.
- Old version numbers (v9 to v12) aren't understood any more. A Pico still on one: install v1.0.0 or newer from the phone page.

## v1.0.0 — 2026-12-21
**The numbers start again at v1.** Firmware v1.0.0 follows the old v12.6, the printed board v1 is the old PCB v12 (same board). A Pico
or console on an old number updates to v1 like to any newer version.

Coming from an old version: install `bc250_power_v1.0.0.uf2` from this release on the phone page (Settings → Firmware), then run
BC-250 Setup or `steamos/install.sh` on the console once. From then on everything comes with the Update button.

- **Testing:** in the Decky panel, *Updates* → *Testing (dev branch)* gets every test build (`v1.0.1-dev` ...) with the Update button.
  *Stable* gets only releases.
- **GitHub builds the firmware.** Every release carries its `.uf2`; there are no firmware files in the repository any more.
- **Decky shows every fan** with its name; a third one appears by itself once it is connected.
- **One file to install everything: BC-250 Setup.** Double-click it on the console; it suggests what to do: the Pico's part, everything
  from scratch on a new SteamOS, or a repair after a SteamOS update.
- **Update button in Decky** (or `bc250 update`): updates the console and the Pico. No more file to download, no order to remember.
  While it runs, the panel shows how far it is and what comes next.
  The console looks for a new version every 6 hours; **Check for updates** at the bottom of the panel looks now.
- **The Pico can be updated while the console is on**, from Decky and from the phone page. Only the controllers stop, for about
  20 seconds; a message on the TV says so first. The console stays on even if the new firmware crashes: the Pico then goes back to
  the old one by itself.
- Fixed: a firmware installed from the phone page was kept at once instead of being tried out first.
- **If the Pico hangs while the console is on, it restarts by itself** after 8 seconds; the console stays on. A message on the TV says
  the controllers stopped and, about 20 seconds later, to press their middle button. Before, a hung Pico kept the power on after the
  console shut down, and the case button did nothing until the PSU was switched off.
- **The phone page now also works while the console is on.** SteamOS shows it and talks to the Pico over USB; the Pico's Wi-Fi
  stays off, so it doesn't disturb the controllers. An open page moves between the two by itself.
- The Pico's Wi-Fi comes on before the console goes off, so the page goes on. A shutdown can take up to 10 s longer.
- A Pico that doesn't answer no longer holds up the console's shutdown (before: up to a minute).
- **Frozen console:** after about 20 s the Pico takes the page over and you can force it off from the phone.
- **Less controller lag:** the Pico stopped for ~3 ms for every log line, and Bluetooth devices nearby made it write several a
  second. It also searches less while a controller is connected, and asks an Xbox controller for a faster link if it is slow.
- **The Pico gets the console's Wi-Fi by itself** if it has none, also when it is plugged in later.
- **Decky: new look** (temperatures and every fan at the top, battery bars, coloured status) and the Pico's Wi-Fi in one place: does it work, test
  it, use the console's Wi-Fi, or **choose another network** from a list and type its password. A message on the TV if it doesn't work.
- If the Pico is missing or has old firmware, the page, Decky and `bc250 check` say what to do.
- `steamos/install.sh` lists every check with ✓ or ✗ and ends with one result line. `bc250 check` shows only problems and that line
  (`bc250 check all` = every check).
- Wi-Fi page: with the console on, a new network is tried first and saved only if it works.
- The main page always shows the Pico's Wi-Fi: connected, ready (console on), or in red what is wrong.
- Theme button: **System**, Light or Dark.
- **Home Assistant is hidden and switched off** for now. Saved settings stay.
- Removed: the Wi-Fi modes "Always" and "Only when I turn it on" (now automatic; off only in Decky), Wi-Fi on / off by holding
  buttons on a controller, `logport`, the debug output on pin GP0.

### Also new on the console side
- A **message on the TV 10, 5 and 1 minute before *Turn off when not used* switches the console off**, and the time left at the
  top of the Decky panel.
- Fixed: after a long time off, Game Mode could start twice (screen goes away for ~15 s, like a restart). SteamOS gives it
  only 5 s to start; `steamos/install.sh` now allows 30 s.
- `steamos/install.sh` is now made for **Bazzite, CachyOS, Fedora, Arch and other systemd distros** too, not only SteamOS
  (not yet tested on a real BC-250 there). The startup changes stay SteamOS-only, `bc250` works in every shell, and the page
  no longer waits for SSH when the SSH server is switched off.
- `steamos/install.sh` now also installs the **monitor** (`bc250-monitor` service): temperatures, fans, GPU clock and
  power every 5 s, plus memory/disk stalls, swap and GPU clock every second, into `~/bc250-logs`.
  New commands: `bc250 temps`, `bc250 report [days] [load]`, `bc250 stutters [days]`.
  It replaces the separate per-user thermal logger (`bc250-thermal-log`), which the installer stops and removes;
  old logs stay and are read by `bc250 report`.
- `bc250-steamos-setup.sh` (full BC-250 SteamOS setup / after-update script) moved into `steamos/`. It uses the
  `install.sh` next to it and no longer saves a copy to `~/bc250-backup` (removes the old one). Run it from a clone
  of this repo on the BC-250.
- `steamos/install.sh` makes SteamOS **start about 3 s faster**: it skips `systemd-udev-settle` and lets the GPU governor
  wait for the GPU. `bc250 check` shows whether it's set; `remove` undoes it.
- `steamos/install.sh` keeps the **boot logo** until the TV shows a picture (`bc250-splash-hold` service). Fixes the long
  black screen and the cut-off Steam startup movie that came with the faster startup; Game Mode starts ~4 s later.
- `/dev/bc250` is now found by the port's name, so it also works while a controller is connected.
- New: `steamos/decky`, the Decky plugin; installed and updated by `install.sh` if Decky Loader is there.
- The Pico's page now changes from "Starting…" to "On" when **Steam's startup animation begins on the TV** (and SSH works), not
  already when SSH works. In Desktop Mode, when the desktop is there; without either, 90 s after SSH (30 s was too
  short: a slow start was reported as ready before Steam appeared).
- Fixed: the monitor logged no GPU clock (and `bc250 stutters` said "0.0 h under GPU load") when it started before the GPU
  was ready, which the faster startup made common.
- **A forgotten SSH window no longer stops *Turn off when not used*:** SSH now counts as use only if something came in
  over it in the last 15 minutes (typing, a file copy), not just because it's open. For a long job you leave alone there
  is a new command: `bc250 awake 2h` (or `30m`, `on`, `off`; without a time it shows the state).
- Fixed: the first `bc250` command after opening the port could get lost.
- Fixed: `bc250 status` (and other commands) showed the Pico's help lines instead of the answer.

---

## Before v1 (old numbering, 16 Oct – 20 Dec 2026)
Firmware v1 … v12.6 and PCB v1 … v12 of the old numbering, now combined here. Their full notes are in the git history.
What was built in that time and is all in v1.0.0:
- **Power:** case button on and off, clean shutdown with the USB power key, force off by holding 5 s, "off" detected from TPM pin 9,
  self-repair of Bluetooth, watchdog.
- **Controllers:** Bluetooth controllers (Xbox, DualSense, DualShock 4, Switch) through the Pico as USB controllers, pairing by double
  click, wake the console with a controller, battery levels and low-battery warning.
- **Phone page:** Wi-Fi setup through the `BC250-setup` hotspot, power button, controllers, settings, PIN, firmware update from the
  page with two firmware slots, automatic going back if a new firmware fails.
- **Also:** turn off when not used, optional buzzer, second fan, Home Assistant (hidden for now).
- **Console side:** `install.sh`, the `bc250` command, monitor (temperatures, stutters), Decky panel, faster startup, TV wakes with the
  console.
- **Boards:** the old PCB v12 is today's **board v1**. Never build the old PCB v1–v8 (ATX rows 4.2 mm apart) or v10 / v11 (ATX header
  mirrored: 12 V on GND).
