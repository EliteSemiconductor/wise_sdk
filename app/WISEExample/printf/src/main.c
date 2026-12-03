/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file main.c
 * @brief Example demonstrating redirecting C standard printf output to UART0.
 */

#define UART_TX_PIN         0       /**< UART0 TX pin (matches board_default_cfg.h). */
#define UART_RX_PIN         1       /**< UART0 RX pin (matches board_default_cfg.h). */
#define UART_CH             0       /**< UART interface index (UART0). */

#include <stdio.h>
#include "wise_core.h"
#include "wise_tick_api.h"
#include "wise_gpio_api.h"
#include "wise_uart_api.h"
#include "retarget.h"

int main(void)
{
    WISE_UART_CFG_T uartCfg = {
        .baudrate = 115200,
        .data     = E_UART_DATA_8_BIT,
        .parity   = E_UART_PARITY_NONE,
        .stop     = E_UART_STOP_1_BIT,
    };
    uint32_t count = 0;

    /* 1. Initialize WISE core hardware and platform */
    if (wise_core_init() != WISE_SUCCESS) {
        while (1)
            ;
    }

    /* 2. Initialize Core Tick timer */
    wise_tick_init();

    /* 3. Initialize GPIO and route UART0 signals to pins 0 & 1 */
    wise_gpio_init();
    wise_gpio_func_cfg(UART_TX_PIN, MODE_PIO_FUNC_UART0_TX);
    wise_gpio_func_cfg(UART_RX_PIN, MODE_PIO_FUNC_UART0_RX);

    /* 4. Initialize UART peripheral driver */
    wise_uart_init();
    wise_uart_config(UART_CH, &uartCfg);
    wise_uart_enable(UART_CH, WISE_UART_FLAG_BI_DIR);

    /* 5. Direct standard C printf/stdio output to UART0 */
    retarget_set_port(UART_CH);

    printf("WISE printf to UART0 Example Initialized!\r\n");

    while (1) {
        printf("Hello from UART0 printf! Counter = %lu\r\n", (unsigned long)count++);
        wise_tick_delay_ms(1000);
    }

    return 0;
}
