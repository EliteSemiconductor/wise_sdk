/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file main.c
 * @brief Simple Flash example using WISE Core APIs only (zero middleware).
 */

#define TEST_FLASH_OFFSET   0x7D000U /**< User test sector offset in flash (sector-aligned). */

#include "wise_core.h"
#include "wise_tick_api.h"
#include "wise_flash_api.h"

int main(void)
{
    WISE_FLASH_INFO_T flash_info = {0};
    volatile uint8_t write_byte = 0xA5;
    volatile uint8_t read_byte = 0x00;
    volatile int32_t ret = 0;

    /* 1. Initialize WISE core hardware and platform */
    if (wise_core_init() != WISE_SUCCESS) {
        while (1)
            ;
    }

    /* 2. Initialize Core Tick timer */
    wise_tick_init();

    /* 3. Initialize Flash peripheral driver */
    wise_flash_init();

    /* 4. Query flash properties */
    wise_flash_get_info(&flash_info);

    while (1) {
        /* Erase target sector (must be erased before programming) */
        ret = wise_flash_sector_erase(TEST_FLASH_OFFSET);

        /* Write a single byte to the erased sector */
        ret = wise_flash_write(TEST_FLASH_OFFSET, (uint8_t *)&write_byte, 1);

        /* Read back the byte from flash */
        ret = wise_flash_read(TEST_FLASH_OFFSET, (uint8_t *)&read_byte, 1);
        (void)ret;
        (void)read_byte;

        /* Invert test byte pattern for next iteration */
        write_byte ^= 0xFF;

        wise_tick_delay_ms(2000);
    }

    return 0;
}
