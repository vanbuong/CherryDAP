#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "dap_main.h"
#include "usb2uart.h"

void app_main(void)
{
    /* chry_dap_init() sets up the USB<->UART ring buffers used by the UART RX task */
    chry_dap_init(0, ESP_USBD_BASE);
    uartx_preinit();
    while (1) {
        chry_dap_handle();
        chry_dap_usb2uart_handle();
    }
}
