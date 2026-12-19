#pragma once
/*
 * Push button (settings: pin button, default GPIO35 = BOOT button on the EV board), like HSLink-Pro:
 *   single click -> reset the target (configured reset methods)
 *   double click -> reboot the probe into ROM download mode (firmware update over USB Serial/JTAG)
 *   long press   -> restart the probe
 */
void button_init(void);
