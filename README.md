# BC-250 power controller

A small board that gives an AMD BC-250 (running SteamOS, Bazzite or another systemd Linux) a real power button and Bluetooth controller wake-up.
A Raspberry Pi Pico 2 W sits on the ATX power supply's 5 V standby rail and:

| You do | What happens |
|---|---|
| Press the case button | Console on. Pressed again: clean shutdown |
| Hold the case button 5 s | Power cut (only if the console is frozen) |
| Double-click the case button | A new controller can be paired for 60 s |
| Press PS / Xbox / Home on a paired controller | Console on |
| Open `http://bc250.local` on your phone | Power button, controllers with battery, settings. Works with the console on or off |

It also shuts the console down when it isn't used (Settings), warns when a controller battery is low, and runs a second fan.
The button light blinks slowly while starting, stays on while running, and blinks fast while shutting down.

| Printed board (v1) | Test board (perfboard) |
|---|---|
| ![Board v1](pcb/images/top.png) | ![Perfboard](perfboard/images/top-view.png) |

## Repository

| Folder | What |
|---|---|
| [`firmware/`](firmware/) | Pico 2 W firmware (C, Pico SDK 2.3.1 + Bluepad32). Ready-to-flash file in every [Release](https://github.com/Dkhanas/bc250-power-controller/releases/latest) |
| [`pcb/`](pcb/) | Printed board, v1: KiCad project, Gerbers for JLCPCB / PCBWay / Aisler, notes |
| [`perfboard/`](perfboard/) | Test board on a 70×90 mm perfboard: hole-by-hole map |
| [`.github/workflows/`](.github/workflows/) | GitHub builds the firmware: test builds from `dev`, a Release for every new version merged into `master` |
| [`steamos/`](steamos/README.md) | Console setup (SteamOS, Bazzite, CachyOS ...), one command: case button = full shutdown, `bc250` command, log port without sudo, SSH keep-awake, monitor (temperatures, stutters). Also `bc250-steamos-setup.sh`, the full BC-250 SteamOS setup / after-update script |
| [`docs/`](docs/) | Build plan (wiring to the BC-250, SteamOS settings, mounting) and [pin drawings](docs/pinout.md) of every connector |
| [`CHANGELOG.md`](CHANGELOG.md) | Release notes: what's new and fixed in each version |
| [`bom.csv`](bom.csv) | Parts list for both boards (opens in Excel; GitHub shows it as a table) |

## Quick start

1. **Put the firmware on the Pico** (once): download `bc250_power_v….uf2` from the
   [newest Release](https://github.com/Dkhanas/bc250-power-controller/releases/latest), hold the Pico's BOOTSEL button, plug it into a
   PC, copy the file onto the `RP2350` drive, wait 10 seconds.
2. **Wire it up:** [`docs/build-plan.md`](docs/build-plan.md), drawings in [`docs/pinout.md`](docs/pinout.md).
   Put the AUTO_PWRON jumper on pins 1–2.
3. **On the console** (Desktop Mode): download
   [**BC-250 Setup**](https://github.com/Dkhanas/bc250-power-controller/releases/latest/download/BC-250-Setup.desktop), double-click it
   and press Enter when it asks. It suggests the right thing: only the Pico's part, everything from scratch on a new SteamOS
   (drivers and graphics too), or a repair after a SteamOS update. It stays on the desktop: use it again any time.
4. **Controller:** double-click the case button, then put the controller in pairing mode.
5. **Phone** (same Wi-Fi): open `http://bc250.local`, then *Add to Home Screen*.

**Updates:** press **Update** in the BC-250 panel in Game Mode (plug icon, BC-250). It updates the console and the Pico.
Near the end the controllers stop for about 20 seconds, so save your game first. Without Decky: double-click BC-250 Setup, or run `bc250 update`.

Prefer a terminal? `curl -fsSL https://raw.githubusercontent.com/Dkhanas/bc250-power-controller/master/steamos/install.sh | sudo bash`

**Something doesn't work?** Double-click BC-250 Setup again, or run `bc250 check`. If the Pico couldn't get your Wi-Fi: switch the console off, connect
your phone to the Wi-Fi `BC250-setup`, and pick your network.

## Good to know

**Wi-Fi**
- The Pico needs 2.4 GHz Wi-Fi. It uses it only while the console is off, so it doesn't disturb your controllers.
- Without a PIN (Settings → PIN) anyone on your network can use the page.
- `bc250.local` doesn't open on some Android phones: use the address from your router's device list.
- Until it knows a network, the Pico opens the Wi-Fi `BC250-setup` without a password.

**Controllers**
- **Whenever a controller joins or leaves, every controller drops for about 0.5 s.** The Pico re-plugs itself on USB
  with the new layout, and Steam may reassign player numbers.
- **Several real DualSense / DS4 / Switch Pro controllers inside one USB device is unusual.** Linux supports it,
  but Steam may show only one of them. Mixed groups fall back to Xbox 360 pads, which lose the touchpad, gyro,
  lightbar and adaptive triggers.
- **No audio:** the DualSense / DS4 headphone jack, speaker and mic aren't passed through.
- **Up to 4 controllers. Only Bluetooth ones work**: no wired controllers through the Pico, and no non-Bluetooth Xbox One pads.
- **New controllers only pair while the pairing window is open** (double-click the case button). Bluetooth LE controllers
  already bonded to the Pico (e.g. Xbox) are still taken when put in pairing mode, because they reconnect the same way.
- **Pairing a controller turns the BC-250 on.** For 20 s after a shutdown, controllers that reconnect are ignored,
  so a quick press of PS right after power-off does nothing.

**Power and shutdown**
- **The shutdown key is a USB "Power" key.** KDE and Steam hold it, so the SteamOS setup
  ([`steamos/`](steamos/README.md)) adds a listener that powers off on the Pico's key, sets logind to power off and
  masks sleep (it froze the board). Without it a press may do nothing or put SteamOS to sleep; hold 5 s to force off.
- **Holding the button for 5 s cuts power hard,** with no clean shutdown, like pulling the plug.
- **A short press while the board is booting is ignored.**
- **"Off" is detected from TPM header pin 9.** If the board doesn't boot within 180 s, the PSU is switched off again.
- **When a controller identity is active, the power key needs a ~2 s USB re-plug first.** The controllers vanish from
  SteamOS at that moment, which doesn't matter because it's shutting down.

**Hardware**
- **Board v1 was checked with KiCad DRC, not built yet.** Check the first board with a multimeter before connecting the PSU (see
  [`pcb/README.md`](pcb/README.md)).
- **The perfboard map (v16) has the ATX header mirrored.** Wire it by wire colour, not by the hole numbers.
- **The Pico is always powered from the PSU's 5 V standby rail,** with its Bluetooth radio on, so the PC draws a little more
  power while "off".
- **With a normal USB cable, a little standby power can leak into the switched-off BC-250** through the Pico's
  internal diode (its back-panel LEDs may glow faintly). The clean fix is a cable with the red 5 V wire cut, plus
  `USE_VBUS_SENSE 0` in `firmware/src/config.h`.
- **Specific to the BC-250 and an ATX PSU** (needs AUTO_PWRON, the TPM header and J4003). Other boards need new pin mapping and logic.

## ⚠️ Safety notes

- **ATX header orientation:** the two pin rows are **5.5 mm apart**, and with the latch facing the wall **pin 1 is at the FRONT end**
  (KiCad's official footprint, measured with the real PSU cable). Use the board from this repo.
- **Pico VBUS (pin 40) stays unconnected** on the board. The USB cable's 5 V (red wire) can leak standby power into a
  switched-off BC-250; the firmware handles a normal cable (`USE_VBUS_SENSE 1`).

## Versions

| | Version | Date |
|---|---|---|
| Firmware | v1.1.0 | 2026-12-21 |
| Board | v1 | 2026-12-21 |
| Perfboard map | v16 (ATX header mirrored – wire it by wire colour) | 2026-10-18 |

**Building:** `bash firmware/build.sh` (library versions pinned in `firmware/deps.env`). GitHub builds it too: every push to `dev`
is a test build, every merge into `master` with a new version a Release (see `CLAUDE.md`).

**Release notes for every version:** [`CHANGELOG.md`](CHANGELOG.md). Technical details: [`firmware/README.md`](firmware/README.md), [`pcb/README.md`](pcb/README.md).
