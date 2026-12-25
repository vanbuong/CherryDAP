/*
 * Overrides the weak string_descriptor_callback() of dap_main.c: the product string gets the
 * nickname from the settings appended, so several probes can be told apart in the debugger's
 * probe list, e.g. "CherryUSB CMSIS-DAP (bench-1)". "CMSIS-DAP" stays in the string, which is
 * what debug hosts look for.
 */
#include <stdio.h>
#include <string.h>
#include "dap_main.h"
#include "settings.h"

extern char *string_descriptors[];

#define PRODUCT_STRING_INDEX 2
#define SERIAL_STRING_INDEX  3
#define STRING_COUNT         5 /* entries of string_descriptors[] in dap_main.c */

const char *string_descriptor_callback(uint8_t speed, uint8_t index)
{
    static char product[64];
    (void)speed;

    if (index == SERIAL_STRING_INDEX) {
        return serial_number_dynamic;
    }
    if (index == PRODUCT_STRING_INDEX && g_settings.nickname[0] != '\0') {
        snprintf(product, sizeof(product), "%s (%s)", string_descriptors[PRODUCT_STRING_INDEX], g_settings.nickname);
        return product;
    }
    if (index >= STRING_COUNT) {
        return NULL;
    }
    return string_descriptors[index];
}
