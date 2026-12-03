#ifndef __PLATFORM_INTF_CONSOLE_H
#define __PLATFORM_INTF_CONSOLE_H

/*
 * Console (CLI serial port) access for the Apteryx apps and wise_cli.
 * Non-blocking byte input, blocking output. Which UART / stream is the
 * console is decided by the platform implementation.
 */

#include <stdint.h>
#include "platform_intf_os.h"
#include "network/common/apteryx_common.h"

int32_t platform_console_init(void);

/* Returns APTX_NO_ERR and one byte in *outC when input is available,
 * APTX_ERR when nothing is pending. Never blocks. */
int32_t platform_console_read_char(uint8_t* outC);

int32_t platform_console_write(const uint8_t* buffer, uint32_t len);

/* Binary output (PC tool ctrl frames): the bytes go out exactly as given, with
 * no text conversion such as LF -> CR LF. Platforms whose console does no
 * conversion may implement it as platform_console_write(). */
int32_t platform_console_write_raw(const uint8_t* buffer, uint32_t len);

/* Turn the console receiver on or off. Off: no input is accepted or buffered
 * (so pending input can never hold the system awake) and the setting survives
 * the platform's sleep/wake cycle; output keeps working. Platforms without a
 * switchable receiver return APTX_NO_ERR and do nothing. */
int32_t platform_console_set_rx(uint8_t enable);

#endif
