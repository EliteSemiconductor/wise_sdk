/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file main.c
 * @brief Simple UART example using WISE Core APIs only (zero middleware).
 */

#define UART_TX_PIN         0       /**< UART0 TX pin (matches board_default_cfg.h). */
#define UART_RX_PIN         1       /**< UART0 RX pin (matches board_default_cfg.h). */
#define UART_CH             0       /**< UART interface index (UART0). */

#include "wise_core.h"
#include "wise_tick_api.h"
#include "wise_gpio_api.h"
#include "wise_uart_api.h"

int main(void)
{
    WISE_UART_CFG_T uartCfg = {
        .baudrate = 115200,
        .data     = E_UART_DATA_8_BIT,
        .parity   = E_UART_PARITY_NONE,
        .stop     = E_UART_STOP_1_BIT,
    };

    /* 1. Initialize WISE core hardware and platform */
    if (wise_core_init() != WISE_SUCCESS) {
        while (1)
            ;
    }

    /* 2. Initialize Core Tick timer */
    wise_tick_init();

    /* 3. Initialize GPIO and configure UART0 pin functions */
    wise_gpio_init();
    wise_gpio_func_cfg(UART_TX_PIN, MODE_PIO_FUNC_UART0_TX);
    wise_gpio_func_cfg(UART_RX_PIN, MODE_PIO_FUNC_UART0_RX);

    /* 4. Initialize UART peripheral driver */
    wise_uart_init();

    /* 5. Configure and enable UART0 in bi-directional mode */
    wise_uart_config(UART_CH, &uartCfg);
    wise_uart_enable(UART_CH, WISE_UART_FLAG_BI_DIR);

    /* Send hello banner bytes */
    const uint8_t hello[] = {'U', 'A', 'R', 'T', '\r', '\n'};
    wise_uart_write(UART_CH, (uint8_t *)hello, sizeof(hello));

    while (1) {
        uint8_t rx_char;

        /* Echo received character back */
        if (wise_uart_read_char(UART_CH, &rx_char) == WISE_SUCCESS) {
            wise_uart_write_char(UART_CH, rx_char);
        }
    }

    return 0;
}
