#ifndef __APTERYX_ESL_ED_H 
#define __APTERYX_ESL_ED_H

#include <stdint.h>
#include "apteryx.h"

#ifndef APTX_ED_VER_MAJOR
#define APTX_ED_VER_MAJOR               0
#endif

#ifndef APTX_ED_VER_MINOR
#define APTX_ED_VER_MINOR               0
#endif

/* APTX_ED_PROD_ID (aptx_ed_get_product_id): application/common/apteryx_product.h, via apteryx.h */

/* Brings up storage, radio and configuration and takes a sleep lock so the
 * node stays awake for the CLI until aptx_ed_start() decides otherwise. */
int32_t aptx_ed_init();

/* Starts the Apteryx network once.
 *   debugMode = 0: normal ED. The sleep lock from aptx_ed_init() is released
 *                  and the console receiver is turned off, so the node sleeps
 *                  between its MAC windows; the caller suspends its CLI.
 *   debugMode = 1: the lock is kept, the node never sleeps and the console
 *                  keeps working for the CLI. */
int32_t aptx_ed_start(uint8_t debugMode);
void aptx_ed_show_info();

uint32_t aptx_ed_get_fw_version();
uint32_t aptx_ed_get_product_id();

#endif

