/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file main.c
 * @brief Simple Watchdog Timer example using WISE Core APIs only (zero middleware).
 */

#include "wise_core.h"
#include "wise_tick_api.h"
#include "wise_wdt_api.h"

#define WDT_TIMEOUT_MS      5000    /**< 5 second watchdog timeout. */

int main(void)
{
    /* 1. Initialize WISE core hardware and platform */
    if (wise_core_init() != WISE_SUCCESS) {
        while (1)
            ;
    }

    /* 2. Initialize Core Tick timer */
    wise_tick_init();

    /* 3. Initialize WDT peripheral driver */
    wise_wdt_init();

    /* 4. Configure Watchdog: enable system reset on timeout */
    wise_wdt_config(WDT_RESET_ENABLE, WDT_TIMEOUT_MS);
    wise_wdt_start();

    while (1) {
        /* Periodically refresh (kick) watchdog before timeout occurs */
        wise_wdt_set_refresh();

        wise_tick_delay_ms(1000);
    }

    return 0;
}
