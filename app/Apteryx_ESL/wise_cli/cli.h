/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

#ifndef __CLI_H
#define __CLI_H

#include <stdint.h>
#include <stdio.h>

#include "platform_intf/platform_intf_os.h"

#define MAX_CMD_LENGTH 80
#define MAX_PARAMS 6
#define BACH_CONSOLE_PROMPT "ESMT> "

#define CLI_PRINTF PLATFORM_PRINTF
#define CLI_PUTCHAR(c) PLATFORM_PRINTF("%c", c)

#define INVALID_PARAM_MESSAGE "Invalid parameters\nUsage:\n"

struct command_format {
    int8_t *cmd;
    int8_t *params[MAX_PARAMS];
    int8_t paramNum;
};

typedef void (*CLI_CH_HANDLER)(int8_t inpudC);
extern CLI_CH_HANDLER extChHandler;
/* Runs on every console byte before the CLI; return 1 to consume the byte
 * (e.g. a binary packet layer sharing the UART). */
typedef int8_t (*CLI_INPUT_FILTER)(uint8_t inputC);
void cli_set_input_filter(CLI_INPUT_FILTER filter);
/* Asked on an unknown command; non-zero = answer with one line instead of the
 * whole help (e.g. while a PC tool is registered, the bytes of a broken packet
 * reach the CLI as a junk command, and the help would flood the shared UART). */
typedef uint8_t (*CLI_BRIEF_INVALID_CHECK)(void);
void cli_set_brief_invalid_check(CLI_BRIEF_INVALID_CHECK check);
void cli_init();
void cli_proc();
uint8_t cli_is_started();
int cli_check_boot_mode(uint8_t checkSec);
void cli_suspend();
void cli_resume();
void cli_close();

void cli_output(uint8_t *data, uint16_t len);
void cli_set_ext_handler(CLI_CH_HANDLER extHandler);

int hex_str_to_num(signed char *str, unsigned long *num);
void command_help(struct command_format *format);

#endif /* __CLI_H */
