/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file demo_nfc_app.c
 * @brief Example application demonstrating WISE_NFC configuration and interrupt callbacks.
 *
 * @ingroup WISE_EXAMPLE_APP_NFC
 *
 * This example application demonstrates:
 * - Initializing the NFC module
 * - Configuring NFC work/lock mode and interrupt index
 * - Registering NFC interrupt callbacks
 * - Writing a tag content buffer into NFC blocks
 * - Providing a simple UART shell prompt (transport only)
 * - Shell command "nfc_cfg_efuse" guarded by three confirmation words
 *
 * The shell prompt is configured as "NFC> " on the selected UART channel.
 */

#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>

#include "wise.h"
#include "util.h"
#include "wise_core.h"
#include "wise_gpio_api.h"
#include "wise_tick_api.h"
#include "wise_uart_api.h"
#include "wise_sys_api.h"
#include "wise_nfc_api.h"
#include "wise_efuse_api.h"

#include "wise_shell_v2/src/shell.h"
#include "demo_app_common.h"

/* Demo banner name (was a -D define; now provided in the demo source). */
#define DEMO_APP_NAME "DEMO NFC"

/**
 * @defgroup WISE_EXAMPLE_APP_NFC NFC Example App
 * @ingroup WISE_EXAMPLE_APP
 * @brief Example application: NFC configuration, data write, and interrupt callback.
 *
 * This demo uses the following Core API modules:
 * - @ref WISE_NFC   for NFC configuration and tag data write
 * - @ref WISE_UART  for shell UART transport
 * - @ref WISE_CORE  for main processing loop
 *
 * It demonstrates configuring the NFC peripheral and receiving events via
 * registered interrupt callbacks.
 * @{
 */

#define DEMO_APP_PROMPT             "NFC> "

static void _demo_NFC_config(void);
static void _nfc_isr_callback(void *context, uint8_t idx);

static int _sleepCmd(int argc, char **argv)
{
	uint8_t sleep_mode = 0;
	uint8_t pwr_mode = PWR_MODE_SLEEP;

    if (argc == 2) {
        uint32_t sleepMs = WISE_TIME_FOREVER;

        sleep_mode = strtoul(argv[1], NULL, 10);

        if (sleep_mode == 0 || sleep_mode > 2) {
            debug_print("sleep mode is bad = %d\n", sleep_mode);
            return 0;
        }

        switch (sleep_mode) {
            case 1:
            	debug_print("SOC entering sleep mode...\n");
                pwr_mode = PWR_MODE_SLEEP;
                wise_nfc_set_wakeup_config(pwr_mode);
                wise_system_sleep(sleepMs);
                debug_print("SOC wakeup from sleep mode\n");
                break;
            case 2:
                SYS_SHUTDOWN_CFT_T shutdownCfg = {
                    .wake_src = SHUTDOWN_WAKE_SRC_NFC,
                };

                debug_print("SOC entering shutdown mode...\n");
                pwr_mode = PWR_MODE_SHUTDOWN;
                wise_nfc_set_wakeup_config(pwr_mode);
                wise_sys_enter_shutdown_mode(shutdownCfg);
                break;
            default:
                break;
        }

    }
    else {
        goto invalid_param;
    }

    return 0;

invalid_param:
    debug_print("input error!\n");
    debug_print("Usage: sleep [mode]\n");
    debug_print("   [mode]  1: SoC sleep mode\n");
    debug_print("           2: SoC shutdown mode\n");
    return 0;
}

/** Register shell command "sleep". */
SHELL_CMD_AUTO(sleep, _sleepCmd, "Enter sleep mode(NFC wakeup)");

/* ========================================================================== */
/* NFC eFuse Configuration Command                                            */
/* ========================================================================== */

/** Confirmation words that must be passed to "nfc_cfg_efuse", in order. */
static const char *const s_nfc_cfg_efuse_keywords[] = {"force", "program", "efuse"};
#define NFC_CFG_EFUSE_KEYWORD_CNT   (sizeof(s_nfc_cfg_efuse_keywords) / sizeof(s_nfc_cfg_efuse_keywords[0]))
/** eFuse base address used for programming and dumping, and the dump length. */
#define NFC_CFG_EFUSE_DUMP_ADDR     0u
#define NFC_CFG_EFUSE_DUMP_LEN      64u

/**
 * @brief Check whether the command carries exactly the three confirmation
 *        words "force program efuse" as three separate arguments.
 *
 * @param[in] argc Argument count from the shell.
 * @param[in] argv Argument vector from the shell.
 * @return true only if argc is 4 and argv[1..3] equal the words in order.
 */
static bool _nfc_cfg_efuse_keyword_matched(int argc, char **argv)
{
    uint32_t i;

    if (argc != (int)(NFC_CFG_EFUSE_KEYWORD_CNT + 1u)) {
        return false;
    }

    for (i = 0; i < NFC_CFG_EFUSE_KEYWORD_CNT; i++) {
        if (strcmp(argv[i + 1u], s_nfc_cfg_efuse_keywords[i]) != 0) {
            return false;
        }
    }

    return true;
}

/**
 * @brief Dump ::NFC_CFG_EFUSE_DUMP_LEN bytes of eFuse starting at
 *        ::NFC_CFG_EFUSE_DUMP_ADDR, 16 bytes per line.
 */
static void _nfc_cfg_efuse_dump(void)
{
    uint8_t     buf[NFC_CFG_EFUSE_DUMP_LEN];
    WISE_STATUS status;
    uint32_t    i;

    status = wise_efuse_read(NFC_CFG_EFUSE_DUMP_ADDR, buf, sizeof(buf));
    if (status != WISE_SUCCESS) {
        debug_print("efuse read fail: addr=0x%02x len=%u status=%ld\n",
                    (unsigned)NFC_CFG_EFUSE_DUMP_ADDR, (unsigned)sizeof(buf), (long)status);
        return;
    }

    debug_print("eFuse dump addr=0x%02x len=%u:\n", (unsigned)NFC_CFG_EFUSE_DUMP_ADDR, (unsigned)sizeof(buf));
    for (i = 0; i < sizeof(buf); i++) {
        if ((i & 0xFu) == 0u) {
            debug_print("%04x:", (unsigned)(NFC_CFG_EFUSE_DUMP_ADDR + i));
        }
        debug_print(" %02x", buf[i]);
        if ((i & 0xFu) == 0xFu) {
            debug_print("\n");
        }
    }
}

/**
 * @brief Program the NFC tag content into eFuse and verify it by reading back.
 *
 * Writes the tag image below starting at ::NFC_CFG_EFUSE_DUMP_ADDR, then
 * reads the same range and compares it with the source data. The data is a
 * Type 2 tag image: UID / lock area, CC, and an NDEF URI record
 * "https://www.esmt.com.tw/".
 *
 * @note eFuse is one-time programmable; bits already set cannot be cleared.
 */
static void _nfc_cfg_efuse_program(void)
{
    uint32_t tag_cnt[] = {
        0xC8743400, 0x801CE3E1, 0x0000009E, 0x007C10E1,
        0x01D11103, 0x6502550D, 0x2E746D73, 0x2E6D6F63,
        0xFE2F7774
    };
    uint8_t     readback[sizeof(tag_cnt)];
    WISE_STATUS status;
    int         cmp;

    debug_print("Programming NFC eFuse: addr=0x%02x len=%u\n",
                (unsigned)NFC_CFG_EFUSE_DUMP_ADDR, (unsigned)sizeof(tag_cnt));

    status = wise_efuse_write(NFC_CFG_EFUSE_DUMP_ADDR, (uint8_t *)tag_cnt, sizeof(tag_cnt));
    if (status != WISE_SUCCESS) {
        debug_print("efuse write fail: status=%ld\n", (long)status);
        return;
    }

    status = wise_efuse_read(NFC_CFG_EFUSE_DUMP_ADDR, readback, sizeof(readback));
    if (status != WISE_SUCCESS) {
        debug_print("efuse read back fail: status=%ld\n", (long)status);
        return;
    }

    cmp = memcmp(readback, tag_cnt, sizeof(tag_cnt));
    if (cmp != 0) {
        debug_print("efuse verify FAIL: read back differs from source data\n");
    } else {
        debug_print("efuse verify OK\n");
    }

    _nfc_cfg_efuse_dump();
}

/**
 * @brief Shell handler for "nfc_cfg_efuse".
 *
 * Programs the NFC tag content into eFuse only when the three arguments are
 * exactly "force program efuse" (see ::_nfc_cfg_efuse_program). Any other
 * input dumps the current eFuse content, then prints the usage and a warning
 * that the write is irreversible, so the user can inspect before committing.
 */
static int _nfcCfgEfuseCmd(int argc, char **argv)
{
    if (!_nfc_cfg_efuse_keyword_matched(argc, argv)) {
        _nfc_cfg_efuse_dump();

        debug_print("\nUsage: nfc_cfg_efuse force program efuse\n");
        debug_print("WARNING!! This command programs data into eFuse. The operation cannot be undone.\n");

        return 0;
    }

    _nfc_cfg_efuse_program();

    return 0;
}

/** Register shell command "nfc_cfg_efuse". */
SHELL_CMD_AUTO(nfc_cfg_efuse, _nfcCfgEfuseCmd, "Program eFuse for NFC access");

/* ========================================================================== */
/* NFC Configuration                                                          */
/* ========================================================================== */

/**
 * @brief Configure NFC module and write initial tag content data.
 *
 * This function performs the following actions:
 * - Initialize NFC module via ::wise_nfc_init
 * - Register interrupt callbacks for NFC interrupt indices 0 and 1
 * - Apply NFC configuration via ::wise_nfc_config
 * - Publish a demo URL using ::wise_nfc_set_uri
 *
 * @note The demo preserves its text record and prepends a URI record in NFC SRAM.
 *       Change the URL passed to ::wise_nfc_set_uri to configure tag content.
 */
static void _demo_NFC_config(void)
{
    WISE_NFC_CFG_T nfc_cfg = {
        .work_mode = 1,
        .lock_mode = 1,
        .int_idx   = NFC_INT_IDX_1,
    };

    uint32_t tag_cnt[] = {
        0xC8743400, 0x801CE3E1, 0x0000009E, 0x001210E1, 0x01D11D03, 0x65025419,
        0x2069486E, 0x49202E2E, 0x206D6120, 0x79687053, 0x7420786E, 0xFE363063,
    };

    wise_nfc_init();
    wise_nfc_config(&nfc_cfg);
    wise_nfc_block_write_data(0, sizeof(tag_cnt) / sizeof(tag_cnt[0]), tag_cnt);
    if (wise_nfc_set_uri("https://www.esmt.com.tw/") != WISE_SUCCESS) {
        printf("NFC URL configuration failed\r\n");
        return;
    }
    wise_nfc_register_int_callback(NFC_INT_IDX_0, _nfc_isr_callback, NULL);
    wise_nfc_register_int_callback(NFC_INT_IDX_1, _nfc_isr_callback, NULL);

    printf("NFC config done\r\n");
}

/**
 * @brief NFC interrupt callback.
 *
 * This callback is invoked when an NFC interrupt event occurs on the
 * registered interrupt index.
 *
 * @param[in] context User context pointer passed during registration.
 * @param[in] idx     NFC interrupt index that triggered the callback.
 */
static void _nfc_isr_callback(void *context, uint8_t idx)
{
    (void)context;
    printf("%s : NFC event triggered! idx = %d\r\n", __func__, idx);
}

/* ========================================================================== */
/* Main                                                                       */
/* ========================================================================== */

/**
 * @brief Main entry of the NFC example application.
 *
 * Initializes demo environment and shell, configures NFC, then enters the
 * main processing loop via ::wise_main_proc().
 */
void main(void)
{
    demo_app_common_init(DEMO_APP_NAME);
    app_shell_init(DEMO_APP_PROMPT);

    _demo_NFC_config();

    while (1) {
        wise_main_proc();
    }
}

/** @} */ /* end of WISE_EXAMPLE_APP_NFC */
