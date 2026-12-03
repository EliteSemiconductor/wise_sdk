/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/*
 * Virtual 128 x 80 black / white / red panel: draws the frame as text on a
 * UART instead of driving a real EPD, for developing EPD screens without
 * hardware. The three-colour counterpart of wise_epd_drv_virtual_bw_128x80.c.
 *
 * Each row is sent as 128 characters followed by "\r\n", one character per
 * 2-bit pixel value (WISE_EPD_FMT_2BPP_BWR, values of WISE_EPD_COLOR_T):
 *   0 (black)  -> ' '
 *   1 (white)  -> '*'
 *   2 (yellow) -> '.'
 *   3 (red)    -> '.'   the BWR format shows yellow as red, so both print alike
 *
 * There is no SPI or GPIO: the descriptor sets no_bus, so the middleware does
 * not power, reset or poll BUSY, and wise_epd_init accepts a NULL cfg.
 * The output UART is WISE_EPD_VIRTUAL_UART (default: STDIO_UART_PORT, or 0).
 */

#include <stddef.h>

#include "wise_uart_api.h"

#include "../wise_epd_drv.h"
#include "../wise_epd_drivers.h"

/* Compiled only when this panel is selected by EPD_PANEL (see wise_epd_drivers.h). */
#if WISE_EPD_DRV_ENABLED(WISE_EPD_PANEL_VIRTUAL_BWR_128X80)

#define VEPD_WIDTH     (128u)
#define VEPD_HEIGHT    (80u)

#ifndef WISE_EPD_VIRTUAL_UART
#ifdef STDIO_UART_PORT
#define WISE_EPD_VIRTUAL_UART STDIO_UART_PORT
#else
#define WISE_EPD_VIRTUAL_UART 0
#endif
#endif

/* Character for each 2-bit pixel value. */
static const uint8_t vepdChars[4] = {' ', '*', '.', '.'};

static WISE_STATUS _vepd_put(uint8_t c)
{
    int32_t status = wise_uart_write_char(WISE_EPD_VIRTUAL_UART, c);

    return (status == WISE_SUCCESS) ? WISE_SUCCESS : WISE_EPD_ERR_BUS;
}

static WISE_STATUS _vepd_write_frame(const WISE_EPD_FRAME_T *frame)
{
    const uint8_t *row = frame->data;
    WISE_STATUS status = WISE_SUCCESS;
    uint16_t x, y;

    for (y = 0; (y < VEPD_HEIGHT) && (status == WISE_SUCCESS); y++) {
        for (x = 0; (x < VEPD_WIDTH) && (status == WISE_SUCCESS); x++) {
            /* 4 pixels per byte, leftmost pixel in the top two bits */
            uint8_t value = (uint8_t)((row[x / 4] >> (6 - 2 * (x % 4))) & 0x3);

            status = _vepd_put(vepdChars[value]);
        }
        if (status == WISE_SUCCESS) {
            status = _vepd_put('\r');
        }
        if (status == WISE_SUCCESS) {
            status = _vepd_put('\n');
        }
        row += frame->stride;
    }
    return status;
}

/* The frame is already on the terminal once write_frame returns. */
static WISE_STATUS _vepd_refresh(void)
{
    return WISE_SUCCESS;
}

const WISE_EPD_DRV_T wise_epd_drv_virtual_bwr_128x80 = {
    .name        = "virtual_bwr_128x80",
    .width       = VEPD_WIDTH,
    .height      = VEPD_HEIGHT,
    .format      = WISE_EPD_FMT_2BPP_BWR,
    .no_bus      = 1,
    .init        = NULL,
    .write_frame = _vepd_write_frame,
    .refresh     = _vepd_refresh,
    .sleep       = NULL,
};

#endif /* WISE_EPD_DRV_ENABLED(WISE_EPD_PANEL_VIRTUAL_BWR_128X80) */
