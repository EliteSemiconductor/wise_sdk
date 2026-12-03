/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

#include "wise_core.h"
#include "wise.h"
#include "loader_shell_cmds.h"
#include "shell_commands.h"
#include "wise_sys_api.h"
#include "wise_tick_api.h"
#include "wise_file_system.h"
#include "wise_kermit.h"

#define LOADER_CMD_BUFFER_LEN 256
#define INVALID_PARAM_MESSAGE "Invalid parameters\nUsage:\n"

uint8_t cmdTmpBuf[LOADER_CMD_BUFFER_LEN];

#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
int FileSystemCommandHandler(int argc, char **argv);
#endif

int KermitCommandhandler(int argc, char **argv);
int ResetCommandHandler(int argc, char **argv);
int DumpCommandHandler(int argc, char **argv);

const struct shellCommand extCmdTable[] = {
    // basic command set
    {"help", "help", _helpCmd},

#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
    // file system cmds for apploader
    {"fs", "fs cmds", FileSystemCommandHandler},
#endif

    //kermit loader
    {"kermit", "start kermit receiver", KermitCommandhandler},

    //
    {"reset", "do chip reset", ResetCommandHandler},

    //
    {"dump", "dump buffer", DumpCommandHandler},
};

void loader_shell_cmd_init()
{
    shlcmd_set_ext_cmd_table(extCmdTable,
                             sizeof(extCmdTable) / sizeof(struct shellCommand));
}

int loader_shell_cmd_check()
{
    uint32_t checkCount = 3;
    uint32_t hitCounter = 0;

    shell_output("Press 'cccc' to enter console...\n");

    while (checkCount--) {
        uint32_t startTick = wise_tick_get_counter();
        uint8_t inputC;

        while (1) {
            uint32_t now = wise_tick_get_counter();

            if ((now - startTick) >= MS_TO_CLK(1000)) {
                shell_output(".");
                break;
            }

            if ((wise_uart_check_data_len(STDIO_UART_PORT) > 0) &&
                (wise_uart_read_char(STDIO_UART_PORT, &inputC) != WISE_FAIL)) {
                wise_uart_write_char(STDIO_UART_PORT, inputC);

                if (inputC == 'c') {
                    hitCounter++;
                    if (hitCounter >= 3) {
                        return E_LOADER_CONSOLE;
                    }
                }
            }
        }
    }

    return E_LOADER_NORMAL_BOOT;
}

#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
//====== FS command implementations =========//
static int _fsFormatCmd(int argc, char **argv)
{
    if (argc == 2) {
        wise_fs_create_default();
        return SHLCMD_HIST | SHLCMD_DONE;
    } else {
        shell_output("input error!\n");
        return SHLCMD_HIST | SHLCMD_DONE;
    }
}

static int _fsInfoCmd(int argc, char **argv)
{
    if (argc == 2) {
        wise_fs_debug_info();
        return SHLCMD_HIST | SHLCMD_DONE;
    } else {
        shell_output("input error!\n");
        return SHLCMD_HIST | SHLCMD_DONE;
    }
}

static int _fsDumpCmd(int argc, char **argv)
{
    uint32_t offset;
    uint32_t size;

    if (argc == 4) {
        offset = strtoul(argv[2], NULL, 16);
        size   = strtoul(argv[3], NULL, 16);

        while (size) {
            uint32_t readLen = size > 256 ? 256 : size;

            wise_flash_read(offset, &cmdTmpBuf[0], readLen);
            dump_buffer(&cmdTmpBuf[0], readLen);

            size   -= readLen;
            offset += readLen;
        }

        return SHLCMD_HIST | SHLCMD_DONE;
    } else {
        shell_output("input error!\n");
        shell_output("usage: fs dump addr(hex) size(hex)\n");
        return SHLCMD_HIST | SHLCMD_DONE;
    }
}


static const struct shellCommand m_fsCmdList[] = {
    {"help", "file system function", _helpCmd},
    {"format", "create default partitions", _fsFormatCmd},
    {"info", "list partition info", _fsInfoCmd},
    {"dump", "dump flash contents", _fsDumpCmd},
};

int FileSystemCommandHandler(int argc, char **argv)
{
    return commonCommandHandler(argc, argv, m_fsCmdList,
                                sizeof(m_fsCmdList) /
                                    sizeof(struct shellCommand));
}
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

int KermitCommandhandler(int argc, char **argv)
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
            shell_output("Invalid flash info\n");
            goto finish;
        }

        if ((param >= 0) && (param < fsInfo.parNum)) {
            if (param == 0) {
                shell_output("AppLoader cannot be updapted\n");
                goto finish;
            }
        } else {
            shell_output("Invalid parition index\n");
            goto finish;
        }

        kermitParam = param;
#else
        shell_output("File system module not enabled, use: kermit flash\n");
        goto finish;
#endif
    } break;

    case E_KERMIT_TARGET_FLASH: {
#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
        /* APP_BOOT_ADDR lies inside this loader when the file system is used */
        shell_output("Not supported with the file system, use: kermit fs [partition]\n");
        goto finish;
#else
        if ((argc >= 3) && (param != APP_BOOT_ADDR)) {
            shell_output("Address 0x%08lx ignored\n", param);
        }
        shell_output("Kermit loading address - 0x%08x\n", APP_BOOT_ADDR);
        kermitParam = APP_BOOT_ADDR;
#endif
    } break;

    default:
        shell_output("RAM target not supported\n");
        goto finish;
        break;
    }

    if (WISE_SUCCESS != wise_kermit_init(target, kermitParam, STDIO_UART_PORT)) {
        shell_output("Failed to start kermit\n");
        goto finish;
    }

#if (MIDDLEWARE_WISE_FLASH_FILESYSTEM == 0)
    wise_kermit_set_flash_limit(_appFlashEnd());
#endif

    shell_output("Start kermit receiver\n");
    if (WISE_SUCCESS != wise_kermit_load(&rxDataLen, &rxDataCrc)) {
        shell_output("Failed to receive the image\n");
        goto finish;
    }

#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
    if (WISE_SUCCESS == wise_fs_par_update_info(param, rxDataLen, rxDataCrc)) {
        shell_output("partition %d update finished\n", param);
    } else {
        shell_output("CRC error\n");
    }
#else
    if (_flashCrc(APP_BOOT_ADDR, rxDataLen) == rxDataCrc) {
        shell_output("flash update finished, %lu bytes\n", rxDataLen);
    } else {
        shell_output("CRC error\n");
    }
#endif

finish:
    return SHLCMD_HIST | SHLCMD_DONE;

help:
    shell_output(INVALID_PARAM_MESSAGE);
#if MIDDLEWARE_WISE_FLASH_FILESYSTEM
    shell_output("  kermit fs [partition]\n");
#else
    shell_output("  kermit flash\n");
#endif
    return SHLCMD_HIST | SHLCMD_DONE;
}

int ResetCommandHandler(int argc, char **argv)
{
    wise_sys_chip_reset();
    //wise_sys_reset();

    shell_output("failed to chip reset\n");
    return SHLCMD_HIST | SHLCMD_DONE;
}

int DumpCommandHandler(int argc, char **argv)
{
    uint32_t addr   = 0;
    uint32_t length = 0;

    if (argc != 3) {
        goto help;
    }

    addr   = strtoul(argv[1], NULL, 16);
    length = strtoul(argv[2], NULL, 16);

    dump_buffer(addr, length);
    return SHLCMD_HIST | SHLCMD_DONE;

help:
    shell_output(INVALID_PARAM_MESSAGE);
    shell_output("  dump [addr_hex] [length_hex]\n");
    return SHLCMD_HIST | SHLCMD_DONE;
}
