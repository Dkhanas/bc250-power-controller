# BC-250 power controller firmware (Pico 2 W / Pico 2 WH)

## Flash it
From v9 on, the firmware can be **updated from the phone page** (Settings → Firmware). Put v9 on the Pico **once
over USB**; after that, updates come from the page.

**Over USB** (first time with v9, or any time):
1. **Take the Pico out of its sockets** (or unplug the PSU from the wall for 30 s). The Pico runs on standby
   power and only checks BOOTSEL at power-up.
2. Hold BOOTSEL, plug the Pico into a PC → it shows up as a USB drive `RP2350`. Release BOOTSEL.
3. Copy **one** firmware file from `release/` onto it. The drive disappears; the Pico runs the new firmware.
   - `bc250_power_v12.6.0.uf2` – the firmware. From v12 there is **one file for everyone**: Home Assistant is built in
     (off until you switch it on in Settings) and the optional buzzer is found by itself.
     Up to v11 there were two files (`…_ha.uf2` with Home Assistant); coming from either, settings and paired
     controllers stay, and a Home Assistant set up on `…_ha.uf2` stays on.
4. **First time with v9:** leave it plugged in for **10 seconds**. The firmware sets up the two firmware slots that
   page updates need (copies itself, then restarts once). Unplugging during the last ~0.05 s of that means: copy
   the file again. The log shows `firmware slots set up`.
5. Put it back the same way round (USB toward the front). Paired controllers stay paired.

Fallback, if the automatic set-up ever fails (log: `staying without slots`): copy `bc250_partition_table.uf2` from
`firmware/build/` first, wait for the drive to come back, then the firmware file.

**From the page** (v9 or newer already installed with the layout above; up to v12.5 the console must be off): open **Settings → Firmware**,
choose the new `bc250_power_vX.Y.Z.uf2`, tap **Update firmware**. Details in the v9 section below.

## What it does
| Input | State | Result |
|---|---|---|
| Button short press (click) | off | PSU on (GP15 high) → board boots (AUTO_PWRON) |
| Button short press | running | USB **Power** key sent → SteamOS shuts down |
| Button short press | stopping | Power key sent again |
| Button **double click** | any | **Pairing window** for 60 s: a new controller can pair (LED double-blinks) (v9; before: hold 2 s) |
| Button held 8 s, released (LED stays lit) | off | **Wi-Fi on** for 30 min after the last use of the page (v8) |
| Pico gets power (5 V standby on), or new firmware installed | off | **Wi-Fi on** for 30 min, as after the 8 s hold (v9; power-on: not in the "Never" mode) |
| Button held 5 s | any (PSU on) | PSU off immediately (LED goes dark after 4.5 s of holding) |
| TPM pin 9 low ≥ 5 s | running/stopping | PSU off, Bluetooth controllers disconnected |
| Paired BT controller connects or PS/Xbox/Home pressed | off | PSU on |
| Controller in pairing mode, pairing window closed | any | Ignored, so it can be paired with a phone/PC |
| BT controller button | BC-250 USB suspended | USB remote wake-up |
| PSU on but TPM never goes high | starting | PSU off after 180 s |
| SteamOS ignores the key for 90 s | stopping | back to running (press again or hold) |
| No controller input for the set time (Settings → "Turn off when not used") | running | Controllers rumble, 1 min later USB **Power** key → clean shutdown (v11; default Never) |

Short press while the board is still booting is ignored on purpose (hold 5 s to abort).
v9: a single click acts 0.4 s after you let go (`DOUBLE_CLICK_MS`), because the Pico waits to see whether a second
click follows. A press longer than 0.6 s (`CLICK_MAX_MS`) acts as soon as you let go.

**Button LED:** off while off · slow blink (1 Hz) booting · solid running · fast blink shutting down / TPM dropped ·
double blink = pairing window open. While holding the button: dark from 4.5 s ("keep holding = force off",
PSU on only), lit from 8 s ("release = Wi-Fi on", PSU off only).

**Self-repair (v4-v6):**
- **Bluetooth health check** every 10 s. If the radio stops answering or stops accepting controllers, only
  Bluetooth is restarted (the board keeps running). If that fails 3 times in 30 min, the Pico restarts itself
  after the next power-off.
- **Pairing key guard:** Bluepad32 deletes a controller's pairing key after one failed reconnect; the Pico keeps a
  backup of every key in flash and puts it back.
- **Safety restart** every 6 h in standby with nothing connected; hardware watchdog while the PSU is off.

**Wi-Fi (v8, optional):** phone page at `http://bc250.local` (power, controllers, pairing) and Home Assistant,
set up from your phone through the `BC250-setup` Wi-Fi. By default (v11) Wi-Fi runs only while the console is off;
holding the case button 8 s (console off) turns it on for 30 min in any mode. Other modes in Settings. See the v8 section below.
**Low battery (v8):** DualSense / DualShock at ≤20 % rumble briefly (every 10 min) and the LED blinks dark every 3 s.

**Controllers - up to 4 at once, the BC-250 sees the real controllers:**
| You connect (Bluetooth) | BC-250 sees (USB) | What works |
|---|---|---|
| 1-4 DualSense / Edge | 1-4 DualSense (054C:0CE6 / 0DF2) | PS glyphs, touchpad, gyro, lightbar, player LEDs, adaptive triggers, rumble |
| 1-4 DualShock 4 | 1-4 DualShock 4 (054C:05C4 / 09CC) | PS glyphs, touchpad, gyro, lightbar, rumble |
| 1-4 Switch Pro | 1-4 Pro Controllers (057E:2009) | Nintendo layout, gyro, HD rumble, player LEDs |
| Mixed (e.g. DualSense + Switch Pro), or Xbox / 8BitDo / others | one Xbox 360 pad per controller | buttons, sticks, triggers, rumble |

How: DualSense, DualShock 4 and Switch Pro use the same report format over Bluetooth and USB, so the Pico re-plugs itself on USB as those exact controllers (one USB interface per controller) and passes the raw reports both ways. It also fetches each controller's own calibration and MAC so Linux/Steam treat them as genuine.
A USB device has one identity, so when the group becomes mixed everyone switches to Xbox 360 pads; when it's back to one kind they switch back. Each time the group changes (a controller joins or leaves) the BC-250 sees a short USB unplug/replug (~0.5 s) - all controllers drop for that moment.

Limits:
- Several real DualSense/DS4/Pro controllers inside one USB device is less common than one-per-cable; Linux handles it, but if Steam shows only one of them, set `MAX_PADS 1` or tell me and I'll add a switch that forces Xbox mode for groups.
- Not passed through: DualSense/DS4 headphone jack, speaker and mic (audio).
- With no controller connected the Pico shows up as a small "BC-250 Power Controller" device (power key only).
- Short-pressing the case button while PlayStation/Switch identities are active: the Pico re-plugs as the power-key device (~2 s), then sends the key. The controllers disappear from SteamOS at that moment - it's shutting down anyway. If the shutdown doesn't happen within 90 s, they come back.

## Pairing a controller
1. **Double-click** the case button (v9; v7-v8: hold it 2 s). The LED double-blinks: the pairing window is open
   for 60 s. Works with the console on or off; it doesn't switch the console on or off by itself.
2. Put the controller in pairing mode (DualSense: Create + PS until it flashes; DS4: Share + PS;
   Switch Pro: sync button; Xbox: hold the pair button).
3. The Pico pairs it, stores the key in flash and closes the window. If the console was off, it switches on.

Outside the window, controllers in pairing mode are ignored, so you can pair yours with a phone or PC without the
Pico taking it. Exception: Bluetooth LE controllers already bonded to the Pico (e.g. Xbox).
After that, pressing the PS/Xbox/Home button wakes the BC-250.

When the BC-250 shuts down, the Pico disconnects the controllers so they go to sleep. For 20 s after power-off, reconnecting controllers are dropped instead of waking the board (stops an instant re-power).

## SteamOS check
Run the SteamOS setup once ([`../steamos/`](../steamos/README.md), one command): KDE and Steam hold the power key, so it
adds a listener that powers off on the Pico's key (plus logind power key = power off, sleep masked). `bc250 check` shows
whether it's in place. To confirm the key arrives: `sudo evtest` → pick the "BC-250 Power Controller" or "Microsoft Controller" device → short-press the case button → you should see `KEY_POWER`. If it shows but nothing happens, check `journalctl -u systemd-logind` for the power key and any inhibitor (`systemd-inhibit --list`).

## Settings
All timings, pins, LED brightness and the controller limit are in `src/config.h`. Defaults:
`MAX_PADS 4` (also `CONFIG_BLUEPAD32_MAX_DEVICES` in `sdkconfig.h`), `LED_BRIGHTNESS_STANDBY 0` (set e.g. 8 for a faint glow when off), `BOOT_TIMEOUT_MS 180000` (0 = disable).

## Log (troubleshooting)
Everything the firmware does goes into a 16 KB RAM log that survives a Pico self-restart (cleared when the PSU is
unplugged). **Don't unplug the PSU before reading it** when something went wrong.
- **On the BC-250** (up to v12.0 only while no controller is connected), in Konsole: `sudo cat /dev/ttyACM0` prints the log, then
  new lines live (Ctrl+C to stop). Commands: `echo s | sudo tee /dev/ttyACM0` (status line),
  `p` (open pairing window), `r` (restart Bluetooth), `c` (clear log), `h` (help). From v10 they work on their own;
  up to v9 only while `sudo cat /dev/ttyACM0` runs in a second window.
- A status line is logged every 5 min: state, PSU, USB, Bluetooth health, restarts, restored keys, connected pads.

## Rebuild
The library versions are pinned in `deps.env` (Pico SDK, Bluepad32, BTstack), so a build always gives the same
firmware. On Linux / WSL:
```
sudo apt install git cmake ninja-build gcc-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib
bash firmware/build.sh        # -> firmware/build/bc250_power.uf2 (downloads the libraries once into firmware/.deps/)
```
**GitHub builds it too:** every push builds the firmware (Actions tab → the run → *Artifacts*). Pushing a version tag
publishes a **Release** with the `.uf2` file (`bc250_power_v12.0.0.uf2`; up to v11 also `…_ha.uf2`): on GitHub **Actions → Firmware → Run workflow**, type `v12.0.0`, Run (or `git tag v12.0.0 && git push origin v12.0.0`).

**Version numbers (from v12.0.0): `vMAJOR.MINOR.PATCH`** - set `BC250_FW_MAJOR` / `_MINOR` / `_PATCH` in
`CMakeLists.txt`, add a `## vX.Y.Z — <date>` section to the CHANGELOG, tag `vX.Y.Z`.
- **MAJOR** – a big release (new hardware support, something that changes how it's used): v12.6.0
- **MINOR** – new features or settings, nothing breaks: v12.1.0
- **PATCH** – fixes only: v12.0.1

The RP2350 bootrom compares only a major and a minor number when it picks a firmware slot, so the image carries
`MINOR × 100 + PATCH` as its minor (v12.1.3 → 12 / 103; PATCH 0-99). Never go below the installed version's MAJOR
(e.g. back to 0.x): the Pico would treat the update as older. Up to v11 versions were just `vN` / `vN.M`.
The Release text is that version's section in [`../CHANGELOG.md`](../CHANGELOG.md) (`## v9 — <date>`); write it before
tagging, otherwise the release step stops with an error.

## Files
- `src/main.c` – power state machine, button, TPM, LED, USB power key
- `src/buzzer.c` – optional buzzer: finding it, tone sequencer, the sounds (v12)
- `src/bt_bridge.c` – Bluepad32 platform: pairing, wake events, Xbox 360 conversion, raw passthrough for DualSense/DS4/Switch Pro
- `src/usb_device.c` – USB identities (idle / Xbox 360 / DS4 / DualSense / Switch Pro), descriptors built per group, feature reports, re-plugging
- `src/pads.c` – per-controller slots shared between the Bluetooth and USB sides
- `src/usb_xinput.c` – TinyUSB class driver for the Xbox 360 interfaces
- `src/log.c` – RAM event log + USB serial log port (v5), settings commands (v8)
- `src/net.c` – Wi-Fi, web page, Home Assistant / MQTT (v8), firmware upload (v9)
- `src/ota.c` – firmware update into the free slot, trial start, rollback (v9)
- `partition_table.json` – the two-slot flash layout (v9, `bc250_partition_table.uf2`)
- `src/settings.c` – Wi-Fi / MQTT / PIN settings in flash (v8)
- `src/dhcpd.c`, `src/dnsd.c` – addresses + captive portal for the setup Wi-Fi (v8)
- `web/` – the web pages and icon (embedded by `web/embed.cmake`)
- `build.sh`, `deps.env` – build with the pinned library versions
- `src/lwipopts.h` – network stack settings (v8)
- `src/config.h` – everything you'd tweak

## v2 changes (17 Oct 2026)
Problem seen on the real build: after a SteamOS shutdown the PSU switched off correctly, but the Pico then ignored the button until 5VSB was unplugged; and with only 5VSB present, the BC-250's rear LEDs glowed. Both happened only with the Pico's USB plugged into the BC-250.
Cause: the RP2350 forces "VBUS present" in TinyUSB, so it can't tell "host switched off" from "host asleep"; its D+ pull-up also back-feeds the unpowered BC-250 through the USB lines.
Fix:
- USB (D+ pull-up) is **off while the PSU is off**; switched on when the PSU is on **and** the BC-250's USB port has 5 V (VBUS read via CYW43 WL_GPIO2, polled every `VBUS_POLL_MS`).
- The power key is only requested when USB is enabled.
- **Watchdog while off** (`WATCHDOG_OFF_MS` 3000): restarts the Pico if it ever hangs with the PSU off; never armed while the PSU is on.
- `hardware_watchdog` added to CMakeLists.

## v3 changes (17 Oct 2026)
- The Pico's own VBUS->VSYS diode leaks 5VSB back into the BC-250's USB port while the board is off
  (back-panel LEDs glow). Fix: use a USB cable with the VBUS (red, pin 1) line cut or taped; only D+, D- and GND go through.
- `USE_VBUS_SENSE 0` (config.h): USB is enabled whenever the PSU is on, without waiting for VBUS, so it works with that cable.

## v4 changes (20 Oct 2026) - Bluetooth self-healing
Seen on the real build: after a day or so in standby the case button still worked, but controllers
could no longer wake the BC-250 until the PSU was unplugged for ~10 s (the Bluetooth side of the
CYW43 radio / BTstack had stopped, while the main loop kept running, so the 3 s watchdog never fired).
- **Bluetooth health check:** every 10 s the Pico sends the radio a harmless HCI command
  (Read Local Version Information). 3 missed answers in a row (or the stack not running for 60 s)
  -> Bluetooth is considered dead.
- **Self-restart, PSU off only:** when Bluetooth is dead the Pico restarts itself (same as unplugging
  the PSU, ~2 s). If it happens while the board is running, the restart waits until it is switched off.
  After a restart GP15 is low, so the PSU stays off; paired controllers stay saved.
  Back-off: after 3 such restarts in a row, only every 30 min.
- **Idle restart:** with the PSU off for 6 h and no controller connected, the Pico restarts anyway
  (`IDLE_RESTART_MS`, 0 = never).
- **VBUS sensing back on** (`USE_VBUS_SENSE 1`) for cables with the red wire still connected, and
  VBUS is now only polled while the PSU is on, so the CYW43 chip is left to Bluetooth in standby.
- **Debug log** (GP0, 115200): a status line every minute (`bc250: alive ... bt ready=1 hci=2 pings=.. misses=..`),
  and the reason for each restart is printed on the next boot.
- Settings: `BT_HEALTH_*`, `IDLE_RESTART_MS`, `RESTART_QUIET_MS`, `STATUS_LOG_MS` in `src/config.h`.

## v5 changes (20 Oct 2026) - Bluetooth repair while running + log on the BC-250
Seen on the real build: with the board **running**, a controller that disconnected after idling could not
reconnect (it kept searching). v4 only repaired Bluetooth after a shutdown, because restarting the whole Pico
drops GP15 and would cut the PSU.
- **Bluetooth-only restart:** the Bluetooth stack is stopped, the CYW43 radio chip is reset (its firmware is
  reloaded) and Bluepad32 is set up again. GP15 is never touched, so the board keeps running. Takes a few seconds;
  after that, pressing PS reconnects.
- **Triggers:**
  - the radio doesn't answer the 10 s health check 3 times in a row;
  - **page scan is off** (the Pico isn't reachable for controllers). The health check now uses HCI
    "Read Scan Enable", so it sees this even when the radio itself is fine. It first tries switching
    page scan back on, then restarts;
  - a controller links up but isn't ready within 20 s, or fails to connect 3 times within 60 s.
- **Limits:** at most 3 Bluetooth restarts per 30 min. If they don't help, the Pico restarts itself after the next
  power-off, as in v4.
- **Event log:** everything the firmware prints goes into a 16 KB RAM log that survives a Pico self-restart
  (cleared when the PSU is unplugged). The status line is now every 5 min; controller connects, disconnects,
  failed attempts and every repair are logged.
- **Reading the log on the BC-250:** while **no controller is connected**, the Pico also appears as a USB serial
  port ("BC-250 Power Controller log"). In SteamOS desktop mode, open Konsole:
  ```
  sudo cat /dev/ttyACM0          # prints the whole log, then new lines live; Ctrl+C to stop
  ```
  Commands (in a second Konsole while `cat` runs): `echo s | sudo tee /dev/ttyACM0` = status line,
  `echo r | sudo tee /dev/ttyACM0` = restart Bluetooth now (to test the repair), `c` = clear log, `h` = help.
  `sudo` needs a password: set one once with `passwd`.
- Settings: `BT_CONNECT_*`, `BT_RESTART_*`, `LOG_SIZE`, `STATUS_LOG_MS` in `src/config.h`.

## v6 changes (20 Oct 2026) - pairing key guard
Seen on the real build with v5: a controller that had disconnected kept "searching" and only came back after
**re-pairing**. So the Pico's Bluetooth was alive, but the controller's pairing key was gone.
Cause: Bluepad32 (`uni_bt_bredr.c`, `on_l2cap_channel_opened`) **deletes a controller's stored pairing key**
whenever opening its L2CAP channel fails once ("Removing key for device"). One unlucky reconnect is enough.
After that the controller keeps reconnecting with its key, the Pico refuses, and only re-pairing helps.
- **Key guard:** when a controller connects successfully, the Pico saves a backup of its pairing key in flash,
  in the same BTstack storage, under its own tags. It writes only when the key changes, e.g. after a re-pair;
  up to 8 controllers. Twice a second it checks that every backed-up key is still there, and puts back any key
  Bluepad32 deleted.
- Logged as `key guard: pairing key for XX:XX:... was deleted - restored it`; the status line shows `keys_restored=`.
- A controller you **re-pair** gets its new key backed up automatically. Controllers paired before v6 get a
  backup the first time they connect with v6.
- Setting: `KEY_GUARD_CHECK_MS` in `src/config.h`.

## v7 changes (6 Nov 2026) - pairing window
Before v7 the Pico paired with **any** controller put in pairing mode nearby. So pairing your controller with a
phone or PC failed: the Pico took it first, and also switched the BC-250 on.
- **Controllers in pairing mode are now ignored**, unless the pairing window is open.
- **Open the pairing window:** hold the case button **2 s** and release. The LED double-blinks fast while you
  hold, which means "release now". Then the LED **double-blinks for up to 60 s** (`PAIRING_WINDOW_MS`).
  Put the new controller in pairing mode within that time. The window closes as soon as it's paired.
  It works with the console on or off. Pairing while off still switches the console on.
- **Hold 5 s** with the console on still forces it off. Past 4.5 s the LED goes dark ("keep holding = force off"),
  and releasing between 4.5 and 5 s does nothing.
- **Already-paired controllers reconnect as before** with PS / Xbox / Home. A reconnect doesn't use pairing mode.
  Bluetooth LE controllers (e.g. Xbox) reconnect by advertising, so they're let in when already bonded to the Pico.
- Log: `ignoring XX:XX:... in pairing mode (pairing window closed ...)`, `pairing window open ...`,
  `new controller ... paired`. The log port command `p` also opens the window.
- Settings: `PAIR_HOLD_MS`, `PAIR_HOLD_MAX_MS`, `PAIRING_WINDOW_MS`, `LED_BLINK_PAIRING_MS` in `src/config.h`.

## v8 changes (6 Nov 2026) - Wi-Fi: phone page + Home Assistant, controller list, low-battery warning
The Pico 2 W's Wi-Fi is now used. Nothing secret is in the code or the repo: settings are saved in the Pico's flash.

### Set up Wi-Fi (once, from your phone)
0. **Turn Wi-Fi on:** console off, **hold the case button 8 s** until the LED stays lit, release.
   (From v11 Wi-Fi is on by default whenever the console is off, so this step is only needed in other modes.)
1. On your phone, open the Wi-Fi settings and tap **`BC250-setup`** (no password). This network only exists while the
   Pico isn't set up yet.
2. **The setup page opens by itself** (captive portal). If it doesn't, open any web address, or `http://192.168.4.1`.
3. **Tap your network** in the list, type its password, tap **Connect**. 2.4 GHz networks only.
   The Pico now **tries the network first** (v9), with `BC250-setup` still on: the page shows "Checking…" and then
   either **Connected ✓** (with its address) or what went wrong (wrong password, network not found, no address).
   On an error nothing is saved and you simply try again.
4. After "Connected ✓", `BC250-setup` disappears a few seconds later and the Pico stays on your network. Put your phone back on your normal Wi-Fi and open
   **http://bc250.local**, then use **Add to Home Screen** in the browser menu: you get a **BC-250 icon**.

If the saved network can't be reached for 5 minutes (wrong password, new router), `BC250-setup` comes back for
10 minutes so you can fix it, then the Pico tries your network again.

### When Wi-Fi is on (Settings → Wi-Fi → "Pico Wi-Fi")
From v12.6 there are two choices: **Automatic** (the table's "Only while the console is off", plus the hand-over described in
[v12.6](#v126-changes-20-dec-2026---the-phone-page-works-with-the-console-on)) and **Off** ("Never"). "Always" and "Only when I
turn it on" became Automatic. Up to v12.5:

| Mode | Wi-Fi runs | Good for |
|---|---|---|
| **Only when I turn it on** (default up to v10) | after holding the case button 8 s (console off); off again 30 min after the page was last used | rarely using the page; nothing runs in the background |
| **Only while the console is off** (default from v11) | whenever the console is off; once switched on, off 15 s after the console has fully started (v12.5.1; at most 195 s after power-on) | power on from the phone / Home Assistant, never disturbing controllers during play |
| **Always** | always | page and Home Assistant always reachable |
| **Never** | never | no Wi-Fi at all |

Holding the case button 8 s (console off) turns Wi-Fi on for 30 min **in every mode**, so you can always get back to
the page. From v9 the same happens by itself when the Pico gets power (PSU plugged in / 5 V standby back; not in
"Never") and after a new firmware is installed, over USB or from the page. A fresh Pico therefore shows
`BC250-setup` right after flashing, without the 8 s hold. Pico self-restarts (v4) don't turn it on. The main page shows when Wi-Fi will switch off.

### The page (http://bc250.local or the home-screen icon)
- **Power on / Shut down** (clean), status and the lowest controller battery.
- **Controllers:** every controller paired with the Pico, connected or not, with its battery.
  **+ Pair a new controller** opens the 60 s pairing window and shows a countdown and the result
  ("✓ DualSense paired"). **Forget** removes a controller, which then needs pairing again.
- Bottom: **Settings** (Wi-Fi network from a list, PIN, Home Assistant). **Force off:** hold the power button 5 s (v12.5).
  From v11 Settings is a short menu showing each current value, with one page per section: Wi-Fi, Turn off when not
  used, PIN, Sounds (v12), Home Assistant, Firmware (`/settings/wifi`, `/settings/power`, `/settings/pin`,
  `/settings/ha`, `/settings/firmware`). Each page has its own Save and only sends its own fields.
- **PIN** (optional, in Settings): then the buttons and settings ask for it once per phone. Without it, anyone on
  your Wi-Fi can use the buttons.
- If `bc250.local` doesn't open (some Android phones), use the address shown in your router's device list ("bc250").

### Home Assistant (optional)
From v12 built into the one firmware file and **off by default**: Settings → Home Assistant → **On**, then the broker.
(Up to v11 it needed the separate `bc250_power_vX_ha.uf2`.)
Home Assistant itself can run on a Raspberry Pi 5 (Home Assistant OS); add the **Mosquitto broker** add-on and the
**MQTT** integration. For Apple Home, add Home Assistant's **HomeKit Bridge** integration and include the BC-250's
power switch.

Settings → **Home Assistant (MQTT)**: broker address (+ user / password). The BC-250 then appears in Home Assistant
by itself as a device **"BC-250"**: **Power** switch (on = power on, off = clean shutdown), **Force off** and
**Pair a new controller** buttons, **State**, **Controllers** and **Controller battery** sensors.
Topics: `bc250/<id>/state` (JSON), `bc250/<id>/cmd/power|force_off|pair`, `bc250/<id>/availability`.

### Low-battery warning
For DualSense / DualShock (they report their battery): at **20 % or less** the controller **rumbles briefly**
(again every 10 min) and the **button LED blinks dark briefly every 3 s** while the console is on.
Switch Pro / 8BitDo don't report battery to the Pico. **Xbox (v11):** shows a level - full / medium / low / critical
- plus "charging" or "USB powered" (the controller only reports those four steps; for the summary and Home Assistant
they count as 100 / 70 / 40 / 10 %). Critical triggers the low-battery warning too.

### Also possible from the BC-250 (log port; up to v12.0 only while no controller is connected)
`echo 'wifi NETWORK|PASSWORD' | sudo tee /dev/ttyACM0`, `wifi on` (turn on now, 30 min),
`wifi request` / `wifi whileoff` / `wifi always` / `wifi off` (the mode), `wifi setup` (forget the network, start `BC250-setup`), `mqtt HOST[:PORT] [USER|PASSWORD]`, `mqtt on` / `mqtt off` (v12: off keeps the broker),
`sound loud|medium|quiet|off`, `beep`, `buzzer` / `buzzer on` / `buzzer auto` (v12), `pin 1234`, `pin off`, `net` (status). Answers appear in `sudo cat /dev/ttyACM0`.

### Notes
- **Wi-Fi and Bluetooth share one radio chip.** If controllers lag with "Always", use "Only while the console is off".
- In "Always" / "Only while the console is off", Wi-Fi adds a little standby power (that's what makes "Power on" work).
- **Home Assistant** only sees the BC-250 while Wi-Fi is on: use "Always" or "Only while the console is off" with it.
- A Bluetooth repair (v5) resets the radio chip; Wi-Fi drops for a few seconds and reconnects by itself.
- `BC250-setup` is open (no password) so setup needs no typing; it only exists until a network is saved, and only
  then (no network saved yet) does saving work without a PIN. To give it a password, set `SETUP_HOTSPOT_PASSWORD`
  (8+ characters) in `src/config.h`.
- Web pages are normal files in `firmware/web/` (HTML/CSS/JS + icon); the build embeds them (`web/embed.cmake`).
  Edit them there and rebuild.
- Code: `src/net.c` (Wi-Fi, web server, Home Assistant), `src/settings.c` (settings in flash), `src/dhcpd.c` +
  `src/dnsd.c` (addresses + captive portal on `BC250-setup`), `src/lwipopts.h` (network stack).
  `CMakeLists.txt` switches Bluepad32 to the Wi-Fi driver variant without modifying Bluepad32.
- The controller list remembers up to 8 controllers (key guard table, now with name and type).
- Settings: `LOW_BATTERY_*`, `SETUP_HOTSPOT_*`, `WIFI_FAIL_TO_SETUP_MS`, `WIFI_HOLD_MS`, `WIFI_REQUEST_MS`,
  `WIFI_WHILE_OFF_GRACE_MS` in `src/config.h`.

## v9 changes (13 Nov 2026) - Wi-Fi setup checks the connection first, firmware update from the page

### Wi-Fi setup checks the connection first
Before v9, **Connect** on the setup page saved the network and closed `BC250-setup` at once. With a typo in the
password you only found out by waiting 5 minutes for `BC250-setup` to come back.
- **Connect now checks first:** the Pico joins the chosen network while `BC250-setup` keeps running (the radio can
  do both at once), for up to 30 s (`WIFI_TEST_MS`).
  - **Works:** the network is saved, the page shows **Connected ✓** and the BC-250's address, and the hotspot closes
    a few seconds after the page has shown that (at most 90 s, `WIFI_TEST_SHOW_MS`). The connection made during the
    check is kept.
  - **Fails:** nothing is saved, the hotspot stays, the page says why: *wrong password*, *network not found*,
    *the network refused the connection*, *joined, but the router gave no address*, *no answer*. Fix and press
    Connect again. **Save anyway (connect later)** keeps the old behaviour (e.g. router switched off right now).
- The radio has one channel, so the hotspot has to follow the home network's channel during the check. To avoid
  the phone dropping off, `BC250-setup` now starts on the channel of the saved network, else of the strongest
  network around. If the phone still drops off for a moment, the page says so; it continues once the phone is back
  on `BC250-setup`.
- New API: `POST /api/wifi_test` (ssid, pass; same PIN rule as saving settings in setup), `GET /api/wifi_test`
  (state `idle` / `checking` / `ok` / `failed`, reason or address; never the password).
- Log: `checking 'NET' (setup hotspot stays on)`, `check ok - 'NET' works, address ...; saving it`,
  `check of 'NET' failed: wrong password - nothing saved, setup hotspot stays on`.
- Settings: `WIFI_TEST_MS`, `WIFI_TEST_SHOW_MS` in `src/config.h`.

### Firmware update from the page
**Settings → Firmware** shows the running version and its slot (A or B). Choose a `.uf2` file from a GitHub
Release, tap **Update firmware**:
1. The file is sent to the Pico (progress bar) and written into the **other slot** while the current firmware keeps
   running. The console can stay on from v12.6 (older firmware: it must be off, the restart would cut the PSU).
2. The Pico restarts into the new firmware (about 20 s). The page waits and then shows **Updated to vX ✓**.
3. The new firmware starts **on trial**. It keeps itself only once it has run for 10 s with Bluetooth working
   (`OTA_BUY_AFTER_MS`). If it hangs, crashes or Bluetooth doesn't come up within 60 s (`OTA_BUY_DEADLINE_MS`), the
   Pico **goes back to the previous firmware by itself**, and the page says so.

Safety checks:
- Only real BC-250 firmware files with web update are accepted (the file must contain the firmware's update marker),
  so an update can't install something you couldn't update again from the page. Wrong chip / damaged / incomplete
  files are refused and nothing changes.
- Each firmware carries a SHA-256 hash; the RP2350 bootrom refuses a corrupted one and starts the old slot.
- Settings, Wi-Fi and paired controllers live outside both slots and are never touched.
- With a PIN set, the update asks for it. Over the open `BC250-setup` Wi-Fi, updates are refused unless a PIN is set.
- After an update (or a rollback) Wi-Fi stays on for 30 min, in every Wi-Fi mode, so the page can show the result.

How it works (RP2350 bootrom): `partition_table.json` defines slots **A** (2040 KB) and **B** (2032 KB); the last
16 KB of flash (settings / pairing keys) are outside both. The firmware carries that table (`pt_embed.cmake` →
`generated/pt_data.h`). Copied over USB onto a Pico without slots, it lands at the start of flash; on its first
start (`ota_setup_slots()`) it copies itself into slot B, compares the copy byte for byte, then - from RAM, interrupts
off - writes the partition table over the first 4 KB of flash and restarts into slot B. Slot A is then free for the
first page update. The firmware is built as a "try before you buy" image
with a version number (`BC250_FW_MAJOR` / `BC250_FW_MINOR` in `CMakeLists.txt`, image version 9.0 for v9) and a hash.
The bootrom starts the slot with the higher version; after a successful update the Pico also makes sure the new slot
wins when versions are equal (reinstalling the same version) or older (going back on purpose).
**Raise the version for every release** (v9 → v9.1 or v10); the release workflow refuses a tag that doesn't match.

USB still works at any time (BOOTSEL, copy only the firmware file - the layout stays). A firmware copied over USB
is kept at once (no trial), so you can unplug the Pico right after copying.

- Log: `update: receiving ...`, `update: 25 %` ..., `restarting into it`, then from the new firmware
  `started on trial`, `runs fine - kept (slot B)`, or from the old one `the new firmware did not run properly -
  back on v9 (slot A)`.
- API: `POST /api/update` (body = the .uf2 file, `X-PIN` header if a PIN is set); `/api/status` has
  `fw: {version, slot, web_update, trial, busy, msg}`.
- Settings: `OTA_BUY_AFTER_MS`, `OTA_BUY_DEADLINE_MS` in `src/config.h`.

### Pairing window by double click
The pairing window now opens with a **double click** of the case button instead of holding it 2 s. Single clicks
work as before but act 0.4 s after release (the Pico waits for a possible second click); a press longer than 0.6 s
acts at once. Holding 5 s (force off, console on) and 8 s (Wi-Fi on, console off) are unchanged; the 2 s hold and
its LED flicker are gone. The page's **+ Pair a new controller** and the log port `p` still open the window too.
Settings: `CLICK_MAX_MS`, `DOUBLE_CLICK_MS`, `FORCE_OFF_WARN_MS` (was `PAIR_HOLD_MAX_MS`) in `src/config.h`.

### Wi-Fi on at power-up and after a firmware install
When the Pico gets power (5 V standby switched on, PSU plugged in) or runs a newly installed firmware (USB or page,
also after a rollback), Wi-Fi turns on for 30 min after the last use of the page, exactly like holding the case
button 8 s. So a freshly flashed Pico offers `BC250-setup` straight away, and a set-up one is reachable at
`http://bc250.local` after a power cut. The "Never" mode skips the power-up case (a firmware install still turns it
on, to show the result). Log: `wifi: power-on` / `wifi: new firmware`, then `wifi: turned on for 30 min`.

## v10 changes (27 Nov 2026) - Bluetooth LE (Xbox) reconnect fix
Seen on the real build with v9: the Xbox controller went to sleep while the console was running. On the next
reconnect the link dropped (reason 0x08) while the Pico was reading the controller's device info. After that,
every reconnect looked connected but did nothing, and the controller switched off after 20 s:
```
Re-encryption complete, success
Requesting device information
Failed to set device information client: 0xc
Device cannot connect in time, deleting:
```
Cause: BTstack's Device Information client (`device_information_service_client.c`) has a single client. If the
link drops in the middle of its read, it keeps the old connection handle. The next BLE link gets the same handle
(0x40), so every new query is refused with 0x0C. Bluepad32 (`uni_bt_le.c`) only logs that and never starts the HID
part. The v5 self-repair didn't notice, because it only counted Classic connections (`conn_fail=0`).
- **Reset on drop:** when a BLE controller drops before it is ready, the Pico resets the Device Information client
  (`device_information_service_client_init()`). The reset is deferred to the BTstack run loop, so it runs after
  every handler of that disconnect. Log: `BLE controller dropped before it was ready (N in a row) - device-info
  client reset`.
- **Self-repair sees BLE:** BLE connection completes and failures are counted (`bc250: BLE link up with ...`).
  `BT_LE_FAILS_MAX` (2) drops in a row before ready, however far apart, restart Bluetooth. A controller that gets
  ready resets the count. The usual limit of 3 Bluetooth restarts per 30 min applies.
- **Fix:** the "linked up but not ready" flag is now cleared when a controller becomes ready. Before, a good Classic
  connect could trigger a Bluetooth restart 20 s later.
- **Log port:** commands are read even when nobody holds the port open, so `echo r | sudo tee /dev/ttyACM0` works
  on its own. Lines starting with `[` (the log echoed back by the terminal) are ignored.
- Setting: `BT_LE_FAILS_MAX` in `src/config.h`.
- Workaround on v9: with the controller off, run `sudo cat /dev/ttyACM0` in one window and
  `echo r | sudo tee /dev/ttyACM0` in a second, then press Xbox.

## v11 changes (9 Dec 2026) - turn off when not used
New setting **Settings → "Turn off when not used"**: Never (default), 15 min, 30 min, 1 h, 2 h or 3 h.
When the console is on and no controller has been used for that long, the Pico shuts it down the clean way, exactly like
a short press of the case button (USB power key → SteamOS shuts down → PSU off).
- **What counts as use:** a controller button, a stick or trigger moved clearly (small drift and noise don't count,
  `AUTO_OFF_AXIS_MOVE`), a controller connecting, the case button, **using the phone page** (opening a page,
  pressing a button, saving; since v12.5 a page that is only open doesn't count, so a forgotten browser tab can't keep
  the console on), and **SSH in use** (not just open) with the
  SteamOS setup from [`../steamos/`](../steamos/README.md) installed on the BC-250 (sends `busy` every minute). The count starts when the console is up (TPM high)
  and starts over whenever the setting is changed.
- **Warning:** 1 minute before (`AUTO_OFF_WARN_MS`), every connected controller rumbles. Touch anything and it keeps
  running; the log says `auto-off: used again - not turning off`.
- **Otherwise the Pico only sees the Bluetooth controllers.** Keyboard, mouse, a wired controller on the BC-250, or a film
  playing don't count, so with those the console shuts down after the set time anyway. Choose Never or a long time if
  you use it like that. With no controller connected the count runs too (that is "not used").
- If SteamOS ignores the power key (90 s), the console stays on and the count starts over.
- The main page shows the time left (`turns off after N min without use`, the last minute in seconds).
- **Phone page / SSH:** the page only reaches the Pico while its Wi-Fi is on, which in the default mode ("Only while
  the console is off") isn't the case during use. The SSH helper uses the USB log port (only there while no controller
  is connected), else Wi-Fi; with a controller connected and Wi-Fi off it can't get through.
- **Log port:** `autooff 60` (minutes, 1-1440), `autooff off`, `busy` (counts as use now), `ready` (v12.5: the BC-250 has fully started). Log lines: `auto-off: not used for 59 min - turning off
  in 60 s unless a controller is used`, `auto-off: not used for 60 min - shutting down`.
- API: `/api/busy` (GET or POST, no PIN) counts as use; `/api/settings` has `auto_off` (minutes, 0 = never; also accepted in POST); `/api/status` has
  `auto_off: {min, in}` (`in` = seconds left, -1 = not counting).
- The setting sits in the settings record's spare bytes, so all saved settings stay when updating from v8-v10.
- Settings: `AUTO_OFF_WARN_MS`, `AUTO_OFF_AXIS_MOVE`, `AUTO_OFF_MAX_MIN` in `src/config.h`.

### Wi-Fi default: only while the console is off
A fresh Pico (nothing saved) now uses **Only while the console is off**: Wi-Fi runs whenever the console is off
(page and Home Assistant reachable, "Power on" from the phone works) and goes off 15 s after the console switches on,
so it never shares the radio with the controllers during play. Before v11 the default was "Only when I turn it on".
A Pico that already has a saved mode keeps it: change it once in Settings → "Wi-Fi is on".

### Go back to the previous firmware
**Settings → Firmware → Go back to vX.** After an update, the firmware from before it stays in the other slot until
the next update overwrites it. The button starts that one again (console off, PIN if set, about 20 s):
- The Pico checks the other slot first: a BC-250 firmware with web update, for this chip, and one that has run before
  (a firmware that was rejected while on trial can't be started, so the button isn't offered then). The page shows
  its version (read from the image header), e.g. `v10` or `v10-ha`.
- Then it erases the first 4 KB of the running slot, so the bootrom no longer finds the newer firmware, and restarts
  into the other slot. **The newer firmware is gone after that**: install its `.uf2` again to return to it.
- Going back to v9/v10: those don't know about going back, so their page simply shows their version afterwards.
- API: `POST /api/rollback` (PIN, console off); `/api/status` → `fw.prev: {version, slot, ok, why}`.
  Log: `going back to the previous firmware v10 (slot A) - v11 in slot B is removed`.
- Going back by file still works too: install the older `.uf2` from the page as an update.

### Fix: pages larger than the send buffer
Before, each page went out in one piece; a page bigger than the network send buffer (11.4 KB) arrived empty
(`ERR_CONTENT_LENGTH_MISMATCH`). The Settings page passed that size in v11. Pages are now sent in pieces as the
browser acknowledges them, whatever their size.

### Settings split into pages
The Settings page had grown too long. It is now a menu (current value of each section) with one page per section:
Wi-Fi, Turn off when not used, PIN, Home Assistant (only with the HA firmware) and Firmware. Each has its own Save and
sends only its own fields (the Pico already accepted partial saves). Files: `web/settings.html` (menu) and
`web/settings-<section>.html`; the Pico serves `/settings/<section>`. Shared helpers in `web/app.js`.

### Status, log and smaller improvements to the pages
- **Settings → Status:** firmware, console state, uptime, Pico self-restarts; Bluetooth (working / not ready, when the
  radio last answered, connects and failed connects, repairs, restored pairing keys); Wi-Fi (network, address,
  signal); Home Assistant broker connected or not. Refreshes every 5 s. When something needs attention (Bluetooth not
  ready or repairs gave up, weak Wi-Fi below -80 dBm, Home Assistant set but not connected), the menu shows a red dot
  and the first warning. API: `GET /api/diag` (no PIN).
- **Settings → Log:** the Pico's 16 KB event log in the browser, newest at the bottom, with Refresh and Copy - no
  Konsole, `sudo` or disconnected controllers needed. API: `GET /api/log` (PIN, plain text).
- **Wi-Fi page:** signal bars and a lock for each network in the list, the Pico's address and signal, Show/Hide for
  the password. "Wi-Fi is on" saves as soon as you pick it.
- **Turn off when not used:** saves as soon as you pick it (no Save button). The menu shows the countdown while the
  console runs ("Turns off in 42 min unless used").
- **Home Assistant page:** **Test connection** tries the broker with what you typed, without saving: "Connected ✓",
  "Wrong user or password", "Address not found" or "No answer - check the address and port" (10 s). An empty password
  field uses the saved password. API: `POST /api/mqtt_test` (PIN), then `GET /api/mqtt_test` for the result.
- **PIN:** digits only, 4-15 (checked on the page and by the Pico; PINs set before stay valid).
- Leaving a page with typed but unsaved changes asks first.
- **Firmware update progress:** one bar over three steps - **Send** (real upload progress, speed and time left),
  **Restart** (counts down the usual ~20 s, says so when it takes longer), **Check** (the new firmware's trial, ~10 s) -
  with a spinner, ending in "Updated to vX ✓" or what went wrong. "Go back" shows Restart and Check the same way.
- **Main page:** one line under the controller count sums up the Status page - "All fine · Wi-Fi ▂▄▆ · Pico up 2 h", or
  a red dot and the first warning. Tap it for the Status page. Checked every 10 s.

### Xbox battery
The Xbox controller sends its battery now and then (report 4), and Bluepad32 clears its data before every report, so
the value was overwritten with "unknown" right away. It was also read wrongly: that byte isn't a 0-255 level but flags
(online, charging, power source: USB / AA batteries / Play & Charge, level 0-3; see xpadneo `docs/reports`). The Pico
now keeps the last battery report and decodes it: the controller list shows "battery medium", "battery low ·
charging" or "USB powered". A controller connecting to a slot no longer shows the previous controller's battery.

### Important log lines kept through power cuts
The 16 KB log lives in RAM and is lost when the PSU is unplugged. The important lines - problems, restarts and their
reason, PSU on/off, updates, "going back", auto-off shutdowns - are now also saved to flash and shown on
**Settings → Log → Kept through power cuts** (about 4 KB, oldest dropped first; **Clear** empties it).
- Where: one 4 KB flash sector right after firmware slot B (`PICO_FLASH_SIZE_BYTES - 16 KB`), outside both slots and
  outside the Bluetooth / settings storage. The build checks both (`_Static_assert`). Updates over the page or USB
  don't touch it.
- Flash wear: a burst of lines is written 3 s after its last line, at most once a minute (once an hour after 20
  writes since the Pico started). A line that repeats (e.g. an MQTT retry every 30 s) is kept once with a count
  ("(100 times)") and only costs a write per hour. Start notes ("power controller starting") also wait up to an hour.
- A self-restart writes the kept lines first, so its reason survives. A power cut can lose the last minute.
- Times are seconds since that start of the Pico ("power controller starting" marks each start).
- API: `GET /api/log_kept` (PIN, plain text), `POST /api/log_kept/clear` (PIN).

## v12 changes (11 Dec 2026) - buzzer, one firmware file, Wi-Fi on/off from the controller
**Not tested on real hardware yet.**

### One firmware file (Home Assistant built in, off by default)
Up to v11 Home Assistant needed its own file (`bc250_power_vX_ha.uf2`). Now there is only `bc250_power_v12.0.0.uf2`, with
the MQTT code always in it (+18 KB, plenty of room in the 2 MB slot).
- Settings → **Home Assistant**: **Off** (default) / **On**. Off = no MQTT client at all; the broker address, user and
  password are kept for when you switch it on again. Switching off tells Home Assistant first (`availability` →
  `offline`), so the device shows "unavailable" instead of its last state.
- **Coming from v8-v11:** a broker that was saved (i.e. you ran `…_ha.uf2`) means Home Assistant stays **on**;
  otherwise it starts off.
- The version is now just `v12` (no `-ha`). The firmware page no longer asks when switching between the two files.
- Log port: `mqtt on`, `mqtt off` (keeps the broker), `mqtt HOST[:PORT] [USER|PASSWORD]` (saves it and switches on).
- API: `/api/settings` has `ha_on` (also accepted in POST, `0`/`1`); `/api/diag` → `mqtt: {on, set, connected}`
  (was `ha` = "this firmware has it").

### Buzzer (optional)
For the passive piezo from the plan (**KY-006**): **S → GP18** (pin 24), **− → GND** (pin 23 or 38), middle pin empty.
Driven straight from the pin's PWM (a piezo takes almost no current). Without a buzzer everything works as before.

**Louder (v12.0.2):** move **−** from GND to **GP19** (pin 25, right next to pin 24). The Pico then drives both legs in
turn, so the piezo gets 6.6 V peak to peak instead of 3.3 V: about twice as loud (+6 dB), no extra parts.
`BUZZER_PIN_B 19` in `src/config.h` (−1 = off). With − on GND it still works as before. Both pins also drive at
12 mA with fast edges (v12.0.2).

**Found by itself:** at every start the Pico pulls GP18 low, lets go with only the internal pull-up and times how long
the pin takes to read high. A bare pin is high within ~1 µs; a piezo (a small capacitor, a few nF) takes 0.1–5 ms; a
buzzer behind an NPN transistor (PCB v13 option B) never gets there. Still low after 40 µs (`BUZZER_DETECT_US`) =
found. Three tries, the middle one counts. Log: `buzzer: found on GP18 (the pin took 830 us to read high)` or
`buzzer: none found on GP18 - sounds disabled`.
- **Settings → Sounds** shows "Found on GP18 ✓" or how to connect one, with **Check again** (no restart needed after
  plugging it in) and **"I have one connected: always use it"** for a buzzer the check can't see (e.g. a module that
  sounds on LOW behind a PNP transistor; then also set `BUZZER_ACTIVE_LOW 1`).
- **Without a buzzer** the menu item is greyed out with "No buzzer connected" (it still opens, to explain and to check
  again), and the volume and Test controls on the page are greyed out and disabled.

**Volume (v12.4):** Loud (default, "Normal" up to v12.3) / Medium / Quiet / Off, and **Test**. Medium and Quiet =
shorter pulses at the same pitch (`BUZZER_DUTY_MEDIUM` 14 %, `BUZZER_DUTY_QUIET` 6 % instead of 50 %). Tones stay at 1.2–3.8 kHz, where a piezo is loud.

| Event | Sound |
|---|---|
| Power on (button, controller, page or Home Assistant) | one clean beep (250 ms, v12.0.3) |
| Click → shutdown key sent (also a second click while shutting down) | short falling chirp |
| Click ignored (still booting, or USB not connected so the key can't be sent) | one low short buzz |
| Pairing window opens (double click, page, Home Assistant or log port) | two short beeps |
| Controller paired | three-note "ok" |
| Pairing window closed, nothing paired | one low beep |
| Holding past 4.5 s with the console on (force-off warning) | tick every 0.25 s until 5 s |
| Hold 5 s → force off | long low tone |
| Holding the case button reaches 8 s (console off) = "let go now: Wi-Fi on" (with the LED staying lit) | two high beeps |
| "Turn off when not used": 1 minute left | three beeps (with the controller rumble) |

Power-on from a controller, the page or Home Assistant makes no sound (only things you did at the case, plus pairing
and the auto-off warning).
- Log port: `sound loud|medium|quiet|off`, `beep` (test), `buzzer` (check again + status), `buzzer on` (always use it),
  `buzzer auto` (only when found).
- API: `/api/settings` has `sound` (0 loud, 1 quiet, 2 off, 3 medium) and `buzzer: {mode, found, usable, pin}`; POST accepts
  `sound` and `buzzer_mode` (0 only when found, 1 always). `POST /api/beep` (PIN; optional `sound` = volume to test
  before saving), `POST /api/buzzer_check` (PIN; checks again, answers `found`). `/api/diag` → `buzzer: {found, usable, sound}`.
- Settings storage: the v12 settings (Home Assistant on/off, volume, buzzer mode + spare bytes) are saved under a
  second flash tag, so the v8-v11 record stays as it was and an older firmware still reads it.
- Settings: `BUZZER_PIN`, `BUZZER_ACTIVE_LOW`, `BUZZER_DUTY_LOUD` / `_MEDIUM` / `_QUIET`, `BUZZER_DETECT_US`,
  `BUZZER_DETECT_MAX_US` in `src/config.h`.

### Fix: v11 never started from a firmware slot
Seen on the real Pico: page update to v12 → progress reached "Check", then the Pico was back on the old v11 with "the
previous firmware never started properly". Cause (from v11's kept log): `keep_load()` read the flash sector at
`XIP_BASE + KEEP_OFFSET`. On the RP2350 the bootrom maps `XIP_BASE` to the start of the running slot (address
translation, window = slot size), so that address lies past the slot → bus fault at start-up, before anything else
ran; the trial watchdog then sent the Pico back to the other slot. It now reads `XIP_NOCACHE_NOALLOC_NOTRANSLATE_BASE +
KEEP_OFFSET` (the real flash address), as BTstack's flash store does. Every release v11 build has this bug (only an
earlier v11 test build without the kept log runs); the old slot-A firmware stays usable, so nothing is bricked.

### Fix: Bluetooth hogged the radio (uploads broke off, page froze)
Seen on the real Pico (12 Dec 2026): page uploads stopped after a few hundred KB; pinging the page during an upload
showed ~3 s freezes every ~5 s; after saving settings, rejoining Wi-Fi failed with "network not found" for minutes.
Cause: the CYW43 has one radio for Wi-Fi and Bluetooth, and Bluepad32 searches for new controllers all the time - a
BR/EDR periodic inquiry (3.84 s of every 4-5 s) plus a BLE scan with window = interval (100 %). Wi-Fi got almost no
air time.
- New (`bt_radio_task()` in `bt_bridge.c`): **no inquiry outside the pairing window**; the BLE scan stays on at
  `BT_LE_SCAN_IDLE_WINDOW` / `BT_LE_SCAN_IDLE_INTERVAL` (30 ms every 300 ms, ~10 %). While the pairing window is open:
  full search as before. Re-applied after every Bluetooth (re)start. Log: `radio: search for new controllers off`.
- Paired controllers still reconnect: DualSense / DS4 / Switch Pro page the Pico (page scan, unchanged); a bonded Xbox
  controller advertises when its button is pressed and is caught by the 10 % BLE scan (may take a moment longer).
  **Test after updating:** wake the console with each controller's PS / Xbox / Home button.
- Result on the real Pico: a 1.6 MB upload in ~9 s (~180 KB/s), no freezes.
- An upload connection now waits 15 s (was 5 s) without data before giving up, and logs `update: no data for 15 s`.

**Known issue (fixed in v12.6):** after a page update the Pico logs `installed over USB - kept` instead of `started on
trial`: the marker the old firmware leaves in watchdog scratch 3 doesn't survive the bootrom's reboot into the new
slot. So a page update is kept at once. A firmware that crashes at start-up still goes back by itself (the bootrom's
trial watchdog, seen with v11 → v12); one that starts but whose Bluetooth doesn't work is not rolled back. Also the
firmware page says "the previous firmware never started properly" for a slot that ran fine (the image's try-before-
you-buy flag is read as "never kept"), which blocks "Go back".

## v12.1 changes (17 Dec 2026) - log port open with controllers connected
Not tested on real hardware yet. Up to v12.0 the USB log port was only there while no controller was connected, so
SteamOS couldn't reach the Pico during play (Wi-Fi is normally off then).
- **Every USB identity now has the log port** (Xbox 360, DualShock 4, DualSense, Switch Pro). It comes after the
  controllers, so their interfaces, endpoints, reports and USB IDs are the same as before. What does change: two more
  interfaces, and the device class is "composite" (EF/02/01) instead of 00.
- A controller joining or leaving still re-plugs USB (~0.5 s), which closes the port for that moment.
- On the BC-250, re-run `steamos/install.sh` once: the old rule for `/dev/bc250` only knew the Pico's own USB IDs.
- Log: `USB now presents: 1 x DualSense + log port`.
- The setting uses one of the spare bytes of the v12 settings, so everything saved stays.

### Fix (v12.1.1): "Can't go back ... never started properly" after every update
A firmware file has two info blocks, each with a trial flag: one at the start, one (with the hash) at the end. When a
firmware is kept, the bootrom clears the flag in the last one only. `prev_scan()` in `src/ota.c` read the first one, so
every previous firmware looked as if it had never been kept. It now follows the blocks to the last one.

### Longer Bluetooth LE timeout, signal in the log (v12.1.2)
Seen on the real build (17 Dec 2026, v12.1.1): after 47 min of play the Xbox controller dropped twice within 90 s, reason
0x08 (connection timeout), signal about -79 dBm instead of -60. BTstack's default link timeout is only 720 ms.
- The Pico now asks for **4 s** (`BT_LE_LINK_TIMEOUT_MS`). If the controller sets a shorter one after connecting, the Pico
  asks again (at most twice per connection). Log: `BLE link up with ... (timeout 4000 ms)`, `BLE link settings now: ...`.
- The last buttons and sticks stay held during a gap. DualSense, DS4 and Switch Pro (Classic Bluetooth) are unchanged.
- The signal is measured every 5 s (`BT_LE_RSSI_PERIOD_MS`). On a drop: `BLE link ... lost (controller not heard any
  more): signal last -82 dBm, weakest -88 dBm, battery 40 %, timeout 4000 ms` (also kept in flash). The status line has
  `signal=-60dBm(weakest -71)`.

## v12.2 changes (18 Dec 2026) - settings in Game Mode (Decky plugin)
Not tested on real hardware yet. The plugin is in [`../steamos/decky`](../steamos/README.md#decky-plugin).
- The USB protocol of the plugin was replaced in v12.6 (`net_usb_http()`).
- `/api/status`: `wifi.on` (Wi-Fi running now) and `sig` per controller (dBm, 0 = unknown; Xbox only).
- Opening the log port shows one greeting line that isn't stored in the log. `h` still prints the help.

## v12.3 changes (18 Dec 2026) - last battery level of disconnected controllers
Not tested on real hardware yet.
- When a controller disconnects, its battery level is saved with the controller's entry (key guard table, in two bytes
  that were spare, so saved controllers stay). It's written only if the level changed. The page and the Decky panel show
  `last: ...` while it isn't connected, and also right after connecting, until it reports its level.
- Not saved if the power is cut while it is connected, or if it reported nothing (Switch Pro, 8BitDo, on the cable):
  then the older level stays.
- `/api/status`, per controller: `last` (%, -1 = unknown) and `last_lvl` (Xbox: full / medium / low / critical).

### Fix: Xbox battery never showed (v12.3.1)
Seen on the real Pico: an Xbox controller (PID 0b13, firmware 5.9) connected for minutes, battery unknown. The v11 fix
decodes report 4, which only older controller firmware (Classic Bluetooth) sends. Over Bluetooth LE the level is in the
standard Battery Service: the Pico reads characteristic 0x2A19 once the controller is ready and then every 5 min
(`BT_LE_BATTERY_PERIOD_MS`). It is an exact %, so the page shows `70 %` instead of `battery medium`, and 20 % or less gives
the low-battery warning. Other Bluetooth LE controllers with a Battery Service work too. Log: `... battery 70 %`.

## v12.6 changes (20 Dec 2026) - the phone page works with the console on
Tested on a PC (the real network code, SteamOS service and page, with simulated Wi-Fi and USB), **not on real hardware yet**.
Needs `steamos/install.sh` again ([bc250-page service](../steamos/README.md#phone-page-while-the-console-is-on)). Without it
everything works as in v12.5.
- **Who shows the page:** console off = the Pico over its Wi-Fi; console on = SteamOS, which passes every request on over USB.
  The Pico's Wi-Fi is off then. The open page knows both addresses and goes on with the one that answers.
- **Wi-Fi comes on before the console goes away:** when the shutdown starts (key sent, or `page bye` from SteamOS), and while the
  case button or the page's power button is held longer than a click (`WIFI_PREPARE_MS`). Force off still cuts at exactly 5 s.
- **Frozen console:** SteamOS says `page ADDRESS` every 4 s. After 15 s of silence (`PAGE_LOST_MS`) the Pico turns Wi-Fi on and
  the page shows "Not responding", so you can force it off from the phone. Log: `page: lost the SteamOS page ...`.
- **Test connection / new network over USB:** joins, tries google.com (`USB_TEST_HOST`), and SteamOS opens the Pico's page. A new
  network is saved only if joining works. The search for networks also works while Wi-Fi is off.
- **Firmware over USB while the console is on:** `POST /api/fw_begin` (len), `fw_data` (off, d = base64url, 768 bytes), `fw_end` (ver), only
  from programs on the console. It goes into the free slot. With `now=1` the Pico restarts into it right away (answer `"live":true`),
  else, or if that firmware can't keep the console on, `OTA_STAGED_DELAY_MS` after the console went off (`fw.staged` in `/api/status`).
  If the console goes off half way, nothing is installed.
- **The console stays on while the Pico restarts:** the RP2350 can latch a pin (pad isolation). PS_ON (GP15) is latched before the
  restart (`app_before_restart()` in `main.c`) and holds its level through every reset of the chip; only a power cut clears it. The new
  firmware finds a mark in POWMAN scratch 1, takes over as "running" and lets the latch go only after its trial, so a crash during
  the trial doesn't cut the power either. Only for firmware that contains `BC250-POWER-KEEPS-CONSOLE-ON-1`. "Go back" still needs
  the console off. Log: `the console stayed on during the restart`.
- **Watchdog also while the console is on** (`WATCHDOG_ON_MS` 8000; off: `WATCHDOG_OFF_MS` 3000). PS_ON stays latched the whole time the
  console is on, so a watchdog restart doesn't cut it. POWMAN scratch 3 tells a planned restart (update) from a hang; after a hang
  `/api/status` has `hang_restart: true` and the log `the Pico had stopped, the watchdog restarted it`. The Decky plugin shows a message.
- **Trial after a page update works now.** The mark for it was in watchdog scratch 3, which the bootrom overwrites; it is in POWMAN
  scratch 0 now.
- **Wi-Fi modes:** Automatic / Off. **Home Assistant is hidden** and doesn't run; saved broker settings stay
  (`FEATURE_HOME_ASSISTANT` in `src/config.h`).
- **Theme button:** System / Light / Dark.
- **Controller lag:** the log no longer goes to the debug pin GP0 as well. The Pico waited ~3 ms for every line, and Bluepad32 printed
  lines for every Bluetooth device nearby, also during play (seen in the real log). Those lines are gone from the log too. With a
  controller connected it searches for others less (`BT_LE_SCAN_PLAY_WINDOW`), and it asks an Xbox controller for a faster link
  if it is slower than 11.25 ms (`BT_LE_INTERVAL_MAX`). Settings → Status shows the speed.
- **Removed:** Wi-Fi on / off with a controller combo, `logport`, the `@ID COMMAND` protocol of v12.2, the debug output on GP0.
- **Log port:** `wifi auto|off|on`; `page ADDRESS|bye|off` (from SteamOS). For programs: `@ID http METHOD PATH PIN BODY` →
  `#ID CODE LENGTH TYPE`, then LENGTH bytes. PIN: `-` = none, `*` = a program on the console itself (not asked for it).
  Code: `net_usb_http()` in `src/net.c`. Line length 1200 (was 160).
- `/api/status`: `wifi.ssid`, `.up`, `.last` (`""` = not tried since power-on, `ok`, or the reason), `.rssi`; `hosts` (Pico,
  SteamOS); `frozen`. New: `POST /api/prepare`, `/api/wifi_test_done`. Requests from the page at "the other" address are allowed
  (CORS) only for our own addresses.
