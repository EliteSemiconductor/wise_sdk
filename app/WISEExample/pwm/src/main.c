/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file main.c
 * @brief Simple PWM example using WISE Core APIs only (zero middleware).
 */

#define PWM_OUTPUT_PIN      5       /**< EVK pin used for PWM output. */
#define PWM_CH              0       /**< PWM channel index. */

#include "wise_core.h"
#include "wise_tick_api.h"
#include "wise_gpio_api.h"
#include "wise_pwm_api.h"

int main(void)
{
    WISE_PWM_CONF_T pwm_conf = {
        .common = {
            .mode             = PWM_MODE_FREQUENCY,
            .idle_status      = 0,
            .low_active_en    = 0,
            .center_align_en  = 0,
            .oneshot_en       = 0,
            .oneshot_num      = 0,
        },
        .u.freq = {
            .frequency_Hz     = 1000,   /* 1 kHz */
            .duty_percent     = 50,     /* 50% initial duty cycle */
        },
    };

    /* 1. Initialize WISE core hardware and platform */
    if (wise_core_init() != WISE_SUCCESS) {
        while (1)
            ;
    }

    /* 2. Initialize Core Tick timer */
    wise_tick_init();

    /* 3. Initialize GPIO driver */
    wise_gpio_init();

    /* 4. Initialize PWM peripheral driver */
    wise_pwm_init();

    /* 5. Configure PWM channel 0 bound to PWM_OUTPUT_PIN */
    wise_pwm_configure(PWM_CH, PWM_OUTPUT_PIN, &pwm_conf);

    /* 6. Start PWM output on channel 0 */
    wise_pwm_start(PWM_CH_BIT(PWM_CH));

    while (1) {
        /* Toggle duty cycle between 20% and 80% */
        pwm_conf.u.freq.duty_percent = (pwm_conf.u.freq.duty_percent == 20) ? 80 : 20;
        wise_pwm_reconf_channel(PWM_CH, &pwm_conf);

        wise_tick_delay_ms(1000);
    }

    return 0;
}
