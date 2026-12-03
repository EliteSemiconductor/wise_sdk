/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file wise_kermit.h
 * @brief wise_kermit.h middleware APIs
 *
 * @ingroup WISE_MIDDLEWARE
 *
 * This header belongs to the Middleware layer of the WISE SDK and provides
 * middleware-level interfaces built on top of the Core APIs.
 */


#ifndef __WISE_KERMIT_H
#define __WISE_KERMIT_H

#include "wise.h"

enum {
    E_KERMIT_TARGET_FS = 0,
    E_KERMIT_TARGET_FLASH,
    E_KERMIT_TARGET_RAM,
};

int32_t wise_kermit_init(int8_t target, uint32_t param, int8_t uartIntf);

/**
 * @brief Lower the end address a flash download may reach.
 *
 * Call it after wise_kermit_init() and before wise_kermit_load(). By default a
 * flash download may reach the end of the flash, and a partition download the
 * partition header. A download that would go past the limit fails with nothing
 * written past it.
 *
 * @param[in] end_addr  Exclusive end address of the image.
 *
 * @retval WISE_SUCCESS  The limit is set (an end above the current one is ignored).
 * @retval WISE_FAIL     The target is RAM, or end_addr is not above the start address.
 */
int32_t wise_kermit_set_flash_limit(uint32_t end_addr);

int32_t wise_kermit_load(uint32_t *rxDataLen, uint16_t *rxDataCrc);

#endif
