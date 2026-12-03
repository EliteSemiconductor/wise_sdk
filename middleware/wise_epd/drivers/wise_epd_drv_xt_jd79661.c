/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/*
 * XT black / white / yellow / red panels with JD79661 controller, ported from
 * the XT vendor driver (epd_drv_XT_common.c: xt_jd79661_init, drv_on,
 * xt_epd_refresh, xt_epd_deep_sleep).
 *
 * Supported panels:
 *   E0266A146  2.66" 152 x 296  (wise_epd_drv_xt_e0266a146)
 *
 * Panel RAM holds 2 bits per pixel, MSB first, with the same values as
 * WISE_EPD_COLOR_T (00 black, 01 white, 10 yellow, 11 red), so frames are sent
 * unchanged. The vendor driver sends ((ALIGN4(width) + 3) / 4) bytes per row,
 * which equals WISE_EPD_ROW_BYTES(width, WISE_EPD_FMT_2BPP_BWRY).
 *
 * The other JD79661 panels of the vendor driver (E0213A316, E0154A216) use the
 * same sequence; add a descriptor with their resolution to support them.
 */

#include <stddef.h>

#include "../wise_epd_drv.h"
#include "../wise_epd_drivers.h"

/* Compiled only when this panel is selected by EPD_PANEL (see wise_epd_drivers.h). */
#if WISE_EPD_DRV_ENABLED(WISE_EPD_PANEL_XT_E0266A146)

#define XT_REFRESH_TIMEOUT_MS (30000u)
#define XT_RESET_TIMEOUT_MS   (10000u) /* vendor: epd_check_busy(10000) after reset */

/* The vendor driver waits on BUSY without a limit; these are upper bounds. */
#ifndef XT_PON_TIMEOUT_MS
#define XT_PON_TIMEOUT_MS (10000u)
#endif
#ifndef XT_POF_TIMEOUT_MS
#define XT_POF_TIMEOUT_MS (5000u)
#endif

#define XT_CMD_PSR  0x00 /* panel setting */
#define XT_CMD_POF  0x02 /* power off */
#define XT_CMD_PON  0x04 /* power on */
#define XT_CMD_DSLP 0x07 /* deep sleep */
#define XT_CMD_DTM1 0x10 /* data start transmission */
#define XT_CMD_DRF  0x12 /* display refresh */
#define XT_CMD_TRES 0x61 /* resolution setting */

#define XT_DSLP_CHECK_CODE 0xA5

/* TRES takes width and height aligned to 4 pixels (vendor ALIGN_WIDTH). */
#define XT_ALIGN4(v) (((v) + 3u) & ~3u)

/*
 * xt_jd79661_init(), split around TRES (0x61), which depends on the panel size.
 * Each entry: length (command + parameters), command, parameters...
 */
static const uint8_t xtInitBeforeTres[] = {
    2, 0x4D, 0x78,                                     /* FITI command */
    3, XT_CMD_PSR, 0x0F, 0x29,                         /* panel setting */
    3, 0x01, 0x07, 0x00,                               /* power setting, VGH/VGL +/-20 V */
    4, 0x03, 0x10, 0x54, 0x44,                         /* power off sequence */
    8, 0x06, 0x0F, 0x0A, 0x2F, 0x25, 0x22, 0x2E, 0x21, /* booster soft start, 47 uH */
    2, 0x50, 0x37,                                     /* VCOM and data interval, border */
    3, 0x60, 0x02, 0x02,                               /* TCON */
};

static const uint8_t xtInitAfterTres[] = {
    2, 0xE7, 0x1C,
    2, 0xE3, 0x22,
    2, 0xB4, 0xD0,
    2, 0xB5, 0x03,
    2, 0xE9, 0x01,
    2, 0x30, 0x08, /* frame rate from OTP */
};

static WISE_STATUS _xt_send_table(const uint8_t *table, uint32_t size)
{
    uint32_t i = 0;

    while (i < size) {
        uint8_t len        = table[i];
        WISE_STATUS status = wise_epd_bus_write_cmd_data(table[i + 1], &table[i + 2], len - 1u);

        if (status != WISE_SUCCESS) {
            return status;
        }
        i += 1u + len;
    }
    return WISE_SUCCESS;
}

static WISE_STATUS _xt_jd79661_init(uint16_t width, uint16_t height)
{
    uint8_t tres[4];
    WISE_STATUS status;

    tres[0] = (uint8_t)(XT_ALIGN4(width) >> 8);
    tres[1] = (uint8_t)(XT_ALIGN4(width) & 0xFF);
    tres[2] = (uint8_t)(XT_ALIGN4(height) >> 8);
    tres[3] = (uint8_t)(XT_ALIGN4(height) & 0xFF);

    status = _xt_send_table(xtInitBeforeTres, sizeof(xtInitBeforeTres));
    if (status != WISE_SUCCESS) {
        return status;
    }
    status = wise_epd_bus_write_cmd_data(XT_CMD_TRES, tres, sizeof(tres));
    if (status != WISE_SUCCESS) {
        return status;
    }
    return _xt_send_table(xtInitAfterTres, sizeof(xtInitAfterTres));
}

static WISE_STATUS _xt_jd79661_write_frame(const WISE_EPD_FRAME_T *frame, uint16_t height)
{
    WISE_STATUS status;
    const uint8_t *row = frame->data;
    uint16_t h;

    status = wise_epd_bus_write_cmd(XT_CMD_DTM1);
    if (status != WISE_SUCCESS) {
        return status;
    }
    /* vendor waits for BUSY after DTM1, before the pixel data */
    status = wise_epd_bus_wait_idle(1000);
    if (status != WISE_SUCCESS) {
        return status;
    }

    wise_epd_bus_data_begin();
    if (frame->stride == frame->row_bytes) {
        /* Rows are contiguous: one burst for the whole frame. */
        status = wise_epd_bus_data_write(row, (uint32_t)frame->row_bytes * height);
    } else {
        for (h = 0; (h < height) && (status == WISE_SUCCESS); h++) {
            status = wise_epd_bus_data_write(row, frame->row_bytes);
            row += frame->stride;
        }
    }
    wise_epd_bus_data_end();

    return status;
}

static WISE_STATUS _xt_jd79661_refresh(void)
{
    static const uint8_t drfParam = 0x00;
    WISE_STATUS status;

    status = wise_epd_bus_write_cmd(XT_CMD_PON);
    if (status != WISE_SUCCESS) {
        return status;
    }
    status = wise_epd_bus_wait_idle(XT_PON_TIMEOUT_MS);
    if (status != WISE_SUCCESS) {
        return status;
    }
    wise_epd_bus_delay_ms(10);

    status = wise_epd_bus_write_cmd_data(XT_CMD_DRF, &drfParam, 1);
    if (status != WISE_SUCCESS) {
        return status;
    }
    wise_epd_bus_delay_ms(10);
    /* the vendor relies on the 10 ms delay; also confirm the refresh started */
    status = wise_epd_bus_wait_busy(1000);
    if (status != WISE_SUCCESS) {
        return status;
    }
    return wise_epd_bus_wait_idle(XT_REFRESH_TIMEOUT_MS);
}

static WISE_STATUS _xt_jd79661_sleep(void)
{
    static const uint8_t pofParam  = 0x00;
    static const uint8_t dslpParam = XT_DSLP_CHECK_CODE;
    WISE_STATUS status;

    status = wise_epd_bus_write_cmd_data(XT_CMD_POF, &pofParam, 1);
    if (status != WISE_SUCCESS) {
        return status;
    }
    /* Best effort: still request deep sleep if power-off did not report idle. */
    status = wise_epd_bus_wait_idle(XT_POF_TIMEOUT_MS);
    wise_epd_bus_delay_ms(20);
    wise_epd_bus_write_cmd_data(XT_CMD_DSLP, &dslpParam, 1);

    return status;
}

/* ---- E0266A146: 2.66" 152 x 296 ---------------------------------------- */

#define XT_E0266A146_WIDTH  (152u)
#define XT_E0266A146_HEIGHT (296u)

static WISE_STATUS _xt_e0266a146_init(void)
{
    return _xt_jd79661_init(XT_E0266A146_WIDTH, XT_E0266A146_HEIGHT);
}

static WISE_STATUS _xt_e0266a146_write_frame(const WISE_EPD_FRAME_T *frame)
{
    return _xt_jd79661_write_frame(frame, XT_E0266A146_HEIGHT);
}

const WISE_EPD_DRV_T wise_epd_drv_xt_e0266a146 = {
    .name       = "xt_e0266a146",
    .width      = XT_E0266A146_WIDTH,
    .height     = XT_E0266A146_HEIGHT,
    .format     = WISE_EPD_FMT_2BPP_BWRY,
    .busy_level = GPIO_LOW,
    .timing =
        {
            /* vendor drv_on(): power 10 ms; RST high 1 ms, low 20 ms, high 20 ms */
            .power_on_ms   = 10,
            .io_ready_ms   = 1,
            .reset_low_ms  = 20,
            .reset_high_ms = 20,
        },
    .reset_timeout_ms   = XT_RESET_TIMEOUT_MS,
    .refresh_timeout_ms = XT_REFRESH_TIMEOUT_MS,
    .init               = _xt_e0266a146_init,
    .write_frame        = _xt_e0266a146_write_frame,
    .refresh            = _xt_jd79661_refresh,
    .sleep              = _xt_jd79661_sleep,
};

#endif /* WISE_EPD_DRV_ENABLED(WISE_EPD_PANEL_XT_E0266A146) */
