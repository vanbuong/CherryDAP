#include <stdio.h>
#include "dap_main.h"
#include "usb2uart.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define USB2UART_UART_NUM      UART_NUM_1
#define USB2UART_RX_CHUNK_SIZE 512

static const char *TAG = "usb2uart";

/*
 * UART RX -> g_uartrx ring buffer. dap_main.c (chry_dap_usb2uart_handle) moves the data
 * from the ring buffer to the CDC IN endpoint using cache-line aligned USB transfers,
 * which is required on ESP32-P4 where the USB DMA works behind the L1 data cache.
 */
static void uart_rx_task(void *arg)
{
    static uint8_t rx_buf[USB2UART_RX_CHUNK_SIZE];
    (void)arg;

    for (;;) {
        if (!uart_is_driver_installed(USB2UART_UART_NUM)) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        uint32_t free = chry_ringbuffer_get_free(&g_uartrx);
        if (free == 0) {
            vTaskDelay(1);
            continue;
        }

        uint32_t want = free < sizeof(rx_buf) ? free : sizeof(rx_buf);
        int len = uart_read_bytes(USB2UART_UART_NUM, rx_buf, want, pdMS_TO_TICKS(2));
        if (len > 0) {
            chry_ringbuffer_write(&g_uartrx, rx_buf, (uint32_t)len);
        }
    }
}

/* DTR and RTS are active low at the pin, like on any USB-to-UART adapter */
static void modem_line_init(int pin)
{
    if (pin != PIN_NONE) {
        dap_gpio_setup(pin);
        gpio_write(pin, 1U);
        gpio_set_mode(pin, GPIO_OUTPUT_MODE);
    }
}

static void modem_line_set(int pin, bool active)
{
    if (pin != PIN_NONE) {
        gpio_write(pin, active ? 0U : 1U);
    }
}

void usbd_cdc_acm_set_dtr(uint8_t busid, uint8_t intf, bool dtr)
{
    (void)busid;
    (void)intf;
    modem_line_set(g_settings.pins.uart_dtr, dtr);
}

void usbd_cdc_acm_set_rts(uint8_t busid, uint8_t intf, bool rts)
{
    (void)busid;
    (void)intf;
    modem_line_set(g_settings.pins.uart_rts, rts);
}

void uartx_preinit(void)
{
    modem_line_init(g_settings.pins.uart_dtr);
    modem_line_init(g_settings.pins.uart_rts);

    struct cdc_line_coding line_coding = {
        .dwDTERate = 115200,
        .bCharFormat = 0,
        .bParityType = 0,
        .bDataBits = 8,
    };
    chry_dap_usb2uart_uart_config_callback(&line_coding);
    xTaskCreate(uart_rx_task, "usb2uart_rx", 3072, NULL, 12, NULL);
}

void chry_dap_usb2uart_uart_config_callback(struct cdc_line_coding *line_coding)
{
    uart_config_t uart_config = {
        .baud_rate = (int)line_coding->dwDTERate,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    switch (line_coding->bDataBits) {
        case 5: uart_config.data_bits = UART_DATA_5_BITS; break;
        case 6: uart_config.data_bits = UART_DATA_6_BITS; break;
        case 7: uart_config.data_bits = UART_DATA_7_BITS; break;
        default: uart_config.data_bits = UART_DATA_8_BITS; break;
    }

    /* CDC: 0 = 1 stop bit, 1 = 1.5 stop bits, 2 = 2 stop bits */
    switch (line_coding->bCharFormat) {
        case 1: uart_config.stop_bits = UART_STOP_BITS_1_5; break;
        case 2: uart_config.stop_bits = UART_STOP_BITS_2; break;
        default: uart_config.stop_bits = UART_STOP_BITS_1; break;
    }

    /* CDC: 0 = none, 1 = odd, 2 = even (mark/space not supported) */
    switch (line_coding->bParityType) {
        case 1: uart_config.parity = UART_PARITY_ODD; break;
        case 2: uart_config.parity = UART_PARITY_EVEN; break;
        default: uart_config.parity = UART_PARITY_DISABLE; break;
    }

    ESP_LOGI(TAG, "config uart: %d baud, %d data bits, parity %d, stop %d",
             uart_config.baud_rate, line_coding->bDataBits, line_coding->bParityType, line_coding->bCharFormat);

    if (!uart_is_driver_installed(USB2UART_UART_NUM)) {
        ESP_ERROR_CHECK(uart_driver_install(USB2UART_UART_NUM, CONFIG_UARTRX_RINGBUF_SIZE,
                                            CONFIG_USBRX_RINGBUF_SIZE, 0, NULL, 0));
    }
    ESP_ERROR_CHECK(uart_param_config(USB2UART_UART_NUM, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(USB2UART_UART_NUM, DAP_UART_TX, DAP_UART_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
}

void chry_dap_usb2uart_uart_send_bydma(uint8_t *data, uint16_t len)
{
    /* uart_write_bytes copies into the driver's TX ring buffer, so the USB RX ring
     * buffer can be released right away. */
    uart_write_bytes(USB2UART_UART_NUM, (const char *)data, len);
    chry_dap_usb2uart_uart_send_complete(len);
}
