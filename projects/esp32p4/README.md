# ESP32-P4 (ESP32-P4X-Function-EV-Board)

CherryDAP port for the ESP32-P4, tested target board: **ESP32-P4X-Function-EV-Board**
(ESP32-P4 chip revision v3.1+, 16 MB flash, 32 MB PSRAM).

- CMSIS-DAP v2 (WinUSB) on the **USB 2.0 High-Speed** OTG controller (512-byte packets)
- SWD + JTAG
- USB2UART (CDC ACM) on UART1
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

Pins are defined in `main/port_common.h`. They avoid the on-board I2C (GPIO7/8), LCD backlight/reset
(GPIO26/27), UART0 console (GPIO37/38), audio PA enable (GPIO53), ESP32-C6 reset (GPIO54)
and strapping pins (GPIO34..38).

## USB ports on the board

- **USB 2.0 Type-C port** (high-speed OTG): the CMSIS-DAP + CDC device. Connect this one to the PC.
  It cannot be used at the same time as the USB 2.0 Type-A port.
- **USB Serial/JTAG port** or **USB-UART** port: flashing and log output (UART0).

## Build

Requires ESP-IDF **v5.5 or newer** (needed for ESP32-P4 chip revision v3.x).

```bash
cd projects/esp32p4
idf.py set-target esp32p4
idf.py build flash monitor
```

`sdkconfig.defaults` selects chip revision v3.x support (`CONFIG_ESP32P4_SELECTS_REV_LESS_V3` off,
`CONFIG_ESP32P4_REV_MIN_300`). For the older **ESP32-P4-Function-EV-Board** (chip revision v1.x),
remove those two lines (or change them with `idf.py menuconfig`) and run `idf.py fullclean`.
