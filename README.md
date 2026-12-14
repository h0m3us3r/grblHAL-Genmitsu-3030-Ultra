# grblHAL for the Genmitsu 3030-PROVer Ultra

Open-source [grblHAL](https://github.com/grblHAL) firmware for the controller board of the **SainSmart Genmitsu
3030-PROVer Ultra** desktop CNC (internally "3030 MAX V2"). It replaces SainSmart's closed Grbl 1.1f port with
grblHAL and runs on the **stock board**. No soldering, no programmer: the first install uses the SD card in the
machine's offline Controller, and later updates go over the normal USB cable.

This is a community fork of [grblHAL/STM32F1xx](https://github.com/grblHAL/STM32F1xx). It is not made or supported
by SainSmart. You use it at your own risk (see [Before you start](#before-you-start)).

- [What works and what doesn't](#what-works-and-what-doesnt)
- [Before you start](#before-you-start)
- [First install (from the stock firmware)](#first-install-from-the-stock-firmware)
- [First start-up](#first-start-up)
- [Updating](#updating)
- [Recovery](#recovery)
- [Going back to the stock firmware](#going-back-to-the-stock-firmware)
- [Default settings](#default-settings)
- [Extra commands](#extra-commands)
- [Good to know](#good-to-know)
- [Building from source](#building-from-source)
- [Hardware reference](#hardware-reference)

## What works and what doesn't

Tested on the machine: a 3030-PROVer Ultra with controller board **RYC-GC4D3-V7.1** (GigaDevice GD32F103RCT6)
that shipped with SainSmart firmware `ARM32 V3.9.20250926`.

**Works**

| | |
|---|---|
| USB control | CH340 USB serial, 115200 baud. Works with any Grbl sender: gSender, UGS, Candle, CNCjs, ioSender… |
| Motion X / Y / Z | SainSmart's own values: 800 steps/mm, 2000 mm/min, 20 mm/s², 300 × 300 × 80 mm |
| Motors held | Drivers stay enabled at idle, in alarms and through resets. Nothing drops and position is kept |
| Limit switches | Both ends of every axis (the two switches of an axis share one input) |
| Homing | Z to the top, X to the left, Y to the front (the bed comes toward you, ready for loading) |
| Hard + soft limits | On by default. Soft limits reject any move outside the work envelope before it starts |
| E-stop | The machine's normally-closed E-stop loop. Pressed or open = emergency stop (`ALARM:10`) |
| Probe | Touch plate input, `G38.x` probing |
| Air / coolant output | `M8` / `M9` (the board's "AIR" output) |
| Controller screen | Shows machine state, alarm reason, work/machine position, feed and inputs. **Display only** |
| Firmware updates | Over USB (`$BL` + included script) or with the SD card, see [Updating](#updating) |

**Not supported (ignored)**

| | |
|---|---|
| Spindle control | The Ultra's spindle is switched by hand on the spindle itself. `M3`/`M5`/`S` are accepted but control nothing |
| Laser module | The `12V GND PWM` header (laser PWM, PA8) is not driven |
| Controller keys and knob | The offline Controller is display-only. Jogging/menus from it don't work; use your sender |
| MPG handwheel accessory | The 15-pin "MPG" connector is not supported |
| Running jobs from SD | The Controller's SD card is only used by the bootloader for firmware updates |
| Wi-Fi kit | Not supported |
| 4th (A) axis | The external driver header can be enabled in a custom build (`N_AXIS=4`). This is untested |

## Before you start

- **Only for the board above.** Check the silkscreen on your controller board: it should read `RYC-GC4D3-V7.1`.
  Other Genmitsu boards (3018-PROVer, 4030, 4040…) are different and **won't work** with this firmware.
- **Your stock firmware can't be backed up** without opening the controller and using a debug probe. Going back
  to stock means getting a firmware file from SainSmart (see [Going back](#going-back-to-the-stock-firmware)).
- SainSmart's SD-card bootloader stays on the board and is never modified. A failed or unwanted update can always be
  fixed with the SD card (see [Recovery](#recovery)).
- Grbl senders work as usual. Note that the machine is now in **machine coordinates −300…0** (standard grblHAL);
  set your work zero as usual (`G10 L20` or your sender's "zero" buttons).

## First install (from the stock firmware)

You need: the offline **Controller** (the handheld screen that came with the machine) and a **microSD card**
(the one shipped with the machine is fine; FAT16/FAT32).

1. Download **`firmware.bin`** from the [latest release](../../releases/latest). Don't rename it.
2. Copy it to the **root folder** of the microSD card, next to whatever is already on the card.
3. Put the card into the **Controller** and connect the Controller to the machine.
4. **Switch the machine off** (24 V) **and unplug USB**, then switch it back on.
5. The Controller shows **SYSTEM UPDATE**, a progress bar, *Update completed* and *Delete file completed*. The
   bootloader deletes `firmware.bin` from the card when it is done. A few seconds later the screen switches to the grblHAL status
   screen.
6. Done. You can leave the Controller connected (it shows status) or unplug it.

If the screen shows *No firmware.bin!*, the file isn't in the card's root folder or is named differently.

## First start-up

1. Connect USB and open your sender at **115200 baud**.
2. The E-stop must be released (closed loop). If the status shows `Pn:E` / `ALARM:10`, release the E-stop and send a
   reset (`Ctrl-X` / your sender's reset button).
3. grblHAL asks for **homing** after every power-up or reset (`$H` or your sender's *Home* button).
   Watch the first homing: Z goes up first, then X goes left while the bed travels toward you.
4. That's it. Your sender's settings view (`$$`) shows the defaults listed [below](#default-settings).

## Updating

Your settings are **kept** when updating (except when a release note says otherwise).

### Option A: over USB (no Controller needed)

Needs [Python 3](https://www.python.org/downloads/) and `pyserial` (`pip install pyserial`).
Close your sender first, since only one program can use the USB port.

1. Download the new `firmware.bin` from the [releases page](../../releases), and
   [`scripts/genmitsu-flash.py`](scripts/genmitsu-flash.py).
2. **Press the E-stop.** grblHAL only enters update mode with the E-stop pressed, so it can't happen by accident or
   while the machine is moving.
3. Run:
   ```
   python3 genmitsu-flash.py firmware.bin
   ```
   (On Windows: `py genmitsu-flash.py firmware.bin`.) The port is found automatically; add `--port COM5` or
   `--port /dev/ttyUSB0` if you have several USB-serial adapters.
   It erases, writes, verifies and restarts in about two minutes.
4. **Release the E-stop**, reconnect your sender and reset (`Ctrl-X`). `$I` shows the installed version in the
   `[PLUGIN:Genmitsu 3030 Ultra …]` line.

Advanced users: the same works with [stm32flash](https://sourceforge.net/projects/stm32flash/) after sending `$BL`
(E-stop pressed). Wait more than 1 s, then
`stm32flash -b 115200 -S 0x08006800 -w firmware.bin -v -g 0x08006800 <port>`.

### Option B: with the SD card

Exactly like the [first install](#first-install-from-the-stock-firmware). It works whatever is currently installed.

## Recovery

If the machine doesn't answer after an interrupted or failed update, use the SD card as in the
[first install](#first-install-from-the-stock-firmware). The SD-card bootloader runs before any firmware and isn't
touched by updates. If a USB update was interrupted halfway, you can also re-run the script with `--in-bootloader`
without power-cycling.

## Going back to the stock firmware

SainSmart's firmware is their property and isn't included here. The stock firmware goes back on the same way
(SD card, a file named `firmware.bin`), so ask SainSmart support for the firmware file for your machine.
SainSmart publishes a "3030-PROVer MAX Firmware V3.0" download, but it is **untested** on the Ultra.

## Default settings

These load automatically on the first start after installing. To go back to them later: `$RST=$`.

| Setting | Value | Meaning |
|---|---|---|
| `$1` | 255 | keep motors energized (holds Z, keeps position) |
| `$3` | 3 | direction invert X, Y (SainSmart's value) |
| `$4` | 7 | stepper enable polarity for this board |
| `$5` / `$6` | 0 / 0 | limit / probe input polarity for this board (normally-open switches) |
| `$14` | 64 | E-stop: open loop = stop (fail-safe) |
| `$20` / `$21` / `$22` | 1 / 1 / 1 | soft limits, hard limits, homing on |
| `$23` | 1 | homing direction: X → left, Y → front (bed toward you), Z → top |
| `$24` / `$25` / `$26` / `$27` | 100 / 500 / 250 / 1 | homing feed, seek, debounce, pull-off |
| `$37` | 7 | keep all motors energized in alarm/E-stop too |
| `$100`–`$102` | 800 | steps/mm |
| `$110`–`$112` | 2000 | max rate, mm/min |
| `$120`–`$122` | 20 | acceleration, mm/s² |
| `$130` / `$131` / `$132` | 300 / 300 / 80 | travel, mm |

Prefer stock's homing corner, with the bed at the back? Set `$23=3`.

## Extra commands

| Command | |
|---|---|
| `$BL` | Enter the chip's built-in USB-serial bootloader for updating. Only with the **E-stop pressed**. Used by `genmitsu-flash.py` |
| `$LCD` | Re-initialise and redraw the Controller screen (e.g. after plugging the Controller in while powered); also prints display timing statistics |
| `$LCDOFF` / `$LCDON` | Pause / resume the Controller screen |

## Good to know

- **Motors hum or whine and hold weakly when idle.** That's the board's driver hardware, the same with the stock
  firmware. About 1 s after all motion stops, the drivers drop to a reduced holding current. They get full current
  again as soon as anything moves.
- **The Controller screen goes black or shows lines** if it was plugged in while the machine was on. Send `$LCD`.
- **The screen doesn't slow down the machine.** It is redrawn in small time slices (≤ 3 ms) and only where
  something changed. Measured: identical job times with the screen on and off.

## Building from source

Needs `make`, `python3` and an `arm-none-eabi-gcc` toolchain (the releases use
[xPack 15.2.1-1.1](https://github.com/xpack-dev-tools/arm-none-eabi-gcc-xpack/releases/tag/v15.2.1-1.1)).

```
git clone -b genmitsu-3030-ultra https://github.com/h0m3us3r/grblHAL-Genmitsu-3030-Ultra.git
cd grblHAL-Genmitsu-3030-Ultra
git submodule update --init grbl keypad motors odometer plugins spindle eeprom
make release          # -> dist/firmware.bin
```

Options: `make GENMITSU_DISPLAY_ENABLE=0` (no Controller screen), `make N_AXIS=4` (A axis, untested).
With a CMSIS-DAP probe on the board's unpopulated SWD pads (`G D C 3` = GND, SWDIO, SWCLK, 3.3 V):
`make flash`.

The Genmitsu-specific code is in `boards/genmitsu_3030_ultra*` and `boards/genmitsu_font8x16.h`, plus the
`Makefile`, `scripts/` and `.github/workflows/genmitsu-firmware.yml`. The rest is upstream grblHAL; see
[README.grblHAL.md](README.grblHAL.md).

## Hardware reference

| Function | Pin | Notes |
|---|---|---|
| Step X / Y / Z | PA3 / PA5 / PA7 | 6N137 opto → NE555 one-shot → driver |
| Dir X / Y / Z | PA2 / PA4 / PA6 | EL817 opto |
| Stepper enable (all) | PC9 | low = enabled |
| Limits X / Y / Z | PB6 / PB7 / PB8 | 3-pin connectors: +12 V, GND, signal. Switch to GND = triggered |
| Probe | PD2 | same 3-pin pinout, connector mounted rotated 180° |
| E-stop | PC12 | 2-pin connector next to "Controller", normally closed |
| Air / coolant | PC2 | |
| Host USB | USART1 PA9 / PA10 | CH340G |
| Controller TFT | SPI2 PB13 / PB15, CS PB12, D/C PB9 | ILI9341 240×320 |
| Not used | PA8 (laser PWM), PC5 (spindle relay), PA11/PA12 (A axis), PA0/PA1 + PB3/PB5 + PC3/PC13–15 (MPG), PC6/PC7 (Controller knob), PB0 (Controller keys), PB4 (beeper), USART3 (Wi-Fi) | |

Flash layout: SainSmart SD bootloader `0x08000000–0x080067FF` (kept), grblHAL `0x08006800–`, grblHAL settings
`0x0803F000`.

## License and credits

GPLv3, like grblHAL and Grbl. grblHAL is by Terje Io and contributors. This board support was written for
the 3030-PROVer Ultra and tested on one. SainSmart's stock firmware is itself a Grbl 1.1f derivative; see
[jmscnc.com/3030](https://jmscnc.com/3030/) for the GPL source request record, which also yielded the pin
map used here.
