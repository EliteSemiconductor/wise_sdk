/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file wise_epd_drivers.h
 * @brief EPD panel drivers available to ::wise_epd_init, and board-level panel selection.
 *
 * @ingroup WISE_MIDDLEWARE
 *
 * This header belongs to the Middleware layer of the WISE SDK and provides
 * middleware-level interfaces built on top of the Core APIs.
 *
 * Select the panel fitted on the board in the board config file
 * (BOARD_CONFIG_FILE) with one of the WISE_EPD_PANEL_* IDs:
 * @code
 * #define EPD_PANEL    WISE_EPD_PANEL_JD79651_BWR_152X296
 * @endcode
 * Application code then uses only the selected-panel macros:
 * @code
 * static uint8_t frame[WISE_EPD_PANEL_FRAME_BYTES];
 * wise_epd_init(&WISE_EPD_PANEL_DRIVER, &cfg);
 * @endcode
 *
 * Each driver is in its own source file under drivers/. When EPD_PANEL is set,
 * only the selected driver is compiled (and declared); the other driver files
 * compile to nothing, so their code never reaches the image. Without EPD_PANEL
 * every driver is built, for code that picks a driver at run time.
 */

#ifndef __WISE_EPD_DRIVERS_H
#define __WISE_EPD_DRIVERS_H

#include "es_platform_components.h" /* board config: EPD_PANEL */
#include "wise_epd_api.h"

/**
 * @name Panel IDs for EPD_PANEL
 * @{
 */
#define WISE_EPD_PANEL_NONE                 0 /**< No panel on this board: no driver, no WISE_EPD_PANEL_* selection. */
#define WISE_EPD_PANEL_JD_BWRY_122X250      1 /**< ::wise_epd_drv_jd_bwry_122x250 */
#define WISE_EPD_PANEL_JD79651_BWR_152X296  2 /**< ::wise_epd_drv_jd79651_bwr_152x296 */
#define WISE_EPD_PANEL_XT_E0266A146         3 /**< ::wise_epd_drv_xt_e0266a146 */
#define WISE_EPD_PANEL_ID_MAX              255 /**< Largest legal EPD_PANEL value; real panels count up from 1, virtual ones down from here. */
#define WISE_EPD_PANEL_VIRTUAL_BW_128X80    WISE_EPD_PANEL_ID_MAX /**< ::wise_epd_drv_virtual_bw_128x80 (UART text output, no hardware) */
#define WISE_EPD_PANEL_VIRTUAL_BWR_128X80   (WISE_EPD_PANEL_ID_MAX - 1) /**< ::wise_epd_drv_virtual_bwr_128x80 (UART text output, no hardware) */
/** @} */

#if defined(EPD_PANEL) && (((EPD_PANEL) < WISE_EPD_PANEL_NONE) || ((EPD_PANEL) > WISE_EPD_PANEL_ID_MAX))
#error "EPD_PANEL is outside WISE_EPD_PANEL_NONE..WISE_EPD_PANEL_ID_MAX"
#endif

/**
 * @brief 1 when the board config selects a panel, 0 when EPD_PANEL is not
 *        defined or is ::WISE_EPD_PANEL_NONE.
 *
 * For @c #if in application code that should only exist on boards with a
 * panel (for example an EPD test command).
 */
#if defined(EPD_PANEL) && ((EPD_PANEL) != WISE_EPD_PANEL_NONE)
#define WISE_EPD_PANEL_PRESENT 1
#else
#define WISE_EPD_PANEL_PRESENT 0
#endif

/**
 * @brief Non-zero when the driver for panel @p id is part of the build.
 *
 * Used in @c #if by each driver source and by the declarations below: true
 * only for the selected EPD_PANEL, for every panel when EPD_PANEL is not set,
 * and for none of them when EPD_PANEL is ::WISE_EPD_PANEL_NONE.
 */
#if defined(EPD_PANEL)
#define WISE_EPD_DRV_ENABLED(id) ((id) == (EPD_PANEL))
#else
#define WISE_EPD_DRV_ENABLED(id) 1
#endif

#if WISE_EPD_DRV_ENABLED(WISE_EPD_PANEL_JD_BWRY_122X250)
/**
 * 2.13" 122 x 250 black / white / yellow / red panel with JD (FITI) controller.
 * Format ::WISE_EPD_FMT_2BPP_BWRY, 31 bytes per row. BUSY is low while busy.
 * Source: drivers/wise_epd_drv_jd_bwry_122x250.c
 */
extern const WISE_EPD_DRV_T wise_epd_drv_jd_bwry_122x250;
#endif

#if WISE_EPD_DRV_ENABLED(WISE_EPD_PANEL_JD79651_BWR_152X296)
/**
 * BOE 2.66" 152 x 296 black / white / red panel (MEA-266SACJMEE02A) with
 * JD79651 controller. Format ::WISE_EPD_FMT_2BPP_BWR, 38 bytes per row.
 * BUSY is low while busy.
 * Source: drivers/wise_epd_drv_jd79651_bwr_152x296.c
 */
extern const WISE_EPD_DRV_T wise_epd_drv_jd79651_bwr_152x296;
#endif

#if WISE_EPD_DRV_ENABLED(WISE_EPD_PANEL_XT_E0266A146)
/**
 * XT E0266A146 2.66" 152 x 296 black / white / yellow / red panel with
 * JD79661 controller. Format ::WISE_EPD_FMT_2BPP_BWRY, 38 bytes per row.
 * BUSY is low while busy.
 * Source: drivers/wise_epd_drv_xt_jd79661.c
 */
extern const WISE_EPD_DRV_T wise_epd_drv_xt_e0266a146;
#endif

#if WISE_EPD_DRV_ENABLED(WISE_EPD_PANEL_VIRTUAL_BW_128X80)
/**
 * Virtual 128 x 80 black / white panel with no hardware: each frame is drawn
 * as text on a UART, ' ' for pixel value 0 and '*' for 1, one line per row.
 * Format ::WISE_EPD_FMT_1BPP_BW, 16 bytes per row. Needs no wiring
 * (wise_epd_init accepts a NULL cfg). UART: WISE_EPD_VIRTUAL_UART, default
 * STDIO_UART_PORT.
 * Source: drivers/wise_epd_drv_virtual_bw_128x80.c
 */
extern const WISE_EPD_DRV_T wise_epd_drv_virtual_bw_128x80;
#endif

#if WISE_EPD_DRV_ENABLED(WISE_EPD_PANEL_VIRTUAL_BWR_128X80)
/**
 * Virtual 128 x 80 black / white / red panel with no hardware: each frame is
 * drawn as text on a UART, one line per row: ' ' for pixel value 0 (black),
 * '*' for 1 (white), '.' for 2 and 3 (yellow shows as red in this format).
 * Format ::WISE_EPD_FMT_2BPP_BWR, 32 bytes per row. Needs no wiring
 * (wise_epd_init accepts a NULL cfg). UART: WISE_EPD_VIRTUAL_UART, default
 * STDIO_UART_PORT.
 * Source: drivers/wise_epd_drv_virtual_bwr_128x80.c
 */
extern const WISE_EPD_DRV_T wise_epd_drv_virtual_bwr_128x80;
#endif

/*
 * Selected panel, from EPD_PANEL in the board config file.
 *
 *   WISE_EPD_PANEL_DRIVER       driver to pass to wise_epd_init (take its address)
 *   WISE_EPD_PANEL_WIDTH        width in pixels
 *   WISE_EPD_PANEL_HEIGHT       height in pixels
 *   WISE_EPD_PANEL_FORMAT       native WISE_EPD_PIXEL_FMT_T
 *   WISE_EPD_PANEL_ROW_BYTES    bytes per row of a frame buffer
 *   WISE_EPD_PANEL_FRAME_BYTES  bytes of a full frame buffer
 *   WISE_EPD_PANEL_NEEDS_WIRING 1 = real panel: pass a WISE_EPD_CFG_T built from the
 *                               board's EPD_* pins; 0 = no hardware (virtual): pass NULL
 *
 * None of these exist when EPD_PANEL is not defined or is WISE_EPD_PANEL_NONE.
 */
#if WISE_EPD_PANEL_PRESENT

#if (EPD_PANEL == WISE_EPD_PANEL_JD_BWRY_122X250)
#define WISE_EPD_PANEL_DRIVER wise_epd_drv_jd_bwry_122x250
#define WISE_EPD_PANEL_WIDTH  122
#define WISE_EPD_PANEL_HEIGHT 250
#define WISE_EPD_PANEL_FORMAT WISE_EPD_FMT_2BPP_BWRY
#elif (EPD_PANEL == WISE_EPD_PANEL_JD79651_BWR_152X296)
#define WISE_EPD_PANEL_DRIVER wise_epd_drv_jd79651_bwr_152x296
#define WISE_EPD_PANEL_WIDTH  152
#define WISE_EPD_PANEL_HEIGHT 296
#define WISE_EPD_PANEL_FORMAT WISE_EPD_FMT_2BPP_BWR
#elif (EPD_PANEL == WISE_EPD_PANEL_XT_E0266A146)
#define WISE_EPD_PANEL_DRIVER wise_epd_drv_xt_e0266a146
#define WISE_EPD_PANEL_WIDTH  152
#define WISE_EPD_PANEL_HEIGHT 296
#define WISE_EPD_PANEL_FORMAT WISE_EPD_FMT_2BPP_BWRY
#elif (EPD_PANEL == WISE_EPD_PANEL_VIRTUAL_BW_128X80)
#define WISE_EPD_PANEL_DRIVER wise_epd_drv_virtual_bw_128x80
#define WISE_EPD_PANEL_WIDTH  128
#define WISE_EPD_PANEL_HEIGHT 80
#define WISE_EPD_PANEL_FORMAT WISE_EPD_FMT_1BPP_BW
#define WISE_EPD_PANEL_NEEDS_WIRING 0
#elif (EPD_PANEL == WISE_EPD_PANEL_VIRTUAL_BWR_128X80)
#define WISE_EPD_PANEL_DRIVER wise_epd_drv_virtual_bwr_128x80
#define WISE_EPD_PANEL_WIDTH  128
#define WISE_EPD_PANEL_HEIGHT 80
#define WISE_EPD_PANEL_FORMAT WISE_EPD_FMT_2BPP_BWR
#define WISE_EPD_PANEL_NEEDS_WIRING 0
#else
#error "EPD_PANEL is not a known WISE_EPD_PANEL_* ID"
#endif

#ifndef WISE_EPD_PANEL_NEEDS_WIRING
#define WISE_EPD_PANEL_NEEDS_WIRING 1
#endif

#define WISE_EPD_PANEL_ROW_BYTES   WISE_EPD_ROW_BYTES(WISE_EPD_PANEL_WIDTH, WISE_EPD_PANEL_FORMAT)
#define WISE_EPD_PANEL_FRAME_BYTES (WISE_EPD_PANEL_ROW_BYTES * WISE_EPD_PANEL_HEIGHT)

#endif /* WISE_EPD_PANEL_PRESENT */

#endif
