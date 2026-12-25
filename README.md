# CherryDAP

CherryDAP is a DAPLink template based on [CherryUSB](https://github.com/sakumisu/CherryUSB) and [ARMmbed DAPLink](https://github.com/ARMmbed/DAPLink).

# Feature

- CMSIS DAP version 2.1, only support winusb
- Support SWD + JTAG + CJTAG
- Support USB2UART
- Support webusb
- Support custom hid

![cherrydap1](./assets/cherrydap1.png)
![cherrydap2](./assets/cherrydap2.png)
![ses_debug_hpm](./assets/ses_debug_hpm.png)
![cherrydap3](./assets/cherrydap3.png)

# Projects

- [bl616](projects/bl616/README.md)
- [esp32s3](projects/esp32s3/README.md)
- [esp32p4 (ESP32-P4X-Function-EV-Board)](projects/esp32p4/README.md)
- [HSLink-Lite](projects/HSLink-Lite/README.md)
- [HSLink-Pro](projects/HSLink-Pro/README.md)

# Tools

- [ra8p1-dual-core](tools/ra8p1-dual-core/README.md): debug both cores of a Renesas RA8P1 with pyOCD and e2 studio
- [svdview](tools/svdview/README.md): Eclipse plug-in with a peripheral register view and linked cores
