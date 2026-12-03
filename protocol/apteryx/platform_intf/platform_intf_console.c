/*
 * platform_intf_console implementation for the WISE SDK (ER8130 / subg_soc_9006):
 * the console is the UART selected by WISE_CLI_UART_INTF in the app's
 * component configuration (default UART 0).
 */

#include "wise.h"
#include "wise_uart_api.h"
#include "platform_intf_console.h"
#include "network/common/apteryx_common.h"

#ifndef WISE_CLI_UART_INTF
#define WISE_CLI_UART_INTF      0
#endif

int32_t platform_console_init(void)
{
    /* UART is brought up by wise_init(). */
    return APTX_NO_ERR;
}

int32_t platform_console_read_char(uint8_t* outC)
{
    if((wise_uart_check_data_len(WISE_CLI_UART_INTF) > 0) &&
       (WISE_SUCCESS == wise_uart_read_char(WISE_CLI_UART_INTF, outC)))
    {
        return APTX_NO_ERR;
    }

    return APTX_ERR;
}

int32_t platform_console_write(const uint8_t* buffer, uint32_t len)
{
    if(WISE_SUCCESS != wise_uart_write(WISE_CLI_UART_INTF, (uint8_t*)buffer, (int)len))
        return APTX_ERR;

    return APTX_NO_ERR;
}

int32_t platform_console_write_raw(const uint8_t* buffer, uint32_t len)
{
    /* wise_uart_write() does no text conversion. */
    return platform_console_write(buffer, len);
}

int32_t platform_console_set_rx(uint8_t enable)
{
    uint8_t mode = enable ? (WISE_UART_FLAG_RX | WISE_UART_FLAG_TX) : WISE_UART_FLAG_TX;

    /* Apply now and make the wise_system wake-up restore keep it. */
    wise_uart_enable(WISE_CLI_UART_INTF, mode);
    wise_uart_set_restore_mode(WISE_CLI_UART_INTF, mode);

    return APTX_NO_ERR;
}
