/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file main.c
 * @brief Simple GPIO example using structured configuration API (wise_gpio_cfg).
 *
 * Demonstrates:
 * - Structured pin configuration via WISE_GPIO_CFG_T and wise_gpio_cfg()
 * - Output pin toggling in main loop
 * - Input pin level reading
 * - Pure WISE Core API only (zero middleware)
 */

#define GPIO_OUTPUT_PIN     5   /**< EVK pin used as output. */
#define GPIO_INPUT_PIN      6   /**< EVK pin used as input. */

#include "wise_core.h"
#include "wise_gpio_api.h"
#include "wise_tick_api.h"

int main(void)
{
    volatile uint8_t in_state = 0;
    volatile uint8_t out_state = 0;

    /* 1. Initialize WISE core hardware and platform */
    if (wise_core_init() != WISE_SUCCESS) {
        while (1)
            ;
    }

    /* 2. Initialize Core Tick timer for delay functions */
    wise_tick_init();

    /* 3. Initialize GPIO peripheral driver */
    wise_gpio_init();

    /* 4. Configure GPIO_OUTPUT_PIN as GPIO Output via structured config */
    WISE_GPIO_CFG_T out_cfg = {
        .pin_idx   = GPIO_OUTPUT_PIN,
        .mode      = MODE_GPIO,
        .direction = GPIO_DIR_OUTPUT,
        .int_en    = GPIO_INT_DISABLE,
        .int_type  = GPIO_INT_TYPE_NONE,
    };
    wise_gpio_cfg(&out_cfg);
    wise_gpio_write(GPIO_OUTPUT_PIN, 0);

    /* 5. Configure GPIO_INPUT_PIN as GPIO Input via structured config */
    WISE_GPIO_CFG_T in_cfg = {
        .pin_idx   = GPIO_INPUT_PIN,
        .mode      = MODE_GPIO,
        .direction = GPIO_DIR_INPUT,
        .int_en    = GPIO_INT_DISABLE,
        .int_type  = GPIO_INT_TYPE_NONE,
    };
    wise_gpio_cfg(&in_cfg);

    while (1) {
        /* Toggle output pin */
        wise_gpio_toggle(GPIO_OUTPUT_PIN);

        /* Read output and input pin states */
        out_state = wise_gpio_read(GPIO_OUTPUT_PIN);
        in_state = wise_gpio_read(GPIO_INPUT_PIN);
        (void)out_state;
        (void)in_state;

        /* Delay 500 ms using Core Tick API */
        wise_tick_delay_ms(500);
    }

    return 0;
}
