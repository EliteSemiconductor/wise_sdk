/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wise_core.h"
#include "wise.h"
#include "loader_shell_cmds.h"
#include "wise_shell_v2/src/shell.h"
#include "wise_sys_api.h"
#include "wise_tick_api.h"
#include "wise_file_system.h"
#include "wise_kermit.h"

#define LOADER_CMD_BUFFER_LEN 256
#define INVALID_PARAM_MESSAGE "Invalid parameters\nUsage:\n"

/* Print and flush at once: the callers then wait on the UART (console check, kermit). */
#define loader_print(...)                                                                                                                            \
    do {                                                                                                                                             \
        printf(__VA_ARGS__);                                                                                                                         \
        fflush(stdout);                                                                                                                              \
    } while (0)

uint8_t cmdTmpBuf[LOADER_CMD_BUFFER_LEN];

int loader_shell_cmd_check()
{
    uint32_t checkCount = 3;
    uint32_t hitCounter = 0;

    loader_print("Press 'cccc' to enter console...\n");

    while (checkCount--) {
        uint32_t startTick = wise_tick_get_counter();
        uint8_t inputC;

        while (1) {
            uint32_t now = wise_tick_get_counter();

            if ((now - startTick) >= MS_TO_CLK(1000)) {
                loader_print(".");
                break;
            }

            if ((wise_uart_check_data_len(STDIO_UART_PORT) > 0) &&
                (wise_uart_read_char(STDIO_UART_PORT, &inputC) != WISE_FAIL)) {
                wise_uart_write_char(STDIO_UART_PORT, inputC);

                /* Take all four: a 'c' left for the shell would come back inside a
                   redrawn prompt line instead of as plain "cccc". */
                if (inputC == 'c') {
                    hitCounter++;
                    if (hitCounter >= 4) {
                        return E_LOADER_CONSOLE;
                    }
                }
            }
        }
    }

    return E_LOADER_NORMAL_BOOT;
}

//====== help =========//
static int _helpCmd(int argc, char **argv)
{
    size_t cmdCount                    = 0;
    const shell_command_t *const *cmds = shell_get_commands(&cmdCount);

    (void)argc;

    printf("Usage: %s [subcommand]\n", argv[0]);
    for (size_t i = 0; i < cmdCount; i++) {
        if (cmds[i] && cmds[i]->name) {
            printf("   %-12s %s\n", cmds[i]->name, cmds[i]->help ? cmds[i]->help : "");
        }
    }

    return 0;
}

SHELL_CMD_AUTO(help, _helpCmd, "help");

#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
//====== FS command implementations =========//
/* Subcommands get argv[0] = their own name, so "fs dump a b" arrives as dump a b. */
static int _fsFormatCmd(int argc, char **argv)
{
    (void)argv;

    if (argc == 1) {
        wise_fs_create_default();
    } else {
        loader_print("input error!\n");
    }
    return 0;
}

static int _fsInfoCmd(int argc, char **argv)
{
    (void)argv;

    if (argc == 1) {
        wise_fs_debug_info();
    } else {
        loader_print("input error!\n");
    }
    return 0;
}

static int _fsDumpCmd(int argc, char **argv)
{
    uint32_t offset;
    uint32_t size;

    if (argc == 3) {
        offset = strtoul(argv[1], NULL, 16);
        size   = strtoul(argv[2], NULL, 16);

        while (size) {
            uint32_t readLen = size > 256 ? 256 : size;

            wise_flash_read(offset, &cmdTmpBuf[0], readLen);
            dump_buffer(&cmdTmpBuf[0], readLen);

            size   -= readLen;
            offset += readLen;
        }
    } else {
        loader_print("input error!\n");
        loader_print("usage: fs dump addr(hex) size(hex)\n");
    }
    return 0;
}

static const shell_command_t m_fsCmdList[] = {
    SHELL_CMD(format, _fsFormatCmd, "create default partitions"),
    SHELL_CMD(info, _fsInfoCmd, "list partition info"),
    SHELL_CMD(dump, _fsDumpCmd, "dump flash contents"),
};

SHELL_CMD_GROUP_AUTO(fs, m_fsCmdList, "fs cmds");
#endif

#if (MIDDLEWARE_WISE_FLASH_FILESYSTEM == 0)
/* End of the APP area: the last two sectors (file system header, patch area) stay free. */
static uint32_t _appFlashEnd(void)
{
    WISE_FLASH_INFO_T flashInfo = {0};

    wise_flash_get_info(&flashInfo);
    return flashInfo.flashSize - 2 * flashInfo.minEraseSize;
}

/* CRC of what is now in flash, computed like the kermit receiver computes it. */
static uint16_t _flashCrc(uint32_t addr, uint32_t len)
{
    uint16_t crc = 0xFFFF;

    while (len) {
        uint32_t readLen = len > LOADER_CMD_BUFFER_LEN ? LOADER_CMD_BUFFER_LEN : len;

        wise_flash_read(addr, &cmdTmpBuf[0], readLen);
        crc   = crc16_kermit(&cmdTmpBuf[0], readLen, crc);
        addr += readLen;
        len  -= readLen;
    }

    return crc;
}
#endif

//====== kermit loader =========//
static int KermitCommandhandler(int argc, char **argv)
{
    uint32_t rxDataLen   = 0;
    uint16_t rxDataCrc   = 0;
    uint32_t param       = 0;
    uint8_t target       = E_KERMIT_TARGET_FS;
    uint32_t kermitParam = 0;

    if (argc < 2) {
        goto help;
    }

    if (0 == strcmp(argv[1], "fs")) {
        target = E_KERMIT_TARGET_FS;
    } else if (0 == strcmp(argv[1], "flash")) {
        target = E_KERMIT_TARGET_FLASH;
    } else if (0 == strcmp(argv[1], "ram")) {
        target = E_KERMIT_TARGET_RAM;
    } else {
        goto help;
    }

    if (argc >= 3) {
        param = strtoul(argv[2], NULL, 16);
    }

    switch (target) {
    case E_KERMIT_TARGET_FS: {
#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
        WISE_FS_INFO_T fsInfo;

        if (argc < 3) {
            goto help;
        }

        wise_fs_get_fs_info(&fsInfo);
        if ((fsInfo.storageSize == 0) || (fsInfo.eraseSize == 0)) {
            loader_print("Invalid flash info\n");
            goto finish;
        }

        if ((param >= 0) && (param < fsInfo.parNum)) {
            if (param == 0) {
                loader_print("AppLoader cannot be updated\n");
                goto finish;
            }
        } else {
            loader_print("Invalid partition index\n");
            goto finish;
        }

        kermitParam = param;
#else
        loader_print("File system module not enabled, use: kermit flash\n");
        goto finish;
#endif
    } break;

    case E_KERMIT_TARGET_FLASH: {
#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
        /* APP_BOOT_ADDR lies inside this loader when the file system is used */
        loader_print("Not supported with the file system, use: kermit fs [partition]\n");
        goto finish;
#else
        if ((argc >= 3) && (param != APP_BOOT_ADDR)) {
            loader_print("Address 0x%08lx ignored\n", param);
        }
        loader_print("Kermit loading address - 0x%08x\n", APP_BOOT_ADDR);
        kermitParam = APP_BOOT_ADDR;
#endif
    } break;

    default:
        loader_print("RAM target not supported\n");
        goto finish;
        break;
    }

    if (WISE_SUCCESS != wise_kermit_init(target, kermitParam, STDIO_UART_PORT)) {
        loader_print("Failed to start kermit\n");
        goto finish;
    }

#if (MIDDLEWARE_WISE_FLASH_FILESYSTEM == 0)
    wise_kermit_set_flash_limit(_appFlashEnd());
#endif

    loader_print("Start kermit receiver\n");
    if (WISE_SUCCESS != wise_kermit_load(&rxDataLen, &rxDataCrc)) {
        loader_print("Failed to receive the image\n");
        goto finish;
    }

#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
    if (WISE_SUCCESS == wise_fs_par_update_info(param, rxDataLen, rxDataCrc)) {
        loader_print("partition %d update finished\n", param);
    } else {
        loader_print("CRC error\n");
    }
#else
    if (_flashCrc(APP_BOOT_ADDR, rxDataLen) == rxDataCrc) {
        loader_print("flash update finished, %lu bytes\n", rxDataLen);
    } else {
        loader_print("CRC error\n");
    }
#endif

finish:
    return 0;

help:
    loader_print(INVALID_PARAM_MESSAGE);
#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
    loader_print("  kermit fs [partition]\n");
#else
    loader_print("  kermit flash\n");
#endif
    return 0;
}

SHELL_CMD_AUTO(kermit, KermitCommandhandler, "start kermit receiver");

//====== reset =========//
static int ResetCommandHandler(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    wise_sys_chip_reset();
    //wise_sys_reset();

    loader_print("failed to chip reset\n");
    return 0;
}

SHELL_CMD_AUTO(reset, ResetCommandHandler, "do chip reset");

//====== dump =========//
static int DumpCommandHandler(int argc, char **argv)
{
    uint32_t addr   = 0;
    uint32_t length = 0;

    if (argc != 3) {
        goto help;
    }

    addr   = strtoul(argv[1], NULL, 16);
    length = strtoul(argv[2], NULL, 16);

    dump_buffer(addr, length);
    return 0;

help:
    loader_print(INVALID_PARAM_MESSAGE);
    loader_print("  dump [addr_hex] [length_hex]\n");
    return 0;
}

SHELL_CMD_AUTO(dump, DumpCommandHandler, "dump buffer");
