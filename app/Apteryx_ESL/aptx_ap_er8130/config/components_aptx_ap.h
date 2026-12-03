/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 * Component configuration for the Apteryx ESL access point (AP) on
 * ER8130A / subg_soc_9006. Selected through PLATFORM_COMPONENTS_FILE and
 * pulled in by middleware/wise_system/es_platform_components.h.
 */

#ifndef _COMPONENTS_APTX_AP_H
#define _COMPONENTS_APTX_AP_H

/* ==== CORE COMPONENTS ==================================================== */
#define ES_DEVICE_PMU                                   1
#define ES_DEVICE_UART                                  1
#define ES_DEVICE_RADIO                                 1
#define ES_DEVICE_RADIO_INTF_NUM                        1
#define ES_DEVICE_TIMER                                 0
#define ES_DEVICE_SPI                                   0

/* Which UART instances exist; baud rate and pins come from BOARD_CONFIG_FILE. */
#define ES_COMP_ENABLE_UART_0                           1

/* No DMA: the console UART receives by interrupt. */
#define DMA_CH0_FUNC                                    SYS_DMA_FUNC_UNSED
#define DMA_CH1_FUNC                                    SYS_DMA_FUNC_UNSED
#define DMA_CH2_FUNC                                    SYS_DMA_FUNC_UNSED
#define DMA_CH3_FUNC                                    SYS_DMA_FUNC_UNSED
#define DMA_CH4_FUNC                                    SYS_DMA_FUNC_UNSED
#define DMA_CH5_FUNC                                    SYS_DMA_FUNC_UNSED

/* ==== MIDDLEWARE ========================================================= */
#define MIDDLEWARE_WISE_SYSTEM                          1
#define MIDDLEWARE_RETARGET_STDIO                       1
#define STDIO_UART_PORT                                 0
#define MIDDLEWARE_WISE_FLASH_FILESYSTEM                1
/* Off for the system: the console bytes go to aptx_ctrl_cmd.c, not to wise_ctrl_cmd.
 * src/aptx_ctrl_packet.c turns it on for wise_ctrl_packet.c alone, the framing aptx_ctrl_cmd.c uses. */
#ifndef MIDDLEWARE_WISE_CTRL_CMD
#define MIDDLEWARE_WISE_CTRL_CMD                        0
#endif
#define MIDDLEWARE_WISE_KERMIT                          0
#define MIDDLEWARE_WISE_SHELL                           0
#define MIDDLEWARE_WISE_SHELL_V2                        0

#define MIDDLEWARE_WISE_WUTMR_CLK_CAL                   1

#define CONFIG_HDL_PRINTF                               0
#define CONFIG_DRV_PRINTF                               0
#define CONFIG_INTF_PRINTF                              0
#define CONFIG_API_PRINTF                               0

/* ==== APPLICATION ======================================================== */
/* UART used as the Apteryx console (platform_intf_console, wise_cli). */
#define WISE_CLI_UART_INTF                              0

#endif /* _COMPONENTS_APTX_AP_H */
