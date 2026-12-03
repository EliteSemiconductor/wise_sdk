#ifndef __BOARD_DEFAULT_CFG_H
#define __BOARD_DEFAULT_CFG_H

#define ES_BOARD_NAME								"ER813x EVK"

/* Console UART, shared by the CLI and the PC tool's ctrl channel (wise_ctrl_packet).
 * The RX buffer holds the tool's DL frames between two main-loop passes. */
#if (defined ES_COMP_ENABLE_UART_0) && (ES_COMP_ENABLE_UART_0 == 1)
#define ES_UART0_BAUDRATE                           460800
#define ES_UART0_TX_PIN                             0
#define ES_UART0_RX_PIN                             1
#define ES_UART0_RX_BUF_SIZE                        1024
#endif

#define BOARD_TCXO_OUTPUT_EN                        0   //0: disable, 1:enable
#define BOARD_PA_TYPE                               0   //0: 10db, 1: 14db
#define BOARD_BAND_MATCHING                         0   //0: 915, 1: 868, 2: 490
#define BOARD_40M_GAIN_CTRL                         1   //1 ~ 8
#define BOARD_40M_GAIN_CTRL_S                       15
#define BOARD_40M_CAP_XTAL_I                        16  //default = 64
#define BOARD_40M_CAP_XTAL_O                        16  //default = 64
#define BOARD_40M_MAINCAP_I_EN                      1   //0/1, XO_40M_MAINCAP_I_EN
#define BOARD_40M_MAINCAP_O_EN                      1   //0/1, XO_40M_MAINCAP_O_EN
#define BOARD_SRAM_RETAIN                           1   //0: 32k, 1: 64K

#define ES_DEVICE_LFOSC_SELECT                      SYS_LFOSC_CLK_SRC_INTERNAL_16K
#define ES_DEVICE_LFOSC_OPTION                      LFOSC_16K_MODE_TEMP_COMP

#define BOARD_BOD_ENALBE                            0
#if (defined BOARD_BOD_ENALBE) && (BOARD_BOD_ENALBE == 1)
#define BOARD_BOD_LEVEL                             4
#define BOARD_BOD_DG_PERIOD                         7
#endif

#endif
