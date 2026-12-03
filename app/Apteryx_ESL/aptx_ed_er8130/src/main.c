/*
 ============================================================================
 Name        : main.c
 Author      : 
 Version     :
 Copyright   : Your copyright notice
 Description : ESL_ED
 ============================================================================
 */

#include <stdio.h>
#include <stdint.h>

#include "wise.h"
#include "cli.h"
#include "wise_file_system.h"

#include "platform_intf.h"
#include "platform_intf_rf.h"
#include "platform_intf_storage.h"
#include "platform_intf_console.h"
#include "application/ESL_ED/apteryx_ESL_ED.h"
#include "application/ESL_ED/esl_ed_image_store.h"
extern int32_t epd_show_stored_image(uint8_t index);   /* cli_cmd_epd.c */

#define VERSION_MAJOR 0
#define VERSION_MINOR 01

/* APTX_ED_BOOT_AUTOSTART (build configuration define, 0 when absent): start
 * the normal ED network at power-on unless a key arrives on the console
 * within APTX_ED_BOOT_CHECK_SEC seconds. Every board's build configuration
 * sets it to 1. */
#ifndef APTX_ED_BOOT_AUTOSTART
#define APTX_ED_BOOT_AUTOSTART 0
#endif
#ifndef APTX_ED_BOOT_CHECK_SEC
#define APTX_ED_BOOT_CHECK_SEC 3
#endif

void print_info()
{
    debug_print("\n");
    debug_print("\n");
    debug_print("========================================\n");
    debug_print("ESMT ESL ED V%d.%02d\n", VERSION_MAJOR, VERSION_MINOR);
    debug_print("Built@ %s %s\n", __DATE__, __TIME__);
    debug_print("========================================\n");
}

//uint8_t debugPinArray[] = {2, 3, 4, 5, 6, 7, 8, 9};

#if APTX_ED_BOOT_AUTOSTART
/* Countdown with the CLI task suspended so the deciding key is not consumed
 * by it; wise_main_proc() keeps running so the prompt is actually sent.
 * Returns 1 when a key arrived (config mode), 0 when the time ran out. */
static int checkEDConfigMode(uint8_t checkSec)
{
    int countDown     = checkSec;
    uint32_t prevTime = platform_get_tu();
    int configMode    = 0;

    cli_suspend();
    debug_print("Press any key for config mode in %d s", countDown);

    while ((countDown > 0) && (!configMode)) {
        uint8_t inputC;

        if (PLATFORM_MS_TO_TU(1000) <= platform_time_diff(prevTime, platform_get_tu())) {
            prevTime = platform_get_tu();
            countDown--;
            debug_print(".");
        }

        if (APTX_NO_ERR == platform_console_read_char(&inputC)) {
            configMode = 1;
        }

        wise_main_proc();
    }
    debug_print("\n");

    if (configMode) {
        cli_resume();
    }

    return configMode;
}
#endif

int main(void)
{
    wise_init();
    print_info();

    wise_fs_init();

    cli_init();

    /* aptx_ed_init() holds a sleep lock so the CLI stays usable; the ED
     * network is off until "net_start [mode]". Mode 0 releases that lock,
     * turns the UART receiver off and lets the node sleep between MAC windows;
     * mode 1 keeps the CLI and never sleeps. */
    aptx_ed_init();
#if defined(APTX_ED_EPD_CLI) && APTX_ED_EPD_CLI
    esl_img_store_set_display_cb(epd_show_stored_image);    /* stored images go to the panel via cli_cmd_epd.c */
#endif

#if APTX_ED_BOOT_AUTOSTART
    /* Product-style boot: a key within the countdown
     * keeps the node in config mode (CLI up, network off); otherwise the
     * normal ED starts right away, exactly like "net_start 0". */
    if (checkEDConfigMode(APTX_ED_BOOT_CHECK_SEC)) {
        debug_print("Config mode: network off, use net_start [mode]\n");
    } else {
        debug_print("Starting ED network (normal mode), CLI off\n");
        aptx_ed_start(0);
        cli_suspend();
    }
#endif

    //wise_debug_io_init(debugPinArray, sizeof(debugPinArray));

    while (1) {
        wise_main_proc();
    }

    return 0;
}
