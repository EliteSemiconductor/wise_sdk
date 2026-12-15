/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file main.c
 * @brief Simple Flash example using WISE Core APIs only (zero middleware).
 */

/*
 * Test sector inside the AppLoader application partition (0x10000..0x3FFFF on 512 KB flash): an application is
 * at most 0x2E000 bytes (ldscripts FLASH length), so it ends below 0x3E000, and the partition header is in the
 * last sector (0x3F000). Every sector from 0x40000 up belongs to the firmware update, user data, patch or file
 * system area; 0x7D000, used here before, is the header of the user data partition.
 */
#define TEST_FLASH_OFFSET   0x3E000U /**< Test sector offset in flash (sector-aligned), see above. */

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
