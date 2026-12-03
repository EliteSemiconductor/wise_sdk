/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file main.c
 * @brief Simple I2C master example using WISE Core APIs only (zero middleware).
 */

#define I2C_SCL_PIN         5       /**< EVK pin for I2C0 SCL. */
#define I2C_SDA_PIN         6       /**< EVK pin for I2C0 SDA. */
#define I2C_CH              0       /**< I2C channel index (I2C0). */
#define TARGET_SLAVE_ADDR   0x50    /**< Target 7-bit slave address. */

#include "wise_core.h"
#include "wise_tick_api.h"
#include "wise_gpio_api.h"
#include "wise_i2c_api.h"

int main(void)
{
    WISE_I2C_CONF_T i2c_conf = {
        .i2c_idx        = I2C_CH,
        .role           = I2C_MASTER,
        .i2cEn          = I2C_ENABLE,
        .dmaEn          = 0,
        .speedMode      = E_I2C_CLOCK_SEL_100K,
        .bus_hz         = 100000,
        .addressing     = I2C_ADDR_7_BITS,
        .target_address = TARGET_SLAVE_ADDR,
    };

    /* 1. Initialize WISE core hardware and platform */
    if (wise_core_init() != WISE_SUCCESS) {
        while (1)
            ;
    }

    /* 2. Initialize Core Tick timer */
    wise_tick_init();

    /* 3. Initialize GPIO and configure I2C0 pin functions */
    wise_gpio_init();
    wise_gpio_func_cfg(I2C_SCL_PIN, MODE_PIO_FUNC_I2C0_SCL);
    wise_gpio_func_cfg(I2C_SDA_PIN, MODE_PIO_FUNC_I2C0_SDA);

    /* 4. Initialize I2C peripheral driver */
    wise_i2c_init();

    /* 5. Configure and open I2C0 in Master mode */
    wise_i2c_config(I2C_CH, &i2c_conf);
    wise_i2c_open(I2C_CH);

    uint8_t tx_byte = 0xA5;
    uint8_t rx_byte = 0x00;

    while (1) {
        /* Single byte write to slave */
        wise_i2c_send_nbyte(I2C_CH, &tx_byte, 1);

        /* Single byte read from slave */
        wise_i2c_recv_nbyte(I2C_CH, &rx_byte, 1);
        (void)rx_byte;

        wise_tick_delay_ms(1000);
    }

    wise_i2c_close(I2C_CH);
    return 0;
}
