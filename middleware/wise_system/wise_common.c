/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

#include "es_platform_components.h"
#if MIDDLEWARE_WISE_SYSTEM
#include "wise_core.h"
#include "wise_flash_api.h"
#include "wise_gpio_api.h"
#include "wise_spi_api.h"
#include "wise_sys_api.h"
#include "wise_tick_api.h"
#include "wise_uart_api.h"
#include "wise_wutmr_api.h"
#include "wise_nfc_api.h"
#include "wise_efuse_api.h"
#include "wise.h"

#if MIDDLEWARE_WISE_SHELL
#include "shell.h"
#elif MIDDLEWARE_WISE_SHELL_V2
#include "wise_shell_v2/intf/intf_shell.h"
#endif

#if MIDDLEWARE_WISE_CTRL_CMD
#include "wise_ctrl_cmd.h"
#include "wise_ctrl_packet.h"
#endif

#ifdef ES_DEVICE_TRX_RADIO
#include "radio_lib/xcvr04/host_intf/host_intf_api.h"
#endif
// #define TASK_PROFILING

#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
#include "wise_file_system.h"
#endif

typedef enum {
    E_TASK_STATE_IDLE = 0,
    E_TASK_STATE_RUN  = 1
} E_TASK_STATE_T;

typedef struct {
    wise_task_proc proc;
    void *pData;
    E_TASK_STATE_T state;
    int8_t name[WISE_MAX_TASK_NAME_LEN];
    uint8_t priority;
    uint32_t lastTS;
#ifdef TASK_PROFILING
    uint32_t totalRunTime;
    uint32_t maxProcessTime;
    uint32_t activeCount;
#endif
} ST_WISE_TASK_T;


typedef struct {
    uint8_t uartIntf;
    WISE_UART_CFG_T config;
    uint8_t *rxBuffer;
    uint32_t rxBufferSize;
    uint8_t *txBuffer;
    uint32_t txBufferSize;
} ST_UART_PRE_CONF_T;

static uint32_t rebootAfterMs   = 0;
static uint32_t rebootTimeStart = 0;

static ST_WISE_TASK_T taskBank[WISE_MAX_TASK_NUM];

#if (ES_UART0_RX_BUF_SIZE != 0)
uint8_t uartRxBuffer0[ES_UART0_RX_BUF_SIZE];
#else
#define uartRxBuffer0 NULL
#endif

#if (ES_UART1_RX_BUF_SIZE != 0)
uint8_t uartRxBuffer1[ES_UART1_RX_BUF_SIZE];
#else
#define uartRxBuffer1 NULL
#endif

#if (ES_UART2_RX_BUF_SIZE != 0)
uint8_t uartRxBuffer2[ES_UART2_RX_BUF_SIZE];
#else
#define uartRxBuffer2 NULL
#endif

#if (ES_UART0_TX_BUF_SIZE != 0)
uint8_t uartTxBuffer0[ES_UART0_TX_BUF_SIZE];
#else
#define uartTxBuffer0 NULL
#endif

#if (ES_UART1_TX_BUF_SIZE != 0)
uint8_t uartTxBuffer1[ES_UART1_TX_BUF_SIZE];
#else
#define uartTxBuffer1 NULL
#endif

#if (ES_UART2_TX_BUF_SIZE != 0)
uint8_t uartTxBuffer2[ES_UART2_TX_BUF_SIZE];
#else
#define uartTxBuffer2 NULL
#endif

/* An enabled UART with a TX buffer (ES_UART<n>_TX_BUF_SIZE != 0): the main loop also sends
 * from it (wise_uart_proc). Without one, TX is blocking and there is nothing to send. */
#if (defined(ES_COMP_ENABLE_UART_0) && (ES_COMP_ENABLE_UART_0 == ENABLE) && (ES_UART0_TX_BUF_SIZE != 0))
#define UART_TX_BUFFERED 1
#endif
#if (defined(ES_COMP_ENABLE_UART_1) && (ES_COMP_ENABLE_UART_1 == ENABLE) && (ES_UART1_TX_BUF_SIZE != 0))
#define UART_TX_BUFFERED 1
#endif
#if (defined(ES_COMP_ENABLE_UART_2) && (ES_COMP_ENABLE_UART_2 == ENABLE) && (ES_UART2_TX_BUF_SIZE != 0))
#define UART_TX_BUFFERED 1
#endif

static void _platform_init();
static void _peripheral_init();
static void _peripheral_restore();
static uint32_t _crc32c(uint32_t poly, uint32_t crc, const uint8_t *buf, size_t len);
static void _derive_chip_unique(void);
static void _soft_init();
static void _hal_proc();
static void _soft_proc();
static void _wise_process_task();
void _wise_uart_dispatch_task();

extern void _wise_process_event();
extern uint8_t _wise_get_evt_num();
extern void _wise_schlr_proc();
extern uint32_t _wise_schlr_next_event_ms(void);
extern void retarget_set_port(int uartPort);

/* ------------------------------------------------------------------------- */
/*                          deferred boot fault log                          */
/*                                                                           */
/* Anything running before _peripheral_init() brings UART up cannot report    */
/* itself - stdout does not exist yet, so both halting and printing there are */
/* invisible. Such faults are recorded here and surfaced once stdout is alive.*/
/* Zero-initialised by bssInit() before main().                               */
/* ------------------------------------------------------------------------- */

static WISE_BOOT_FAULT_T bootFault[WISE_BOOT_FAULT_MAX];
static uint32_t          bootFaultNum;

/* _platform_init() steps: one bit per step, set when the step fails.
   _platform_init() turns the bits into boot fault records at its end;
   wise_init() prints them once UART is up. */
#define BOOT_FAIL_CORE_INIT        (1UL << 0)
#define BOOT_FAIL_LFOSC_SRC_CONFIG (1UL << 1)
#define BOOT_FAIL_LFOSC_CALIB      (1UL << 2)
#define BOOT_FAIL_WUTMR_INIT       (1UL << 3)
#define BOOT_FAIL_TICK_INIT        (1UL << 4)

typedef struct {
    uint32_t    mask;
    const char *stage;
} BOOT_FAIL_STAGE_T;

static const BOOT_FAIL_STAGE_T bootFailStage[] = {
    {BOOT_FAIL_CORE_INIT,        "wise_core_init"},
    {BOOT_FAIL_LFOSC_SRC_CONFIG, "lfosc_clk_src_config"},
    {BOOT_FAIL_LFOSC_CALIB,      "lfosc_clk_calibration"},
    {BOOT_FAIL_WUTMR_INIT,       "wutmr_init"},
    {BOOT_FAIL_TICK_INIT,        "tick_init"},
};

void wise_boot_fault_record(const char *stage, int32_t status)
{
    if (WISE_SUCCESS == status) {
        return;
    }

    if (bootFaultNum < WISE_BOOT_FAULT_MAX) {
        bootFault[bootFaultNum].stage  = stage;
        bootFault[bootFaultNum].status = status;
    }

    /* keep counting past the array so an overflow stays visible */
    bootFaultNum++;
}

uint32_t wise_boot_fault_count(void)
{
    return bootFaultNum;
}

int32_t wise_boot_fault_get(uint32_t idx, WISE_BOOT_FAULT_T *fault)
{
    if ((NULL == fault) || (idx >= bootFaultNum) || (idx >= WISE_BOOT_FAULT_MAX)) {
        return WISE_FAIL;
    }

    *fault = bootFault[idx];

    return WISE_SUCCESS;
}

/* Turn the _platform_init() fail bits into boot fault records. */
static void _record_boot_fail_mask(uint32_t fail_mask)
{
    uint32_t i;

    for (i = 0; i < (sizeof(bootFailStage) / sizeof(bootFailStage[0])); i++) {
        if ((fail_mask & bootFailStage[i].mask) != 0U) {
            wise_boot_fault_record(bootFailStage[i].stage, WISE_FAIL);
        }
    }
}

/* Reported instead of print_info() when something failed before UART existed.
   The system is kept alive rather than halted: UART and the shell are up by
   this point, so staying in a degraded mode is what makes the failure visible
   and diagnosable at all. */
static void _show_init_fault(void)
{
    WISE_BOOT_FAULT_T fault;
    uint32_t total = wise_boot_fault_count();
    uint32_t shown = (total > WISE_BOOT_FAULT_MAX) ? WISE_BOOT_FAULT_MAX : total;
    uint32_t i;

    printf("\n");
    printf("\n");
    printf("========================================\n");
    printf("DEGRADED MODE - %lu boot fault(s)\n", (unsigned long)total);
    printf("Built@ %s %s\n", __DATE__, __TIME__);
    printf("Platform: %s CHIP_ID=%08lx expected=%08x\n",
           CHIP_SOC_UNIQUE, wise_sys_get_chip_id(), (unsigned int)ESMT_SOC_CHIP_ID);

    for (i = 0; i < shown; i++) {
        if (WISE_SUCCESS == wise_boot_fault_get(i, &fault)) {
            printf("  [%lu] %-24s status=%ld\n",
                   (unsigned long)i, fault.stage, (long)fault.status);
        }
    }

    if (total > shown) {
        printf("  ... %lu more not retained\n", (unsigned long)(total - shown));
    }

    printf("Peripherals are not fully initialised.\n");
    printf("Shell is available for diagnosis.\n");
    printf("========================================\n");

    fflush(stdout);
}


static ST_UART_PRE_CONF_T uartCfg[] = {
#if (defined(ES_COMP_ENABLE_UART_0) && (ES_COMP_ENABLE_UART_0 == ENABLE))
    {
        0,
        {
            ES_UART0_BAUDRATE,
            E_UART_DATA_8_BIT,
            E_UART_PARITY_NONE,
            E_UART_STOP_1_BIT,
            0,
        },
        uartRxBuffer0,
        ES_UART0_RX_BUF_SIZE,
        uartTxBuffer0,
        ES_UART0_TX_BUF_SIZE,
    },
#endif
#if (defined(ES_COMP_ENABLE_UART_1) && (ES_COMP_ENABLE_UART_1 == ENABLE))
    {
        1,
        {
            ES_UART1_BAUDRATE,
            E_UART_DATA_8_BIT,
            E_UART_PARITY_NONE,
            E_UART_STOP_1_BIT,
            0,
        },
        uartRxBuffer1,
        ES_UART1_RX_BUF_SIZE,
        uartTxBuffer1,
        ES_UART1_TX_BUF_SIZE,
    },
#endif
#if (defined(ES_COMP_ENABLE_UART_2) && (ES_COMP_ENABLE_UART_2 == ENABLE))
    {
        2,
        {
            ES_UART2_BAUDRATE,
            E_UART_DATA_8_BIT,
            E_UART_PARITY_NONE,
            E_UART_STOP_1_BIT,
            0,
        },
        uartRxBuffer2,
        ES_UART2_RX_BUF_SIZE,
        uartTxBuffer2,
        ES_UART2_TX_BUF_SIZE,
    },
#endif
};

uint8_t uartIOCfg[][2] = {
#if (defined(ES_COMP_ENABLE_UART_0) && (ES_COMP_ENABLE_UART_0 == ENABLE))
    {MODE_PIO_FUNC_UART0_TX, ES_UART0_TX_PIN}, {MODE_PIO_FUNC_UART0_RX, ES_UART0_RX_PIN},
#endif
#if (defined(ES_COMP_ENABLE_UART_1) && (ES_COMP_ENABLE_UART_1 == ENABLE))
    {MODE_PIO_FUNC_UART1_TX, ES_UART1_TX_PIN}, {MODE_PIO_FUNC_UART1_RX, ES_UART1_RX_PIN},
#endif
#if (defined(ES_COMP_ENABLE_UART_2) && (ES_COMP_ENABLE_UART_2 == ENABLE))
    {MODE_PIO_FUNC_UART2_TX, ES_UART2_TX_PIN}, {MODE_PIO_FUNC_UART2_RX, ES_UART2_RX_PIN},
#endif
};

static const uint8_t dma_channel_map[SYS_DMA_CHANNEL_NUM] = {DMA_CH0_FUNC, DMA_CH1_FUNC, DMA_CH2_FUNC, DMA_CH3_FUNC, DMA_CH4_FUNC, DMA_CH5_FUNC};

static const WISE_SYS_BOARD_PROPERTY_T boardProperty = {.tcxo_output_en       = BOARD_TCXO_OUTPUT_EN,
                                                        .pa_type              = BOARD_PA_TYPE,
                                                        .matching_type        = BOARD_BAND_MATCHING,
                                                        .gain_ctrl_40m        = BOARD_40M_GAIN_CTRL,
                                                        .gain_ctrl_40m_s      = BOARD_40M_GAIN_CTRL_S,
                                                        .cap_xtal_i           = BOARD_40M_CAP_XTAL_I,
                                                        .cap_xtal_o           = BOARD_40M_CAP_XTAL_O,
                                                        .maincap_xtal_i       = BOARD_40M_MAINCAP_I_EN,
                                                        .maincap_xtal_o       = BOARD_40M_MAINCAP_O_EN,
                                                        .cap_lpxtal_i         = BOARD_32K_CAP_LPXTAL_I,
                                                        .cap_lpxtal_o         = BOARD_32K_CAP_LPXTAL_O,
                                                        .maincap_lpxtal_i     = BOARD_32K_MAINCAP_I_EN,
                                                        .maincap_lpxtal_o     = BOARD_32K_MAINCAP_O_EN,
                                                        .gain_lpxtal          = BOARD_32K_LPXTAL_GAIN,
                                                        .sram_retain          = BOARD_SRAM_RETAIN,
                                                        .ext32k_lp_workaround = BOARD_EXT32K_LP_WORKAROUND,
                                                        .ulpldo_vref          = BOARD_ULPLDO_VREF,
                                                        .ulpldo_enmode        = BOARD_ULPLDO_ENMODE};

static void _platform_init()
{
    uint32_t boot_fail_mask = 0;
    WISE_LFOSC_SRC_T oscCfg = {
        .clk_src          = ES_DEVICE_LFOSC_SELECT,
        .mode.mode_select = ES_DEVICE_LFOSC_OPTION,
        .calFinish        = 0,
    };

    /* Deliberately no halt here: UART is not up until _peripheral_init(), so
       stopping at this point would produce no output at all. Record the fault
       and keep going - bringing UART up is what makes it reportable. */
    if (wise_core_init() != WISE_SUCCESS) {
        boot_fail_mask |= BOOT_FAIL_CORE_INIT;
    }

    wise_sys_set_board_property(&boardProperty);

#ifdef TARGET_APP
    if (wise_sys_lfosc_clk_src_config(oscCfg) != WISE_SUCCESS) {
        boot_fail_mask |= BOOT_FAIL_LFOSC_SRC_CONFIG;
    }

    if (wise_sys_lfosc_clk_calibration() != WISE_SUCCESS) {
        boot_fail_mask |= BOOT_FAIL_LFOSC_CALIB;
    }

    if (wise_wutmr_init() != WISE_SUCCESS) {
        boot_fail_mask |= BOOT_FAIL_WUTMR_INIT;
    }

    wise_wutmr_enable();

    wise_sys_init_dma_channel(dma_channel_map);

    wise_sys_dma_channel_export();
#endif

    wise_gpio_init();

    if (wise_tick_init() != WISE_SUCCESS) {
        boot_fail_mask |= BOOT_FAIL_TICK_INIT;
    }

    wise_flash_init();
    wise_efuse_init();


#if (defined BOARD_BOD_ENALBE) && (BOARD_BOD_ENALBE == 1)
#ifdef BOARD_BOD_DG_PERIOD
    wise_sys_config_bod_deglitch(1, BOARD_BOD_DG_PERIOD);
#endif
    wise_sys_enable_bod(BOARD_BOD_LEVEL, 1);
#endif

    wise_nfc_switch_pwr_src(NFC_PWR_MODE_PASSIVE); //for power consumption, initially set NFC power source to passive mode

    _record_boot_fail_mask(boot_fail_mask);
}

static void _peripheral_init()
{
    int i;
    int cfgNum             = 0;
    WISE_BUFFER_T rxBuffer = {0}, txBuffer = {0};

    wise_uart_init();

    cfgNum = sizeof(uartCfg) / sizeof(ST_UART_PRE_CONF_T);
    for (i = 0; i < cfgNum; i++) {
        rxBuffer.length = uartCfg[i].rxBufferSize;
        rxBuffer.addr   = (uint32_t)uartCfg[i].rxBuffer;
        txBuffer.length = uartCfg[i].txBufferSize;
        txBuffer.addr   = (uint32_t)uartCfg[i].txBuffer;

        wise_uart_config(uartCfg[i].uartIntf, &uartCfg[i].config);
        wise_uart_set_buffer(uartCfg[i].uartIntf, &rxBuffer, &txBuffer);
        wise_uart_enable(uartCfg[i].uartIntf, WISE_UART_FLAG_RX | WISE_UART_FLAG_TX);
        wise_uart_enable_interrupt(uartCfg[i].uartIntf);
    }

#ifdef STDIO_UART_PORT
    retarget_set_port(STDIO_UART_PORT);
#endif

    cfgNum = sizeof(uartIOCfg) / 2;
    for (i = 0; i < cfgNum; i++) {
        wise_gpio_func_cfg(uartIOCfg[i][1], uartIOCfg[i][0]);
    }

#if (defined MIDDLEWARE_WISE_WUTMR_CLK_CAL) && (MIDDLEWARE_WISE_WUTMR_CLK_CAL == 1)
    debug_print("LFOSC sel=%d\n", ES_DEVICE_LFOSC_SELECT);
    if (ES_DEVICE_LFOSC_SELECT != SYS_LFOSC_CLK_SRC_EXTERNAL_32K) {
        wise_wutmr_clk_calibrate(2000); //sw clock calibration for 1000ms
    }
#endif
}

/* Operation mode re-applied to each uartCfg[] entry after a sleep; set with
   wise_uart_set_restore_mode(), both directions on until then. */
static uint8_t uartRestoreMode[sizeof(uartCfg) / sizeof(ST_UART_PRE_CONF_T) + 1];
static uint8_t uartRestoreModeInit = 0;

static void _uart_restore_mode_init(void)
{
    int i;
    int cfgNum = sizeof(uartCfg) / sizeof(ST_UART_PRE_CONF_T);

    if (uartRestoreModeInit) {
        return;
    }
    for (i = 0; i < cfgNum; i++) {
        uartRestoreMode[i] = WISE_UART_FLAG_RX | WISE_UART_FLAG_TX;
    }
    uartRestoreModeInit = 1;
}

void wise_uart_set_restore_mode(uint8_t uartIntf, uint8_t opMode)
{
    int i;
    int cfgNum = sizeof(uartCfg) / sizeof(ST_UART_PRE_CONF_T);

    _uart_restore_mode_init();
    for (i = 0; i < cfgNum; i++) {
        if (uartCfg[i].uartIntf == uartIntf) {
            uartRestoreMode[i] = opMode;
        }
    }
}

static void _peripheral_restore()
{
    int i;
    int cfgNum = 0;

    _uart_restore_mode_init();
    cfgNum = sizeof(uartCfg) / sizeof(ST_UART_PRE_CONF_T);
    for (i = 0; i < cfgNum; i++) {
        wise_uart_config(uartCfg[i].uartIntf, &uartCfg[i].config);
        wise_uart_enable(uartCfg[i].uartIntf, uartRestoreMode[i]);
        wise_uart_enable_interrupt(uartCfg[i].uartIntf);
    }

    cfgNum = sizeof(uartIOCfg) / 2;
    for (i = 0; i < cfgNum; i++) {
        wise_gpio_func_cfg(uartIOCfg[i][1], uartIOCfg[i][0]);
    }
}

#if (MIDDLEWARE_WISE_SHELL || MIDDLEWARE_WISE_SHELL_V2 || MIDDLEWARE_WISE_CTRL_CMD)
void _wise_uart_dispatch_task()
{
    uint8_t inputC;

    if ((wise_uart_check_data_len(STDIO_UART_PORT) > 0) && (wise_uart_read_char(STDIO_UART_PORT, &inputC) != WISE_FAIL)) {
#if (MIDDLEWARE_WISE_CTRL_CMD == ENABLE) && (CTRL_CMD_UART_PORT == STDIO_UART_PORT)
        if (wise_pkt_input(inputC)) {
            return;
        }
#endif

#if MIDDLEWARE_WISE_SHELL
        eshell_char_input(inputC);
#elif MIDDLEWARE_WISE_SHELL_V2
        shell_process_char(inputC);
#endif
    }

#if (MIDDLEWARE_WISE_CTRL_CMD == ENABLE) && (CTRL_CMD_UART_PORT != STDIO_UART_PORT)
    if ((wise_uart_check_data_len(CTRL_CMD_UART_PORT) > 0) && (wise_uart_read_char(CTRL_CMD_UART_PORT, &inputC) != WISE_FAIL)) {
        wise_pkt_input(inputC);
    }
#endif
}

#if MIDDLEWARE_WISE_CTRL_CMD
static int32_t _ctrl_pkt_handler(uint8_t *buffer, int len)
{
    if (len > 0) {
        wise_ctrl_cmd_process(buffer, len);
    }

    return WISE_SUCCESS;
}

static int32_t _ctrl_pkt_output(uint8_t *buffer, int len)
{
    if (len > 0) {
        while(len > 0)
        {
            wise_uart_write_char(CTRL_CMD_UART_PORT, *buffer);
            len--;
            buffer++;
        }
    }
    return WISE_SUCCESS;
}
#endif // MIDDLEWARE_WISE_CTRL_CMD

#endif //(MIDDLEWARE_WISE_SHELL|| MIDDLEWARE_WISE_SHELL_V2 || MIDDLEWARE_WISE_CTRL_CMD)

/* ------------------------------------------------------------------------- */
/*                              device address                               */
/*                                                                           */
/* The flash UID is folded into two CRC-32 words (first half, second half)   */
/* and the low 24 bits of each form a 48-bit MAC-style device address. The   */
/* first byte is forced to a locally administered unicast address.           */
/* ------------------------------------------------------------------------- */

#define WISE_UID_CRC_POLY 0xC8DF352F /* CRC-32/AUTOSAR (0xF4ACFB13), reflected */
#define WISE_UID_CRC_INIT 0x00000000

static uint8_t devAddr[WISE_DEVICE_ADDR_LEN];
static uint8_t devAddrValid = 0;

static uint32_t _crc32c(uint32_t poly, uint32_t crc, const uint8_t *buf, size_t len)
{
    int k;

    crc = ~crc;
    while (len--) {
        crc ^= *buf++;
        for (k = 0; k < 8; k++) {
            crc = (crc & 1) ? ((crc >> 1) ^ poly) : (crc >> 1);
        }
    }

    return ~crc;
}

static void _derive_chip_unique(void)
{
    uint8_t flashUid[64];
    uint8_t flashUidLen = sizeof(flashUid);
    uint8_t half;
    uint32_t high, low;
    int32_t status;

    devAddrValid = 0;
    memset(devAddr, 0, sizeof(devAddr));

    status = wise_flash_get_uid(flashUid, &flashUidLen);
    if ((WISE_SUCCESS != status) || (flashUidLen < 2)) {
        return;
    }

    half = flashUidLen >> 1;
    high = _crc32c(WISE_UID_CRC_POLY, WISE_UID_CRC_INIT, &flashUid[0], half);
    low  = _crc32c(WISE_UID_CRC_POLY, WISE_UID_CRC_INIT, &flashUid[half], half);

    devAddr[0]   = (uint8_t)(((high >> 16) & 0xFC) | 0x02); /* U/L set, I/G clear */
    devAddr[1]   = (uint8_t)(high >> 8);
    devAddr[2]   = (uint8_t)(high);
    devAddr[3]   = (uint8_t)(low >> 16);
    devAddr[4]   = (uint8_t)(low >> 8);
    devAddr[5]   = (uint8_t)(low);
    devAddrValid = 1;
}

int32_t wise_get_device_addr(uint8_t *addr)
{
    if (NULL == addr) {
        return WISE_FAIL;
    }

    memcpy(addr, devAddr, WISE_DEVICE_ADDR_LEN);

    return devAddrValid ? WISE_SUCCESS : WISE_FAIL;
}

static void _soft_init()
{
    memset(taskBank, 0, sizeof(taskBank));

    _derive_chip_unique();

#if MIDDLEWARE_WISE_SYSTEM
    wise_event_init();
    wise_schlr_init();
#endif

#if MIDDLEWARE_WISE_SHELL_V2
    intf_shell_init();
#elif MIDDLEWARE_WISE_SHELL
    eshell_init();
#endif

#if MIDDLEWARE_WISE_CTRL_CMD
    wise_ctrl_cmd_init();
    wise_pkt_init(_ctrl_pkt_output, _ctrl_pkt_handler);
#endif

#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
    wise_fs_init();
#endif
}

static void _hal_proc()
{
    wise_sys_proc();

#ifdef UART_TX_BUFFERED
    wise_uart_proc();
#endif
}

static void _soft_proc()
{
    _wise_process_task();

#if MIDDLEWARE_WISE_SYSTEM
    _wise_process_event();
    _wise_schlr_proc();
#endif

#if (MIDDLEWARE_WISE_SHELL || MIDDLEWARE_WISE_SHELL_V2 || MIDDLEWARE_WISE_CTRL_CMD)
    _wise_uart_dispatch_task();

#if MIDDLEWARE_WISE_CTRL_CMD
    wise_pkt_proc();
#endif // MIDDLEWARE_WISE_CTRL_CMD
#endif

#ifdef ES_DEVICE_TRX_RADIO
    host_intf_poll_radio_int_pin();
#endif

    if (rebootAfterMs > 0) {
        uint32_t timeLapsed = wise_tick_get_counter() - rebootTimeStart;

        if (timeLapsed > MS_TO_CLK(rebootAfterMs)) {
            wise_sys_chip_reset();
        }
    }
}

int32_t wise_init()
{
    uint32_t status;

    _platform_init();
    _peripheral_init();
    _soft_init();

    if (wise_boot_fault_count() == 0U) {
        status = WISE_SUCCESS;
    } else {
        status = WISE_FAIL;
        _show_init_fault();
    }

    return status;
}

static void _wise_pm_proc(void);

void wise_main_proc()
{
    _hal_proc();
    _soft_proc();
    _wise_pm_proc();
}

void wise_system_idle(uint32_t idleMs)
{
    WISE_DECLARE_CRITICAL;

    WISE_ENTER_CRITICAL();

    if (idleMs != WISE_TIME_FOREVER) {
        wise_wutmr_enable_int();
        wise_wutmr_start(idleMs, WISE_WUTMR_ONE_SHOT);
    }

    wise_sys_set_cpu_pd();
    wise_system_restore();

    if (idleMs != WISE_TIME_FOREVER) {
        wise_wutmr_stop();
        wise_wutmr_disable_int();
    }

    WISE_EXIT_CRITICAL();
}

void wise_system_sleep(uint32_t sleepMs)
{
    WISE_DECLARE_CRITICAL;

    WISE_ENTER_CRITICAL();

    if (sleepMs != WISE_TIME_FOREVER) {
        wise_wutmr_enable_int();
        wise_wutmr_start(sleepMs, WISE_WUTMR_ONE_SHOT);
    }

    wise_sys_enter_sleep_mode();
    wise_system_restore();

    if (sleepMs != WISE_TIME_FOREVER) {
        wise_wutmr_stop();
        wise_wutmr_disable_int();
    }

    WISE_EXIT_CRITICAL();
}

void wise_system_restore()
{
    _peripheral_restore();
}

/* ------------------------------------------------------------------------- */
/*                               power manager                               */
/*                                                                           */
/* The application opts in with wise_pm_enable(). From then on the end of    */
/* every wise_main_proc() pass asks whether anything still needs the CPU:    */
/* a task in RUN state, a queued event, a scheduler callback due soon, a     */
/* sleep lock held by a module, pending UART traffic or a pending reboot.    */
/* If nothing does, the system sleeps until the next scheduler callback      */
/* (minus a wake margin) or, with nothing scheduled, until an interrupt.     */
/* ------------------------------------------------------------------------- */

typedef struct {
    E_PWR_MODE_EN_T enable;
    uint8_t lockCount;
    uint32_t sleepNum;
    uint32_t sleepUntimedNum;
    uint32_t sleepMsTotal;
    uint32_t lastSleepMs;
    E_WISE_PM_BLOCKER_T lastBlocker;
} ST_WISE_PM_T;

static ST_WISE_PM_T pmCtrl;

void wise_pm_enable(E_PWR_MODE_EN_T enable)
{
    pmCtrl.enable = enable;
}

E_PWR_MODE_EN_T wise_pm_is_enabled(void)
{
    return pmCtrl.enable;
}

void wise_pm_sleep_lock(void)
{
    WISE_DECLARE_CRITICAL;

    WISE_ENTER_CRITICAL();
    if (pmCtrl.lockCount < 0xff) {
        pmCtrl.lockCount++;
    }
    WISE_EXIT_CRITICAL();
}

void wise_pm_sleep_unlock(void)
{
    WISE_DECLARE_CRITICAL;

    WISE_ENTER_CRITICAL();
    if (pmCtrl.lockCount > 0) {
        pmCtrl.lockCount--;
    }
    WISE_EXIT_CRITICAL();
}

uint8_t wise_pm_sleep_lock_count(void)
{
    return pmCtrl.lockCount;
}

void wise_pm_get_info(WISE_PM_INFO_T *info)
{
    if (NULL == info) {
        return;
    }

    info->enable          = pmCtrl.enable;
    info->lockCount       = pmCtrl.lockCount;
    info->sleepNum        = pmCtrl.sleepNum;
    info->sleepUntimedNum = pmCtrl.sleepUntimedNum;
    info->sleepMsTotal    = pmCtrl.sleepMsTotal;
    info->lastSleepMs     = pmCtrl.lastSleepMs;
    info->lastBlocker     = pmCtrl.lastBlocker;
}

/* Decide whether the system may sleep now and for how long. */
static E_WISE_PM_BLOCKER_T _pm_check(uint32_t *sleepMs)
{
    int i;
    int uartNum;
    uint32_t nextMs;

    if (pmCtrl.lockCount > 0) {
        return E_WISE_PM_BLK_LOCK;
    }

    for (i = 0; i < WISE_MAX_TASK_NUM; i++) {
        if ((taskBank[i].proc) && (E_TASK_STATE_RUN == taskBank[i].state)) {
            return E_WISE_PM_BLK_TASK;
        }
    }

    if (_wise_get_evt_num() > 0) {
        return E_WISE_PM_BLK_EVENT;
    }

    if (rebootAfterMs > 0) {
        return E_WISE_PM_BLK_REBOOT;
    }

    nextMs = _wise_schlr_next_event_ms();
    if (WISE_TIME_FOREVER == nextMs) {
        *sleepMs = WISE_TIME_FOREVER;
    } else if (nextMs < WISE_PM_MIN_SLEEP_MS) {
        return E_WISE_PM_BLK_SCHLR;
    } else {
        *sleepMs = nextMs - WISE_PM_WAKE_MARGIN_MS;

        /* Whole tick wraps slept through are lost to the scheduler (see
           WISE_PM_MAX_SLEEP_MS): take a long wait in several sleeps. */
        if (*sleepMs > WISE_PM_MAX_SLEEP_MS) {
            *sleepMs = WISE_PM_MAX_SLEEP_MS;
        }
    }

    /* UART last: nothing received that the next pass must consume, and
       nothing still leaving the transmitter (flush may wait a few bit times). */
    uartNum = sizeof(uartCfg) / sizeof(ST_UART_PRE_CONF_T);
    for (i = 0; i < uartNum; i++) {
        if (wise_uart_check_data_len(uartCfg[i].uartIntf) > 0) {
            return E_WISE_PM_BLK_UART;
        }
        if (WISE_SUCCESS != wise_uart_flush_tx(uartCfg[i].uartIntf)) {
            return E_WISE_PM_BLK_UART;
        }
    }

    return E_WISE_PM_BLK_NONE;
}

static void _wise_pm_proc(void)
{
    uint32_t sleepMs = WISE_TIME_FOREVER;
    E_WISE_PM_BLOCKER_T blocker;

    if (E_WISE_PM_ENABLE != pmCtrl.enable) {
        return;
    }

    blocker            = _pm_check(&sleepMs);
    pmCtrl.lastBlocker = blocker;
    if (E_WISE_PM_BLK_NONE != blocker) {
        return;
    }

    if (WISE_TIME_FOREVER == sleepMs) {
        pmCtrl.sleepUntimedNum++;
    } else {
        pmCtrl.sleepNum++;
        pmCtrl.sleepMsTotal += sleepMs;
        pmCtrl.lastSleepMs   = sleepMs;
    }

    wise_system_sleep(sleepMs);
}

#if 0
void gpio_pin_irq_callback(void* cb_data)
{
	printf("%s: cb_data pointer = %p\n", __func__, cb_data);
}

void rtc_alarm0_isr_cb(void* cb_data)
{
	printf("[%s] ALARM!! \n", __func__);
}
#endif

void pmu_isr_cb(void *cb_data)
{
    printf("[%s] BOD event!! \n", __func__);
}

int8_t wise_create_task(wise_task_proc pollProc, void *pData, int8_t *name, uint8_t priority)
{
    int i;
    ST_WISE_TASK_T *newTask = NULL;

    for (i = 0; i < WISE_MAX_TASK_NUM; i++) {
        newTask = &taskBank[i];

        if (newTask->proc == NULL) {
            newTask->proc     = pollProc;
            newTask->pData    = pData;
            newTask->state    = E_TASK_STATE_IDLE;
            newTask->priority = priority;
            newTask->lastTS   = 0;

            if (name) {
                strncpy((char *)newTask->name, (char *)name, WISE_MAX_TASK_NAME_LEN - 1);
            } else {
                newTask->name[0] = 0;
            }

            return i;
        }
    }

    return WISE_INVALID_INDEX;
}

int8_t wise_remove_task(int8_t taskId)
{
    if ((taskId >= 0) && (taskId < WISE_MAX_TASK_NUM)) {
        memset(&taskBank[taskId], 0, sizeof(ST_WISE_TASK_T));
    }

    return WISE_SUCCESS;
}

int8_t wise_set_task_active(int8_t taskId)
{
    if ((taskId >= 0) && (taskId < WISE_MAX_TASK_NUM)) {
        taskBank[taskId].state = E_TASK_STATE_RUN;
    }

    return WISE_SUCCESS;
}

int8_t wise_set_task_idle(int8_t taskId)
{
    if ((taskId >= 0) && (taskId < WISE_MAX_TASK_NUM)) {
        taskBank[taskId].state = E_TASK_STATE_IDLE;
    }

    return WISE_SUCCESS;
}

int8_t wise_request_reboot(uint32_t afterMs)
{
    if (rebootAfterMs != 0) {
        debug_print("already in rebooting\n");
        return WISE_FAIL;
    }

    rebootAfterMs   = afterMs;
    rebootTimeStart = wise_tick_get_counter();

    return WISE_SUCCESS;
}

static void _wise_process_task()
{
    int i;

    for (i = 0; i < WISE_MAX_TASK_NUM; i++) {
        ST_WISE_TASK_T *pTask = &taskBank[i];

        if ((pTask->proc) && (pTask->state == E_TASK_STATE_RUN)) {
#ifdef TASK_PROFILING
            uint32_t startTime   = (uint32_t)wise_rtc_get_clock_value();
            uint32_t processTime = 0;

            (pTask->proc)(pTask->pData);

            processTime = (uint32_t)wise_rtc_get_clock_value() - startTime;

            if (processTime > pTask->maxProcessTime) {
                pTask->maxProcessTime = processTime;
            }
            pTask->totalRunTime += processTime;
            pTask->activeCount++;
#else
            (pTask->proc)(pTask->pData);
#endif
        }
    }

#ifdef TASK_PROFILING
    if (profilingClearReq) {
        wise_task_profiling_reset();
        profilingClearReq = 0;
    }
#endif
}

uint8_t *debugPins  = NULL;
uint8_t debugPinNum = 0;
void wise_debug_io_init(uint8_t *pinArray, uint8_t pinNum)
{
    int i;

    if (pinArray && pinNum) {
        WISE_GPIO_CFG_T pinCfg = {0, MODE_GPIO, GPIO_DIR_OUTPUT, GPIO_INT_DISABLE, GPIO_INT_TYPE_NONE};

        debugPins   = pinArray;
        debugPinNum = pinNum;

        for (i = 0; i < debugPinNum; i++) {
            pinCfg.pin_idx = debugPins[i];
            wise_gpio_cfg(&pinCfg);
            wise_gpio_write(debugPins[i], GPIO_LOW);
        }
    }
}

void wise_debug_io_high(uint8_t index)
{
    if ((debugPinNum) && (index < debugPinNum)) {
        wise_gpio_write(debugPins[index], GPIO_HIGH);
    }
}

void wise_debug_io_low(uint8_t index)
{
    if ((debugPinNum) && (index < debugPinNum)) {
        wise_gpio_write(debugPins[index], GPIO_LOW);
    }
}

void wise_debug_io_toggle(uint8_t index)
{
    if ((debugPinNum) && (index < debugPinNum)) {
        wise_gpio_toggle(debugPins[index]);
    }
}

#endif /* MIDDLEWARE_WISE_SYSTEM*/
