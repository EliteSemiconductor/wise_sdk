/*
 * Apteryx ESL access point (AP) on ER8130A / subg_soc_9006.
 *
 * Same flow as the EFR32 AP (silabs/aptx_ap_efr32fg12/main.c): the PC tool's
 * ctrl channel shares the console UART with the CLI, and a key within the
 * countdown keeps the AP in config mode (CLI only, network off).
 */

#include <stdint.h>

#include "wise.h"
#include "wise_file_system.h"
#include "cli.h"

#include "apteryx.h"
#include "platform_intf.h"
#include "platform_intf_console.h"

#define APTX_AP_BOOT_CHECK_SEC 2

#if STDIO_UART_PORT != 0
#error "raiseCtrlUartIrqPriority() assumes the console (ctrl channel) is UART0"
#endif

/* Give the console UART, which carries the PC tool's ctrl packets at 460800
 * baud, a higher interrupt priority than everything else (all are 0 by default).
 *
 * Its 16-byte RX FIFO lasts about 347 us at this baud rate. With every IRQ at
 * the same priority, the UART interrupt waited for the radio and timer ISRs of
 * the DL slots and the FIFO overran, about 1.3 broken ctrl packets per
 * testdldata job. With UART0 at 0 and the others at 1 it preempts them, and 500
 * jobs ran without an overrun. Critical sections (PRIMASK) still hold it off, so
 * they must stay well under 347 us.
 *
 * Only the AP does this: its UART RX is the one that cannot wait. Called after
 * aptx_ap_start() so no later init can set the priorities back. */
static void raiseCtrlUartIrqPriority(void)
{
    int32_t irq;

    for (irq = 0; irq <= ASARADC_IRQn; irq++) {
        NVIC_SetPriority((IRQn_Type)irq, 1);
    }
    NVIC_SetPriority(UART0_IRQn, 0);
}

static void printInfo(void)
{
    debug_print("\n");
    debug_print("========================================\n");
    debug_print("ESMT ESL AP (ER8130)\n");
    debug_print("Built@ %s %s\n", __DATE__, __TIME__);
    debug_print("========================================\n");
}

/* Countdown with the CLI suspended so the deciding key is not consumed by it.
 * Returns 1 when a key arrived (config mode), 0 when the time ran out. */
static uint8_t checkAPConfigMode(uint8_t checkSec)
{
    uint8_t mode      = 0;
    int countDown     = checkSec;
    uint32_t prevTime = platform_get_tu();

    cli_suspend();

    debug_print("Press ENTER to start AP config in %d seconds...\n", countDown);
    while ((countDown > 0) && (mode == 0)) {
        uint8_t inputC;

        if (PLATFORM_MS_TO_TU(1000) <= platform_time_diff(prevTime, platform_get_tu())) {
            countDown--;
            prevTime = platform_get_tu();
            debug_print("%d\n", countDown);
        }

        if (APTX_NO_ERR == platform_console_read_char(&inputC)) {
            if (!aptx_ctrl_input(inputC)) { /* packet bytes from a PC tool are not a key press */
                mode = 1;
            }
        }

        wise_main_proc();
    }

    cli_resume();
    return mode;
}

int main(void)
{
    wise_init();
    printInfo();

    wise_fs_init();
    platform_init();

    cli_init();
    aptx_ctrl_init(); /* PC tool channel shares the console UART */
    cli_set_input_filter(aptx_ctrl_input);
    cli_set_brief_invalid_check(aptx_ctrl_is_registered); /* no full help for stray packet bytes */
    aptx_ap_init();

    if (0 == checkAPConfigMode(APTX_AP_BOOT_CHECK_SEC)) {
        debug_print("Start normal AP mode\n");
        aptx_ap_start();
        raiseCtrlUartIrqPriority();
    }

    while (1) {
        wise_main_proc();
    }

    return 0;
}
