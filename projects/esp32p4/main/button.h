#pragma once
/*
 * Push button (settings: pin button, default GPIO35 = BOOT button on the EV board), like HSLink-Pro:
 *   single click -> reset the target (configured reset methods)
 *   double click -> reboot the probe into ROM download mode (firmware update over USB Serial/JTAG)
 *   long press   -> reboot into UF2 update mode (USB drive for drag and drop)
 * In update mode every action just restarts the probe normally.
 */
#include <stdbool.h>

void button_init(bool update_mode);
