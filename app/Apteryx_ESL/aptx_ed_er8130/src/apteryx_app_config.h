#ifndef __APTERYX_APP_CONFIG_H
#define __APTERYX_APP_CONFIG_H

#define APTERYX_MODE_SLAVE
#define APTERYX_USE_WISE_FILE_SYSTEM 1

/* The "epd" CLI test command (src/cli_cmd_epd.c, middleware/wise_epd) exists
 * whenever the board header selected by BOARD_CONFIG_FILE names a panel:
 * EPD_PANEL defined and not WISE_EPD_PANEL_NONE. No build define is needed;
 * boards without a panel simply leave EPD_PANEL out. */
#include "es_platform_components.h"
#include "wise_epd_drivers.h"
#if WISE_EPD_PANEL_PRESENT
#define APTX_ED_EPD_CLI 1
/* Panel reported in ESL_EDRPT_INFO (spec 6.3); builds without a panel leave
 * these out and the ESL layer reports 0. */
#define APTX_ED_EPD_PANEL_ID  EPD_PANEL
#define APTX_ED_EPD_FORMAT    WISE_EPD_PANEL_FORMAT
#define APTX_ED_EPD_WIDTH     WISE_EPD_PANEL_WIDTH
#define APTX_ED_EPD_HEIGHT    WISE_EPD_PANEL_HEIGHT
#else
#define APTX_ED_EPD_CLI 0
#endif

#endif
