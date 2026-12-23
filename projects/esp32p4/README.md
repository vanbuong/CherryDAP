# ESP32-P4 (ESP32-P4X-Function-EV-Board)

CherryDAP port for the ESP32-P4, tested target board: **ESP32-P4X-Function-EV-Board**
(ESP32-P4 chip revision v3.1+, 16 MB flash, 32 MB PSRAM).

- CMSIS-DAP v2 (WinUSB) on the **USB 2.0 High-Speed** OTG controller (512-byte packets)
- SWD, JTAG and **cJTAG** (IEEE 1149.7, 2-wire TCKC/TMSC; ported from HSLink-Pro)
- Fast pin access: the SWD/JTAG loops write the GPIO registers directly, no driver calls per bit
- USB2UART (CDC ACM) on UART1
- Unique USB serial number from the chip's factory MAC (can be overridden), optional nickname
  shown in the USB product name
- Target reset methods (as HSLink-Pro): nRESET pulse, power cycle, Arm `SYSRESETREQ` over SWD
- Optional: JTAG nTRST, target power switch, SWDIO level-shifter direction pin, WS2812 status LED
- BOOT button: reset target / ROM download mode / restart
- Task watchdog: the probe resets itself if the DAP loop hangs for 5 s
- Settings saved in NVS, changed with the `config` console command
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

## Button

Same actions as HSLink-Pro, on the BOOT button by default:

| Action       | Effect                                                                      |
|--------------|-----------------------------------------------------------------------------|
| single click | reset the target with the configured reset methods                          |
| double click | reboot the probe into ROM download mode, to flash it over the USB Serial/JTAG port |
| long press   | restart the probe                                                           |

## Status LED

With a WS2812 on `led_pin`: slow blue/pink/white fade = idle, green = debugger connected,
breathing blue = target running. Brightness and on/off are settings.

## Settings

Settings are stored in the NVS partition and edited from the console on the board's
**USB Serial/JTAG** port, the same port used for flashing (e.g. `idf.py -p <port> monitor`, or any
serial terminal). Press Enter to get the `cherrydap>` prompt.

```
cherrydap> config                              # show current settings
cherrydap> config set swclk 20                 # move a pin: swclk swdio tdi tdo nreset uart_tx uart_rx
cherrydap> config set power 2                  # optional pins: ntrst power swdio_dir button led_pin (none = unused)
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
cherrydap> info                    # firmware version, ESP-IDF version, chip revision, serial number
cherrydap> download                # reboot into ROM download mode
```

Reset notes:
- `nrst` pulses nRESET for 50 ms.
- `por` switches the power pin off for 200 ms (needs the `power` pin).
- `arm_swd_soft` writes `SYSRESETREQ` to the Cortex-M AIRCR register, so it needs an active SWD
  connection to an Arm Cortex-M target.

Button and console requests run in the DAP main loop between debugger commands, so they never
collide with a transfer that is in progress.

## Not available on this board

These HSLink-Pro features need hardware the EV board does not have, or don't fit this port:

- Adjustable target voltage and VREF sensing (PWM DAC, ADC and level shifters on the HSLink-Pro board).
- Configuration over custom HID, used by the HSLink PC tool. The ESP32-P4 high-speed controller has
  only 8 IN endpoints (EP0..7), while CherryDAP's HID interface uses EP8 with 1024-byte reports.
- UF2 drag-and-drop bootloader. Firmware updates use the ROM download mode instead (double click or `download`).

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

`sdkconfig.defaults` selects chip revision v3.x support (`CONFIG_ESP32P4_SELECTS_REV_LESS_V3` off,
`CONFIG_ESP32P4_REV_MIN_300`). For the older **ESP32-P4-Function-EV-Board** (chip revision v1.x),
remove those two lines (or change them with `idf.py menuconfig`) and run `idf.py fullclean`.

## Firmware from CI

The [Build ESP32-P4](../../.github/workflows/ESP32P4-build.yml) GitHub Actions workflow builds this project
with ESP-IDF v6.1.1. Download the `CherryDAP-esp32p4` artifact from a run; its merged image holds the
bootloader, partition table and application, and is flashed at address 0 through the USB Serial/JTAG port:

```bash
esptool --chip esp32p4 write-flash 0x0 CherryDAP-esp32p4-merged.bin
```

Flashing the merged image also erases the saved settings.
