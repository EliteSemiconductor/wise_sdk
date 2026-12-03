/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 * Line-oriented CLI shared by the Apteryx apps. Platform access goes through
 * platform_intf_os (task, time) and platform_intf_console (serial I/O), so
 * the same file builds on every Apteryx port.
 */

#include <stdio.h>
#include <string.h>

#include "cli.h"
#include "platform_intf/platform_intf_os.h"
#include "platform_intf/platform_intf_console.h"

//#define UART_INPUT_POLLING

int8_t cliTaskId            = PLATFORM_INVALID_INDEX;
uint8_t showPrompt          = 1;
uint8_t consoleStarted      = 0;
int32_t cmdLen              = 0;
CLI_CH_HANDLER extChHandler = NULL;
static CLI_INPUT_FILTER inputFilter = NULL;
static CLI_BRIEF_INVALID_CHECK briefInvalidCheck = NULL;
#ifndef DISABLE_INTERNAL_CLI
int8_t userCommand[MAX_CMD_LENGTH + 1];
#endif

struct {
    int32_t dataLen;
    int8_t cmdBuffer[MAX_CMD_LENGTH + 1];
} stHciCmd;

#ifndef DISABLE_INTERNAL_CLI
static void cliHandleInput(int8_t c);
static void cliHandleCommand(int8_t *inputString);
#endif

void cliParseCmd(int8_t *string, struct command_format *format);

#ifndef DISABLE_INTERNAL_CLI
/* Per-application command table, terminated by {NULL, NULL}. An entry whose
 * commandProc is NULL is a group header: "help" prints it as a heading and the
 * dispatcher never matches it. */
extern struct {
    int8_t *command;
    void (*commandProc)(struct command_format *format);
} commandTable[];

int hex_str_to_num(signed char *str, unsigned long *num)
{
    signed char *ptr = str;
    unsigned long n  = 0;

    if (*ptr == '\0') {
        return -1;
    }

    while (*ptr) {
        switch (*ptr) {
        case '0':
        case '1':
        case '2':
        case '3':
        case '4':
        case '5':
        case '6':
        case '7':
        case '8':
        case '9':
            n = n * 16 + (*ptr) - '0';
            break;

        case 'A':
        case 'B':
        case 'C':
        case 'D':
        case 'E':
        case 'F':
            n = n * 16 + (*ptr) - 'A' + 10;
            break;

        case 'a':
        case 'b':
        case 'c':
        case 'd':
        case 'e':
        case 'f':
            n = n * 16 + (*ptr) - 'a' + 10;
            break;

        default:
            return -1;
            break;
        }

        ptr++;
    }

    *num = n;
    return 0;
}

void command_help(struct command_format *format __attribute__((unused)))
{
    int i = 0;

    CLI_PRINTF("Commands:\n");
    for (i = 0;; i++) {
        if (commandTable[i].command == NULL) {
            break;
        }

        if (commandTable[i].commandProc == NULL) {
            CLI_PRINTF("  %s:\n", commandTable[i].command);    /* group header */
        } else {
            CLI_PRINTF("    %s\n", commandTable[i].command);
        }
    }
}

void cliParseCmd(int8_t *string, struct command_format *format)
{
    char *pch;

    pch = strtok((char *)string, " ");
    if (pch != NULL) {
        format->cmd = (int8_t *)pch;
    }

    format->paramNum = 0;
    while (pch != NULL) {
        pch = strtok(NULL, " ");
        if (pch != NULL) {
            format->params[format->paramNum] = (int8_t *)pch;
            format->paramNum++;
            if (format->paramNum >= MAX_PARAMS) {
                break;
            }
        }
    }
}

void cliHandleCommand(int8_t *inputString)
{
    int8_t *ptr   = inputString;
    int32_t index = 0;
    struct command_format format;

    memset(&format, 0, sizeof(format));

    if (inputString[0] == ' ') //skip the spaces
    {
        while (*ptr == ' ') {
            ptr++;
        }
    }

    cliParseCmd(ptr, &format);
    if (format.cmd != NULL) {
        while (1) {
            if ((commandTable[index].commandProc != NULL) &&
                (0 == strcmp((char *)commandTable[index].command,
                             (char *)format.cmd))) {
                (commandTable[index].commandProc)(&format);
                break;
            }

            index++;
            if (commandTable[index].command == NULL) {
                if (briefInvalidCheck && briefInvalidCheck()) {
                    CLI_PRINTF("Invalid command (type help for the list)\n");
                } else {
                    CLI_PRINTF("Invalid command\n");
                    command_help(NULL);
                }
                break;
            }
        }
    }
}

void cliHandleInput(int8_t c)
{
    static int32_t linePos = 0;

    switch (c) {
    case 0x08: //backspace
        if (linePos > 0) {
            linePos--;
            cmdLen--;
        } else {
            return;
        }

        CLI_PUTCHAR(c);
        CLI_PUTCHAR(' ');
        CLI_PUTCHAR(0x08);

        break;

    case 0x1b: //ESC and other function keys
        break;

    case 0x0d: //enter
        CLI_PUTCHAR(c);
        linePos = 0;

        if (cmdLen > 0) {
            userCommand[cmdLen] = 0;
            cliHandleCommand(userCommand);
            CLI_PRINTF("\n");
        }

        cmdLen         = 0;
        showPrompt     = 1;
        consoleStarted = 1;
        break;

    default:
        CLI_PUTCHAR(c);
        linePos++;

        if (cmdLen <= MAX_CMD_LENGTH) {
            userCommand[cmdLen] = c;
            cmdLen++;
        }
        break;
    }

    if (showPrompt) {
        CLI_PRINTF("\n%s", BACH_CONSOLE_PROMPT);

        showPrompt = 0;
    }
}
#endif

uint8_t cli_is_started()
{
    return consoleStarted;
}

/* Bytes taken per pass: a PC tool frame is up to ~210 bytes and one byte per
 * main-loop pass made the frame rate depend on the loop period. A pass with a
 * blocking radio TX takes several ms, in which 460800 baud brings in more than
 * 256 bytes, so the ER8130 AP's 1024-byte RX buffer filled up during DL slots
 * with a 256-byte limit. The limit only keeps a pass from looping forever. */
#define CLI_MAX_BYTES_PER_PASS  1024

void cli_proc()
{
    uint8_t inputC;
    int budget = CLI_MAX_BYTES_PER_PASS;

    while ((budget-- > 0) && (APTX_NO_ERR == platform_console_read_char(&inputC))) {
        if (inputFilter && inputFilter(inputC)) {
            continue;   /* taken by the packet layer */
        }

        if (extChHandler) {
            (extChHandler)(inputC);
        }
#ifndef DISABLE_INTERNAL_CLI
        else {
            cliHandleInput((int8_t)inputC);
        }
#endif
    }
}

void cli_init()
{
    platform_console_init();

    cliTaskId = platform_task_create(cli_proc, NULL, "cli",
                                     E_PLATFORM_TASK_PRI_NORMAL);

    if (cliTaskId != PLATFORM_INVALID_INDEX) {
        platform_task_set_active(cliTaskId);
    }
}

void cli_suspend()
{
    platform_task_set_idle(cliTaskId);
}

void cli_resume()
{
    platform_task_set_active(cliTaskId);
}

void cli_close()
{
    if (cliTaskId != PLATFORM_INVALID_INDEX) {
        platform_task_set_idle(cliTaskId);
        platform_task_remove(cliTaskId);
        cliTaskId = PLATFORM_INVALID_INDEX;
    }
}

int cli_check_boot_mode(uint8_t checkSec)
{
    int toCount       = checkSec;
    uint32_t prevTime = 0;
    uint32_t now      = 0;
    int mode          = 0;

    CLI_PRINTF("Press enter to console in %d seconds", toCount);

    prevTime = platform_get_tu();
    while (toCount) {
        uint8_t inputC;

        now = platform_get_tu();
        if (PLATFORM_MS_TO_TU(1000) <= platform_time_diff(prevTime, now)) {
            CLI_PRINTF(".");
            prevTime = now;
            toCount--;
        }

        if (APTX_NO_ERR == platform_console_read_char(&inputC)) {
            if (inputFilter && inputFilter(inputC)) {
                continue;   /* packet bytes are not a key press */
            }
            mode = 1;
            goto finish;
        }
    }

finish:
    CLI_PRINTF("\n");
    return mode;
}

void cli_set_input_filter(CLI_INPUT_FILTER filter)
{
    inputFilter = filter;
}

void cli_set_brief_invalid_check(CLI_BRIEF_INVALID_CHECK check)
{
    briefInvalidCheck = check;
}

void cli_set_ext_handler(CLI_CH_HANDLER extHandler)
{
    extChHandler = extHandler;
}

void cli_output(uint8_t *data, uint16_t len)
{
    platform_console_write(data, len);
}
