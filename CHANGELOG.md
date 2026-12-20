# Release notes

Firmware versions are the `v…` tags; each GitHub Release shows the section of the same name below.
How to flash: [`firmware/README.md`](firmware/README.md#flash-it). Paired controllers and settings survive an update.

## Unreleased (SteamOS side)
- Decky plugin 1.1.0: a **message on the TV 10, 5 and 1 minute before *Turn off when not used* switches the console off**,
  and the time left at the top of the panel. Run `steamos/install.sh` again; no new Pico firmware needed.
  Not tested on the real console yet.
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
- `/dev/bc250` is now found by the port's name, so it also works while a controller is connected (firmware v12.1+).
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

## v12.6.0 — 2026-12-20
For the last time by hand: install this firmware first (phone page, console off), then run `steamos/install.sh` again. From now on it
is one button. Tested on a PC with simulated Wi-Fi and USB, not on real
hardware yet.
- **One file to install everything: BC-250 Setup.** Double-click it on the console; it suggests what to do: the Pico's part, everything
  from scratch on a new SteamOS, or a repair after a SteamOS update.
- **Update button in Decky** (or `bc250 update`): updates the console and the Pico. No more file to download, no order to remember.
  While it runs, the panel shows how far it is and what comes next.
  The console looks for a new version every 6 hours; **Check for updates** at the bottom of the panel looks now.
- **The Pico can be updated while the console is on**, from Decky and from the phone page. Only the controllers stop, for about
  20 seconds; a message on the TV says so first. The console stays on even if the new firmware crashes: the Pico then goes back to
  the old one by itself.
- Fixed: a firmware installed from the phone page was kept at once instead of being tried out first.
- **The phone page now also works while the console is on.** SteamOS shows it and talks to the Pico over USB; the Pico's Wi-Fi
  stays off, so it doesn't disturb the controllers. An open page moves between the two by itself.
- The Pico's Wi-Fi comes on before the console goes off, so the page goes on. A shutdown can take up to 10 s longer.
- **Frozen console:** after about 20 s the Pico takes the page over and you can force it off from the phone.
- **Less controller lag:** the Pico stopped for ~3 ms for every log line, and Bluetooth devices nearby made it write several a
  second. It also searches less while a controller is connected, and asks an Xbox controller for a faster link if it is slow.
- **The Pico gets the console's Wi-Fi by itself** if it has none, also when it is plugged in later.
- **Decky: new look** (temperatures at the top, battery bars, coloured status) and the Pico's Wi-Fi in one place: does it work, test
  it, use the console's Wi-Fi, or **choose another network** from a list and type its password. A message on the TV if it doesn't work.
- If the Pico is missing or has old firmware, the page, Decky and `bc250 check` say what to do.
- `steamos/install.sh` and `bc250 check` show only problems and one result line (`bc250 check all` = every detail).
- Wi-Fi page: with the console on, a new network is tried first and saved only if it works.
- The main page always shows the Pico's Wi-Fi: connected, ready (console on), or in red what is wrong.
- Theme button: **System**, Light or Dark.
- **Home Assistant is hidden and switched off** for now. Saved settings stay.
- Removed: the Wi-Fi modes "Always" and "Only when I turn it on" (now automatic; off only in Decky), Wi-Fi on / off by holding
  buttons on a controller, `logport`, the debug output on pin GP0.

## PCB v13 — 2026-12-20
- **New: header J6 for the buzzer** (KY-006: S and −, either way round) at the front left, to GP18 and GP19. No wires to solder under
  the board any more.
- **New: capacitors C1 (100 µF) and C2 (100 nF)** on the Pico's supply: they bridge very short dips and take away noise.
- **New: fuse F1** (resets by itself) in the fan's 12 V: a short in the fan cable can't overload the board. It must be fitted, or the fan
  gets no power.
- **The fan connector can be a real 4-pin fan header** now, which fits only one way round. It moved 2 mm left for that.
- The connectors have their names printed next to them: BUTTON, TPM 9, J4003, FAN, BUZZER.
- Same size and same screw holes as v12.
- Checked with KiCad and the clearance script, not built yet.

## v12.5.3 — 2026-12-20
- Wi-Fi page: "Network" now opens a list with the same signal bars as on the other pages: yours first, then the
  strongest. With many networks it scrolls, here and in the first setup (before: a browser dropdown that could only show the signal as a word).
- Tested in a browser with a simulated Pico, not on real hardware yet.

## v12.5.2 — 2026-12-20
- **Fixed: the page could stay "Not reachable" after the console switched off, until you reloaded it.** It now comes back by
  itself a few seconds after the Pico's Wi-Fi is back, and at once when you return to the tab.
- While the console is on and the Pico's Wi-Fi is off for that reason, the page says so instead of only "Not reachable".
- Wi-Fi signal: the same bars icon on every page (Status, Wi-Fi, first setup); the network dropdown shows it as a word.
- Tested in a browser with a simulated Pico, not on real hardware yet.

## v12.5.1 — 2026-12-19
- Wi-Fi mode "Only while the console is off": Wi-Fi now goes off **only once the console has fully started** (+ 15 s), also
  when it was switched on with the button or a controller. Run `steamos/install.sh` again too. Without its "ready" signal,
  Wi-Fi goes off 195 s after power-on.
- The page waits up to 180 s (was 90 s) for the console, so a slow start stays "Starting…".
- Not tested on real hardware yet.

## v12.5.0 — 2026-12-19
- Phone page: **one round power button** instead of "Power on" and "Shut down". Grey ring = off, green and glowing = on,
  turning ring = starting / shutting down. Shutting down asks first.
- **Hold it 5 s to force off**, as with the case button. A red ring fills while you hold; let go before and nothing happens.
  Replaces the "Force off" link, which could also be tapped when the console was off.
- After powering on, "Starting…" stays **until you can connect over SSH**, not just until the board has power. Needs
  `steamos/install.sh` again on the BC-250 (its helper tells the Pico when network and SSH are up); without it, the page
  waits 90 s.
- Wi-Fi mode "Only while the console is off": when you switch the console on from the page, the Pico's Wi-Fi stays on until
  the console is ready + 15 s (at most 105 s), so the page can show it.
- **Fixed: a forgotten browser tab with the Pico's page kept the console on.** For *Turn off when not used*, the page now
  counts only when you use it (open a page, press a button, save), not while it's just open. The same goes for Wi-Fi that
  is on for 30 min: it goes off 30 min after you last used the page.
- Phone page: the status line ("All fine · Wi-Fi · Pico up …") moved from the power card to a small line under the
  title, with a real signal icon. If something is wrong, it turns into a red card.
- **Fixed: the page wasn't reachable for ~40 s after a shutdown.** The Pico restarted itself after every shutdown (meant to
  happen only after 6 h off) and then waited 30 s when the first Wi-Fi try failed. It no longer restarts, and Wi-Fi tries
  again after 3 s.
- Fixed: *Turn off when not used* could cancel its own shutdown right after starting it.
- Not tested on real hardware yet.

## v12.4.0 — 2026-12-19
- **Three volume levels for the buzzer:** Loud / Medium / Quiet (and Off), on the phone page and in the Decky panel.
  Loud is the old "Normal"; your setting stays. Log port: `sound loud|medium|quiet|off`. Not tested on real hardware yet.
- For Medium in the Decky panel, run `steamos/install.sh` again after the update.

## v12.3.1 — 2026-12-18
- **Fixed: the battery of Xbox controllers never showed.** Over Bluetooth LE (controller firmware 5.x) the level isn't in the
  controller's reports; the Pico now reads it, in %, a few seconds after connecting and every 5 minutes. Not tested on
  real hardware yet.

## v12.3.0 — 2026-12-18
- **Last battery level of controllers that aren't connected**, on the phone page and in the Decky panel ("not connected ·
  last: 70 %"). It's saved when a controller disconnects and survives restarts and power cuts. Each controller
  shows it after it has been connected once with this version.
- **Battery icon** next to each controller, on the page and in the Decky panel: filled to the level, red at 20 % or less,
  faded for the level from last time.
- Phone page: **Power on** and **Shut down** show a spinner while the console starts or shuts down.
- Phone page: **light / dark switch** in the top right corner. Until you use it, the page follows the phone's setting.
- Phone page: the controller list can be **sorted** (connected first, lowest battery first, name). The line under the state
  now says how long the console has been on, instead of counting controllers. The Decky panel lists connected ones first. Not tested on real hardware yet.

## v12.2.0 — 2026-12-18
**New: the Pico's settings in Game Mode**, with a Decky plugin. Not tested on real hardware yet. Needs Decky Loader and
`steamos/install.sh` (it installs the plugin). Settings and paired controllers stay.

- **BC-250 panel** (the "..." button, plug icon, BC-250): controllers with battery and signal, pairing a new controller, "Turn off when
  not used", sounds with Test, when the Pico's Wi-Fi runs and on/off now, Home Assistant on/off, temperatures and fans.
  It works over USB, so Wi-Fi can stay off while you play.
- Wi-Fi setup, the PIN, forgetting a controller and firmware updates stay on the phone page.
- The log no longer fills up with "log port opened" and help lines each time a program opens the port.

## v12.1.2 — 2026-12-17
- **Xbox controller (Bluetooth LE) no longer drops on short signal gaps:** the link now counts as lost after 4 s without
  a signal instead of 0.72 s. During a gap the last buttons and sticks stay as they were. Not tested on real hardware yet.
- The log shows why a controller dropped: signal strength (last / weakest), battery and the timeout in use.
  `bc250 status` shows the current signal of Xbox controllers. Around -60 dBm is good, below about -80 dBm is weak.

## v12.1.1 — 2026-12-17
- **Fixed: "Can't go back to vX: the previous firmware never started properly"** showed after every update, even when the
  previous firmware had worked. The check read the wrong one of the two info blocks in a firmware. Going back itself
  hasn't been tested on real hardware yet; installing the older `.uf2` from the page also works.

## v12.1.0 — 2026-12-17
**The USB log port stays open while controllers are connected.** Not tested on real hardware yet. Update from the page
(console off) with `bc250_power_v12.1.0.uf2`. Settings and paired controllers stay.

- The `bc250` command (status, pair, autooff, sound, log …) and the SSH keep-awake now also work **during play**, with
  Wi-Fi off. Before, the port disappeared as soon as a controller connected.
- The controllers look the same to the BC-250 as before; the port is an extra part behind them. If a controller acts up
  anyway: `bc250 send logport idle` brings back the old behaviour, `bc250 send logport always` the new one. It's saved.
- Connecting or disconnecting a controller still re-plugs USB for a moment, so a running `bc250 log` ends then.
- **Re-run `steamos/install.sh` on the BC-250 once**: without its new rule, `/dev/bc250` is missing while a controller
  is connected.

## v12.0.3 — 2026-12-17
- **New power-on sound:** one clean beep (0.25 s), however the console is started. It replaces the two-note chime of v12.0.2.

## v12.0.0 — 2026-12-11
**New: optional buzzer, and one firmware file for everyone.** Not tested on real hardware yet. Update from the page
(console off) or over USB with `bc250_power_v12.0.0.uf2`. Settings and paired controllers stay.

New
- **Buzzer** (passive piezo, e.g. KY-006: S → GP18 / pin 24, − → GND): short sounds for the case button (power on,
  shutdown, click ignored, force-off ticks and force off, Wi-Fi on), pairing (window open, paired, timed out) and the
  auto-off warning. Settings → **Sounds**: Normal / Quiet / Off, Test.
- The Pico **finds the buzzer by itself** at start-up (and on **Check again**). Without one, the Sounds menu item is
  greyed out ("No buzzer connected") and its controls are disabled; "I have one connected: always use it" covers a
  buzzer the check can't see.
- **One firmware file:** Home Assistant is built in and switched **On / Off** in Settings → Home Assistant (off by
  default; the broker settings are kept while off). If you ran `…_ha.uf2` with a broker set, it stays on.
- **Wi-Fi on / off from the controller:** hold **PS + Options** or **Share + Options** (Xbox: Xbox/View + Menu,
  Switch / generic: Home/Minus + Plus) for 3 s. Off → on for 30 min, also while playing, so the page is reachable
  without going to the case; on → off. Long rumble = on, short = off.
- Holding the case button: two high beeps the moment you reach **8 s** (console off) = let go now for Wi-Fi, together
  with the LED staying lit. With the controller combo they come at the 3 s mark.
- Power on from the case button: one short beep.
- Log port: `sound normal|quiet|off`, `beep`, `buzzer`, `buzzer on|auto`, `mqtt on`; `mqtt off` now keeps the broker.

Changed
- No more `bc250_power_vX_ha.uf2`; the version no longer ends in `-ha`.
- **Versions are now `vMAJOR.MINOR.PATCH`** (this is v12.0.0): MAJOR = big release, MINOR = new features, PATCH =
  fixes only. Release files: `bc250_power_v12.0.0.uf2`; tags: `v12.0.0`.

Fixed
- **v11 never started from a firmware slot** (page update from an earlier v11 build went straight back, "the previous
  firmware never started properly"): the kept-log feature read its flash sector through the slot-translated address
  range and crashed at start-up. It now reads the real flash address. The released `bc250_power_v11.uf2` has this bug:
  don't install it, go to v12.
- **Firmware uploads from the page broke off, the page froze for ~3 s every few seconds, Wi-Fi rejoining failed with
  "network not found":** Bluetooth kept the shared radio busy almost all the time (Bluepad32 searches for new
  controllers non-stop: inquiry ~3.8 s of every 5 s plus a 100 % BLE scan). Now the search runs only while the
  pairing window is open; outside it paired controllers still reconnect (Classic ones page the Pico, Xbox through a
  ~10 % BLE scan). Measured on the real Pico: upload 1.6 MB in ~9 s instead of stalling. An upload now also waits
  15 s (was 5 s) for data before giving up.
- The firmware page no longer calls a v12+ firmware in the other slot "-ha".
- Saving **any** setting (sound level, auto-off, PIN, Wi-Fi mode…) dropped Wi-Fi for ~10 s while the Pico rejoined the
  network, so the page lost it after each change. Now it rejoins only when the network name or password changes, and
  reconnects to Home Assistant only when its own settings change.
- Main page: after **Power on** (or Shut down / Force off) the buttons stayed clickable for a moment; they are now
  disabled at once and stay so until the Pico reports the new state (at most 8 s).

## v11 — 2026-12-09
**New: turn the console off when it isn't used.** Not tested on real hardware yet. Update from the page (console off)
or over USB with `bc250_power_v11.uf2` (or `_ha`). Settings and paired controllers stay.

New
- Settings → **Turn off when not used**: Never (default), 15 min, 30 min, 1 h, 2 h, 3 h. After that long without any
  controller input, the Pico shuts the console down cleanly (as a short press of the case button). A minute before,
  the controllers rumble; touching anything keeps it on. The main page shows the time left.
- Log port: `autooff MINUTES` / `autooff off`.
- The phone page being open counts as use. An SSH session does too, with the SteamOS setup installed
  (it tells the Pico `busy` every minute over the USB log port or Wi-Fi).
- **SteamOS setup in one command** (`steamos/install.sh`, run once with `curl ... | sudo bash`): case button = full
  shutdown in Desktop and Game Mode (power-key listener, logind power key = power off, sleep masked), the Pico's
  log port as `/dev/bc250` without sudo, a `bc250` command (`log`, `status`, `pair`, `autooff 60`, `wifi whileoff` ...),
  the SSH keep-awake, and `check` / `remove`. Kept across SteamOS updates.

- **Go back to the previous firmware:** Settings → Firmware → "Go back to vX" restarts into the firmware from before
  the last update (still in the other slot). The newer one is removed; install its .uf2 again to return.

- **Settings split into pages:** a short menu with each section's current value, and one page each for Wi-Fi, Turn
  off when not used, PIN, Home Assistant and Firmware.
- **Status page** (Bluetooth health, repairs, restored keys, Wi-Fi signal, Home Assistant connection) with a red dot on
  the menu when something needs attention, and a **Log page** with the Pico's event log (Copy button).
- **Important log lines kept through power cuts:** problems, restarts, power on/off and updates are saved to flash
  (rate-limited) and shown on the Log page.
- **Home Assistant: Test connection** before saving. **Wi-Fi:** signal bars, lock icons, the Pico's address, Show
  password. "Wi-Fi is on" and "Turn off when not used" save as soon as you pick. PIN: 4-15 digits. Unsaved changes
  are kept from being lost by accident.

Fixed
- **Xbox battery:** never showed (overwritten by the next report) and was read as a 0-255 level although it's flags.
  Now shows full / medium / low / critical, "charging" or "USB powered"; critical also gives the low-battery warning.
- Web pages bigger than the network send buffer arrived empty (`ERR_CONTENT_LENGTH_MISMATCH`), which broke the
  v11 Settings page. Pages are now sent in pieces.

Changed
- Default Wi-Fi mode is now **Only while the console is off**: Wi-Fi on whenever the console is off, off 15 s after
  it switches on. Applies to a fresh Pico; one with a saved mode keeps it (change it in Settings → "Wi-Fi is on").

Known limits
- Besides those, only the Bluetooth controllers count as use. Keyboard, mouse, a wired controller or watching a film
  don't: with those, choose Never or a long time.
- With the default Wi-Fi mode the page can't be open while the console runs, and the SSH helper can't get through
  while a controller is connected (no log port then) - the warning rumble still gives you a minute.

## v10 — 2026-11-27
**Fix: an Xbox (Bluetooth LE) controller that dropped during a reconnect could never connect again until the
Bluetooth restart / PSU unplug.** Not tested on real hardware yet. Update from the page (console off) or over USB
with `bc250_power_v10.uf2` (or `_ha`). Settings and paired controllers stay.

Fixed
- If a Bluetooth LE controller (Xbox) dropped while the Pico was reading its device info, every later reconnect
  failed: it looked connected, did nothing and switched off after 20 s (log: `Failed to set device information
  client: 0xc`, then `Device cannot connect in time`). The Pico now resets that part of Bluetooth whenever a BLE
  controller drops before it is ready.
- The Bluetooth self-repair now also sees Bluetooth LE controllers: 2 drops in a row before ready restart Bluetooth
  (the board keeps running). Before, only Classic controllers (DualSense, DualShock, Switch Pro) were counted.
- A Classic controller that connected fine was still treated as "linked up but not ready". This could restart
  Bluetooth 20 s after a good connect.
- Log port: one-shot commands (`echo r | sudo tee /dev/ttyACM0`) work without `sudo cat /dev/ttyACM0` running.
  Answers show up the next time you read the log.
- Log port: the log echoed back by the terminal no longer produces `unknown command` lines.

## v9 — 2026-11-13
**Firmware update from the phone page, and Wi-Fi setup checks the connection before closing `BC250-setup`.**
Not tested on real hardware yet.

Install (once, over USB): BOOTSEL, copy `bc250_power_v9.uf2` (or `_ha`), leave it plugged in for 10 s - on its
first start it sets up the two firmware slots by itself and restarts once. Settings and paired controllers stay.
From then on, updates work from the page.

New
- **Settings → Firmware:** choose a `.uf2`, tap **Update firmware** (console off). It is written into the second
  firmware slot while the Pico keeps running, then the Pico restarts into it. If the new firmware doesn't run
  properly (hangs, or Bluetooth doesn't start within 60 s), the Pico **goes back to the previous one by itself**.
- Only BC-250 firmware with web update is accepted; damaged or wrong files are refused before anything changes.
- New flash layout with two firmware slots, set up by the firmware itself on its first start (one file to copy).
- **Pairing window by double-clicking the case button** (was: hold 2 s). Single clicks act 0.4 s after release,
  while the Pico waits for a possible second click.
- **Wi-Fi turns on by itself for 30 min** when the Pico gets power (5 V standby / PSU plugged in) and after a new
  firmware is installed: a freshly flashed Pico shows `BC250-setup` without the 8 s button hold. Not at power-up in
  the "Never" mode; not after the Pico's own self-restarts.

Changed
- **Connect** on the setup page now tries the network first, with `BC250-setup` still on. Only when the Pico got an
  address is the network saved; the page shows **Connected ✓** with the address, then the setup Wi-Fi closes.
- On failure nothing is saved and the setup Wi-Fi stays: the page says why (wrong password, network not found,
  no address from the router, no answer) and you can try again right away instead of waiting 5 minutes.
  **Save anyway** keeps the old behaviour.
- `BC250-setup` starts on the home network's likely channel, so the phone stays connected during the check.
- Firmware images now carry a version number (9.0) and a SHA-256 hash checked by the bootrom. Every release must
  raise `BC250_FW_MAJOR` / `BC250_FW_MINOR` in `firmware/CMakeLists.txt`; the release workflow checks it.

## PCB v12 — 2026-11-06
**Back to v9's ATX pin order, now confirmed with the real PSU cable, plus spaced-out front headers.**

Fixed
- PCB v10 and v11 had the ATX header mirrored (pin 1 at the back). On a built v8 board (everything except the ATX connector worked), 5 V standby measured on the 4th pin
  from the back in the Pico-side row, exactly as v9 (and KiCad's official footprint) expect. v10 / v11 would put 12 V
  on GND: never order them.

Changed
- Front row: J1 button, gap, J2 TPM, gap, J4 → J4003, gap, J3 fan 2 (from v11).
- Bottom-right screw hole moved 1 mm towards the corner so an M3 screw head clears J3.

## v8 — 2026-11-06
**Wi-Fi: control the console from your phone, set up in a minute.** Not tested on real hardware yet.

New
- **Phone page / home-screen icon** (`http://bc250.local`): power on, shut down, force off; status and battery.
- **Your controllers** on the page: every controller paired with the Pico, connected or not, with battery.
  **+ Pair a new controller** shows a countdown and the result ("✓ DualSense paired"). **Forget** unpairs one.
- **Setup from the phone:** hold the case button 8 s (console off), join the open Wi-Fi `BC250-setup`, the setup page opens by itself, pick your network
  from the list, type its password. If the network later can't be reached for 5 min, `BC250-setup` returns for 10 min.
- **Home Assistant** (MQTT) in its own firmware file, `bc250_power_v8_ha.uf2`: the BC-250 appears by itself with a
  power switch, Force off / Pair buttons and State / Controllers / Battery sensors. Without Home Assistant, flash
  `bc250_power_v8.uf2` (no MQTT code, no Home Assistant section in Settings). Switching between the two keeps all settings.
- **Low-battery warning:** DualSense / DualShock at 20 % or less rumble briefly (every 10 min) and the case-button
  LED blinks dark every 3 s while the console is on.
- Optional **PIN** for the page's buttons and settings.
- **Wi-Fi only when you want it** (Settings → "Wi-Fi is on"): only when turned on (default: hold the case button 8 s
  with the console off; off again 30 min after the page was last used), only while the console is off, always, or never.

Changed
- Firmware build uses the Wi-Fi variant of the radio driver (lwIP). Web pages live in `firmware/web/`.
- Library versions are pinned (`firmware/deps.env`); `firmware/build.sh` builds the same firmware every time;
  GitHub builds every push and publishes Releases for tags.

Known issues / watch
- Wi-Fi and Bluetooth share one radio chip: if controllers lag with Wi-Fi "Always", use "Only while the console is off"
  and report it.
- Home Assistant only sees the BC-250 while Wi-Fi is on (not with the default "only when turned on").
- `bc250.local` doesn't open on some Android phones: use the Pico's address from your router.
- `BC250-setup` is open while the Pico isn't set up yet; someone nearby could set it up first.
- 2.4 GHz Wi-Fi only. Battery level only for DualSense / DualShock.

## v7 — 2026-11-06
**Pairing window: your controller is no longer taken by the Pico when you pair it with something else.**

New
- Controllers in pairing mode are **ignored** unless the pairing window is open.
- **Hold the case button 2 s** and release: the Pico accepts a new controller for 60 s (LED double-blinks); the
  window closes as soon as one is paired. Log-port command `p` does the same.

Changed
- Holding the button with the console on: the LED flickers from 2 s ("release = pairing") and goes dark from
  4.5 s ("keep holding = force off"). Force off is still at 5 s.

Known issues
- Bluetooth LE controllers already bonded to the Pico (e.g. Xbox) are still taken when put in pairing mode.

## v6 — 2026-10-20
**Fix: a controller that disconnected could only come back after re-pairing.**

Fixed
- Cause: Bluepad32 deletes a controller's pairing key after a single failed reconnect. The Pico now keeps a backup
  of every controller's key in flash and puts it back within half a second (**pairing key guard**).

Note
- Controllers paired before v6 are protected after their first successful connection with v6. If one already lost
  its key, re-pair it once.

## v5 — 2026-10-20
**Bluetooth repairs itself while the console is running; log readable on the BC-250.**

New
- **Bluetooth-only restart** (radio chip reset + Bluetooth stack restart) when the radio stops answering, stops
  accepting controllers, or a controller keeps failing to connect. The console keeps running. At most 3 per 30 min,
  then the Pico restarts itself after the next shutdown (as in v4).
- **Event log** (16 KB, survives a Pico restart): with no controller connected, `sudo cat /dev/ttyACM0` on the
  BC-250. Commands: `s` status, `r` restart Bluetooth, `c` clear, `h` help.

## v4 — 2026-10-20
**Fix: controllers stopped waking the console after a day or so in standby.**

New
- Bluetooth health check every 10 s. If Bluetooth is dead, the Pico restarts itself, **only while the PSU is off**
  (it never cuts a running board). Back-off after 3 restarts.
- Safety restart every 6 h in standby with nothing connected.

Changed
- USB power sensing back on (`USE_VBUS_SENSE 1`), for cables with the red 5 V wire still connected.

## v3 — 2026-10-17
Changed
- Option `USE_VBUS_SENSE 0`: USB is enabled whenever the PSU is on, for a cable with the red 5 V wire cut
  (stops standby power leaking into the switched-off BC-250).

## v2 — 2026-10-17
**Fix: after a SteamOS shutdown the button did nothing until the PSU was unplugged; BC-250 LEDs glowed while off.**

Fixed
- The Pico's USB is now switched off while the PSU is off, so it no longer waits for a computer that is gone and no
  longer feeds a little power into the unpowered BC-250.

New
- Hardware watchdog while the PSU is off: if the firmware ever hangs, the Pico restarts within 3 s.

## v1 — 2026-10-16
**First release.**
- Case button: short press = power on / clean SteamOS shutdown (USB power key); hold 5 s = force off.
- PSU switched by the Pico (GP15 → PS_ON); "off" detected from the BC-250's TPM pin 9; boot / shutdown timeouts.
- Bluetooth controllers (DualSense, DualShock 4, Switch Pro, Xbox, 8BitDo, …) wake the console and are passed to the
  BC-250 over USB: up to 4, as themselves (touchpad, gyro, lightbar, adaptive triggers) or as Xbox 360 pads when mixed.
- Case-button LED: off / slow blink booting / on / fast blink shutting down.

---

## PCB

### PCB v9 — 2026-10-19
**Fix: ATX 24-pin header.** Only order this version.
- Rows **5.5 mm apart** (v1–v8: 4.2 mm, the connector didn't fit).
- **Pin 1 at the front** with the latch facing the wall (v1–v8 were mirrored: 12 V on the GND traces).
- Holes for the connector's two snap-in pegs; board 2 mm wider (57.5 × 72 mm); R2 moved clear of the connector.

### PCB v1–v8 — 2026-10-18
Board drawn from perfboard map v16 and refined (narrower board, all cable headers in one row at the front edge).
**Don't use: mirrored ATX header.**

### Perfboard map v16 — 2026-10-18
Hole-by-hole test-board layout. Its ATX header is mirrored like PCB v1–v8: wire the ATX pins by wire colour.
