# ESP32-P4 (ESP32-P4X-Function-EV-Board)

CherryDAP port for the ESP32-P4, written for the **ESP32-P4X-Function-EV-Board**
(ESP32-P4 chip revision v3.1+, 16 MB flash, 32 MB PSRAM). SWD download and debugging have been used on real
hardware with a [Renesas RA8P1 target](#debugging-a-renesas-ra8p1); JTAG, cJTAG, the UART bridge and the
firmware update have not been verified on a real board yet.

- CMSIS-DAP v2 (WinUSB) on the **USB 2.0 High-Speed** OTG controller (512-byte packets)
- SWD, JTAG and **cJTAG** (IEEE 1149.7, 2-wire TCKC/TMSC; ported from HSLink-Pro)
- Fast pin access: the SWD/JTAG loops write the GPIO registers directly, no driver calls per bit
- SWD/JTAG clock as requested by the debugger, calibrated at boot (`info` shows the maximum)
- USB2UART (CDC ACM) on UART1, optional DTR and RTS outputs
- Configuration over USB HID with HSLink-Pro's JSON protocol, see [HID configuration](#hid-configuration)
- Firmware update by drag and drop (UF2), with automatic return to the previous version if the new one
  does not start, see [Firmware update](#firmware-update)
- Unique USB serial number from the chip's factory MAC (can be overridden), optional nickname
  shown in the USB product name
- Target reset methods (as HSLink-Pro): nRESET pulse, power cycle, Arm `SYSRESETREQ` over SWD
- Optional: JTAG nTRST, target power switch, SWDIO level-shifter direction pin, WS2812 status LED
- BOOT button: reset target / ROM download mode / firmware update mode
- Task watchdog: the probe resets itself if the DAP loop hangs for 5 s
- Settings saved in NVS, changed with the `config` console command or over HID
- USB stack: [CherryUSB](https://components.espressif.com/components/cherry-embedded/cherryusb) 1.6.1 from the ESP component registry

## Pin map (header J1)

| Signal        | GPIO   | J1 pin |
|---------------|--------|--------|
| SWCLK / TCK   | GPIO21 | 11     |
| SWDIO / TMS   | GPIO22 | 12     |
| TDI           | GPIO23 | 7      |
| TDO           | GPIO6  | 15     |
| nRESET        | GPIO5  | 16     |
| UART TX (out) | GPIO4  | 18     |
| UART RX (in)  | GPIO3  | 19     |
| GND           | -      | 14, 20 |

For cJTAG, TCKC is the SWCLK/TCK pin and TMSC the SWDIO/TMS pin.

These are the defaults; they can be changed at runtime, see [Settings](#settings). They avoid the on-board I2C (GPIO7/8), LCD backlight/reset
(GPIO26/27), UART0 boot log (GPIO37/38), audio PA enable (GPIO53), ESP32-C6 reset (GPIO54)
and strapping pins (GPIO34..38).

Optional pins, all unused by default except the button:

| Setting     | Function                                                                         |
|-------------|----------------------------------------------------------------------------------|
| `ntrst`     | JTAG nTRST                                                                       |
| `power`     | target power enable, high = on. Drive a load switch or MOSFET, not the target directly |
| `swdio_dir` | direction of an external SWDIO level shifter (e.g. 74LVC1T45 DIR): high = probe drives |
| `button`    | push button to GND, default GPIO35 = the board's **BOOT** button                 |
| `led_pin`   | data pin of a WS2812 RGB LED                                                     |
| `uart_dtr`  | DTR of the USB2UART port, active low                                             |
| `uart_rts`  | RTS of the USB2UART port, active low                                             |

## Button

Same actions as HSLink-Pro, on the BOOT button by default:

| Action       | Effect                                                                      |
|--------------|-----------------------------------------------------------------------------|
| single click | reset the target with the configured reset methods                          |
| double click | reboot the probe into ROM download mode, to flash it over the USB Serial/JTAG port |
| long press   | reboot into [firmware update](#firmware-update) mode                        |

In firmware update mode, any press restarts the probe normally.

## Status LED

With a WS2812 on `led_pin`: slow blue/pink/white fade = idle, green = debugger connected,
breathing blue = target running, rainbow = firmware update mode. Brightness and on/off are settings.

## Settings

Settings are stored in the NVS partition and edited from the console on the board's
**USB Serial/JTAG** port, the same port used for flashing (e.g. `idf.py -p <port> monitor`, or any
serial terminal). Press Enter to get the `cherrydap>` prompt.

```
cherrydap> config                              # show current settings
cherrydap> config set swclk 20                 # move a pin: swclk swdio tdi tdo nreset uart_tx uart_rx
cherrydap> config set power 2                  # optional pins: ntrst power swdio_dir button led_pin uart_dtr uart_rts (none = unused)
cherrydap> config set serial PROBE-01          # custom USB serial number, "auto" = from factory MAC
cherrydap> config set nickname bench-1         # USB product name becomes "CherryUSB CMSIS-DAP (bench-1)"
cherrydap> config set reset nrst,arm_swd_soft  # reset methods: nrst, por, arm_swd_soft (or none)
cherrydap> config set reset_level low          # nRESET level that resets the target
cherrydap> config set power_on on              # target power at boot
cherrydap> config set led on                   # status LED on/off
cherrydap> config set led_brightness 30        # 0..100 %
cherrydap> config reset                        # back to defaults
cherrydap> reboot
```

Pins, serial number and nickname take effect after `reboot`; the other settings apply immediately.
Pin changes are checked: each pin must be a valid GPIO, used only once, and not GPIO37/38
(UART0 boot log and strapping pins). The check does not know the board's other on-board peripherals, so make sure a pin
you pick is free on your board.

Other commands:

```
cherrydap> target reset            # reset the target now (configured methods)
cherrydap> target reset por        # or with explicit methods
cherrydap> target power off        # switch target power (power pin)
cherrydap> info                    # firmware and ESP-IDF version, chip revision, serial number, app slot, max clock
cherrydap> update                  # reboot into firmware update mode
cherrydap> download                # reboot into ROM download mode
```

Reset notes:
- `nrst` pulses nRESET for 50 ms.
- `por` switches the power pin off for 200 ms (needs the `power` pin).
- `arm_swd_soft` writes `SYSRESETREQ` to the Cortex-M AIRCR register, so it needs an active SWD
  connection to an Arm Cortex-M target.

Button and console requests run in the DAP main loop between debugger commands, so they never
collide with a transfer that is in progress.

## HID configuration

Interface 3 is a custom HID interface that speaks the same protocol as HSLink-Pro: write a JSON object to
output report 1, read the JSON answer from input report 2 (1023 bytes each, zero padded).

| Request                                             | Effect                                                     |
|-----------------------------------------------------|------------------------------------------------------------|
| `{"name":"Hello"}`                                  | serial number, model, versions, nickname                   |
| `{"name":"get_setting"}`                            | current settings                                           |
| `{"name":"settings","data":{...}}`                  | change `reset`, `led`, `led_brightness`, `power.power_on`  |
| `{"name":"set_nickname","nickname":"bench 1"}`      | set the nickname (up to 32 ASCII characters)               |
| `{"name":"set_hw_ver","hw_ver":"1.0.0"}`            | store a hardware version, reported by `Hello`              |
| `{"name":"upgrade"}`, `{"name":"entry_hslink_bl"}`  | reboot into [firmware update](#firmware-update) mode       |
| `{"name":"entry_sys_bl"}`                           | reboot into ROM download mode                              |

`settings` accepts HSLink-Pro's complete object as well as single fields. Fields for hardware this board
does not have (`boost`, port modes, `vref`, `port_on`, `jtag_20pin_compatible`) are ignored. The model name
is `CherryDAP-ESP32P4`, so a PC tool that only accepts `HSLink-Pro` will not list this probe.

## Firmware update

1. Enter update mode: long press on the BOOT button, `update` on the console, or `upgrade` over HID.
   The probe disappears and a USB drive named `CHERRYUF2` shows up on the same port.
2. Copy `CherryDAP.uf2` (from `build/` or the CI artifact) to the drive.
3. The probe checks the file and restarts with the new firmware.

The update is written to the app slot that is not running, so an interrupted or damaged update leaves the
current firmware untouched. If the new firmware crashes or hangs within its first 2 seconds, the bootloader
goes back to the previous one; `info` reports that. `INFO_UF2.TXT` on the drive shows the running version
and whether the last file was rejected. Settings are kept.

Only use the `CherryDAP.uf2` made by this project: the output of `idf.py uf2` has another block layout.

## Debugging a Renesas RA8P1

Tested with an RT-Thread Titan Mini board (R7KA8P1KF, Cortex-M85 + M33) over SWD, with RT-Thread Studio and
its PyOCD package 0.3.2 (pyOCD 0.45.1).

| Signal | Probe J1    | Titan Mini J6 |
|--------|-------------|---------------|
| SWDIO  | 12 (GPIO22) | 2             |
| SWCLK  | 11 (GPIO21) | 4             |
| GND    | 14          | 3             |
| nRESET | 16 (GPIO5)  | 10            |

Power both boards from their own USB port and leave J6 pin 1 (+3V3) open. The RA8P1 allows at most 25 MHz SWCLK.

Two settings are needed, whichever IDE is used:

1. **Reset the chip before the download** (`monitor reset halt` before `load`). If the old program was only
   halted, the download stops with `target was not halted as expected after calling flash algorithm routine
   (IPSR=3)` and leaves the flash erased.
2. **Use GDB 13 or older.** GDB 14.2 (in the Arm GNU Toolchain 13.3), 15 and 16 crash on the ELF files of the
   Titan Mini projects as soon as a breakpoint is set: the connection closes right after the download. GDB 10.1
   from RT-Thread's toolchain package 10.2.1 works. Only the debugger has to change, keep building with 13.3.

### RT-Thread Studio

Install PyOCD 0.3.2 (0.2.9 is the first version that knows the RA8P1) and
GNU_Tools_for_ARM_Embedded_Processors 10.2.1 in the SDK Manager. The sample projects are preset to J-Link, so
select DAP-LINK as the adapter, then change the project's `DAPLink.Debug` configuration:

- Startup tab, Initial Reset: type `halt`. The preset `init` is not a pyOCD reset type, so no reset happens.
- Debugger tab, GDB client executable: the full path of `arm-none-eabi-gdb.exe` in the 10.2.1 package.

### e2 studio

e2 studio has no CMSIS-DAP support for RA, so start pyOCD separately, in the folder of the PyOCD package. The
debug configuration below works with the Titan Mini board in e2 studio 26.10.1.

```bash
pyocd gdbserver --config=pyocd.yaml -t r7ka8p1kf --persist
```

Create a **GDB Hardware Debugging** configuration (not *Renesas GDB Hardware Debugging*):

- Debugger tab: GDB from the 10.2.1 toolchain package, remote target `Generic TCP/IP`, `localhost`, port `3333`.
- Startup tab: Reset and Halt off, Load image and Load symbols on, breakpoint at `main`, Resume on.
- Initialization Commands: `set mem inaccessible-by-default off` and `monitor reset halt`, one per line.
- Run Commands: `monitor reset halt`.

Two tools in this repository help here:

- [ra8p1-dual-core](../../tools/ra8p1-dual-core/README.md) debugs the Cortex-M85 and the Cortex-M33 together and
  creates the debug configurations, including one that starts and stops pyOCD.
- [svdview](../../tools/svdview/README.md) is an Eclipse plug-in that shows and writes the registers and peripherals,
  and can stop and resume both cores together.

### Messages that can be ignored

- `Exception in thread load-svd`: pyOCD cannot parse the register description file of the Renesas pack.
- `Error probing AP#2 ... WAIT ACK`: the Cortex-M33 is off until the application starts it.
- `Board ID ... is not recognized` and `Invalid coresight component`.

## Not available on this board

- Adjustable target voltage, VREF sensing and the boost converter handling: HSLink-Pro has a regulator, a
  voltage divider and level shifters for this, the EV board connects the GPIOs (3.3 V) directly to J1.
- Replacing the bootloader over HID (`erase_bl_b`, `write_bl_b`, `upgrade_bl`): not needed, the ROM download
  mode can always rewrite it.

## USB ports on the board

- **USB 2.0 Type-C port** (high-speed OTG): the CMSIS-DAP + CDC device. Connect this one to the PC.
  It cannot be used at the same time as the USB 2.0 Type-A port.
- **USB Serial/JTAG port**: flashing (also in ROM download mode), log output and the `cherrydap>` console.

The board has no USB-to-UART bridge: UART0 (GPIO37/38) only reaches header J1 and carries the ROM boot log.

## Build

Requires ESP-IDF **v6.1.1** or newer. The firmware version comes from `version.txt`.

```bash
cd projects/esp32p4
idf.py set-target esp32p4
idf.py build flash monitor
```

The partition table has two app slots since version 1.1.0. Coming from an older build, flash once with
`idf.py flash` (not by UF2); the settings are kept.

`sdkconfig.defaults` selects chip revision v3.x support (`CONFIG_ESP32P4_SELECTS_REV_LESS_V3` off,
`CONFIG_ESP32P4_REV_MIN_300`). For the older **ESP32-P4-Function-EV-Board** (chip revision v1.x),
remove those two lines (or change them with `idf.py menuconfig`) and run `idf.py fullclean`.

## Firmware from CI

The [Build ESP32-P4](../../.github/workflows/ESP32P4-build.yml) GitHub Actions workflow builds this project
with ESP-IDF v6.1.1. Download the `CherryDAP-esp32p4` artifact from a run. Use its `CherryDAP.uf2` to
[update](#firmware-update) a probe that already runs this firmware. For a new board, the merged image holds the
bootloader, partition table and application, and is flashed at address 0 through the USB Serial/JTAG port:

```bash
esptool --chip esp32p4 write-flash 0x0 CherryDAP-esp32p4-merged.bin
```

Flashing the merged image also erases the saved settings.
