/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file main.c
 * @brief Simple GPIO example using direct APIs (wise_gpio_set_mode / wise_gpio_set_direction).
 *
 * Demonstrates:
 * - Direct pin configuration via wise_gpio_set_mode() and wise_gpio_set_direction()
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

    /* 4. Configure GPIO_OUTPUT_PIN as GPIO Output */
    wise_gpio_set_mode(GPIO_OUTPUT_PIN, MODE_GPIO);
    wise_gpio_set_direction(GPIO_OUTPUT_PIN, GPIO_DIR_OUTPUT);
    wise_gpio_write(GPIO_OUTPUT_PIN, 0);

    /* 5. Configure GPIO_INPUT_PIN as GPIO Input */
    wise_gpio_set_mode(GPIO_INPUT_PIN, MODE_GPIO);
    wise_gpio_set_direction(GPIO_INPUT_PIN, GPIO_DIR_INPUT);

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
