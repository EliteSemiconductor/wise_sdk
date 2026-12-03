/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file main.c
 * @brief Simple Timer example using WISE Core APIs only (zero middleware).
 */

#include "wise_core.h"
#include "wise_tick_api.h"
#include "wise_gptmr_api.h"

#define TEST_TIMER_CH       0       /**< Timer channel index. */
#define TIMER_PERIOD_US     100000  /**< 100 ms period. */

static volatile uint32_t s_timer_ticks = 0;

static void timer_callback(void *context, uint8_t timer_idx)
{
    (void)context;
    (void)timer_idx;
    s_timer_ticks++;
}

int main(void)
{
    /* 1. Initialize WISE core hardware and platform */
    if (wise_core_init() != WISE_SUCCESS) {
        while (1)
            ;
    }

    /* 2. Initialize Core Tick timer */
    wise_tick_init();

    /* 3. Initialize GPTMR peripheral driver */
    wise_timer_init();

    /* 4. Configure Timer 0 with periodic interrupt */
    WISE_TIMER_CTRL_T timer_cfg = {
        .type             = WISE_TIMER_PERIODIC,
        .interval         = TIMER_PERIOD_US,
        .start_offset     = 0,
        .interrupt_enable = true,
    };
    wise_timer_register_callback(TEST_TIMER_CH, timer_callback, NULL);
    wise_timer_config(TEST_TIMER_CH, &timer_cfg);
    wise_timer_start(TEST_TIMER_CH);

    while (1) {
        volatile uint32_t cnt = wise_timer_get_counter(TEST_TIMER_CH);
        (void)cnt;
        (void)s_timer_ticks;

        wise_tick_delay_ms(500);
    }

    return 0;
}
