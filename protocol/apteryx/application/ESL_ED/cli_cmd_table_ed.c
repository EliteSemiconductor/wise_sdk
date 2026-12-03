#include <stdio.h>
#include <stdlib.h>

#include "cli.h"
#include "apteryx.h"
//#include "platform_intf_rf.h"

extern void command_help(struct command_format* format);

static void command_info(struct command_format* format);
static void command_start(struct command_format* format);
static void command_reboot(struct command_format* format);
static void command_channel(struct command_format* format);
static void command_save(struct command_format* format);
static void command_txpwr(struct command_format* format);
static void command_csma(struct command_format* format);
static void command_addr(struct command_format* format);
extern void command_rfRecv(struct command_format* format);
extern void command_rfSend(struct command_format* format);
extern void command_testTx(struct command_format* format);
static void command_testSleep(struct command_format* format);
static void command_r32(struct command_format* format);
static void command_w32(struct command_format* format);

extern void command_testTransaction(struct command_format *format);
extern void command_perTest(struct command_format *format);
#if defined(APTX_ED_EPD_CLI) && APTX_ED_EPD_CLI
/* EPD middleware test, provided by the application. The application config
 * header (apteryx_app_config.h) sets APTX_ED_EPD_CLI from the board header:
 * 1 when EPD_PANEL names a panel, 0 or undefined otherwise. */
extern void command_epd(struct command_format *format);
extern void command_img(struct command_format *format);
#endif

uint8_t cmdTmpBuf[256];

struct
{
    int8_t* command;
    void (*commandProc)(struct command_format* format);
} commandTable[] =
{
    //basic command set
    {(int8_t*)"help",                           command_help},

    //ESL command set
    {(int8_t*)"info",                           command_info},
    {(int8_t*)"net_start",                      command_start},
    {(int8_t*)"reset",                          command_reboot},
    {(int8_t*)"channel",                        command_channel},
    {(int8_t*)"save",                           command_save},
    {(int8_t*)"txpwr",                          command_txpwr},
    {(int8_t*)"csma",                           command_csma},
    
    //critical commands
    {(int8_t*)"addr",                           command_addr},

    //test commands
    {(int8_t*)"recv",                           command_rfRecv},
    {(int8_t*)"send",                           command_rfSend},
    {(int8_t*)"tx",                             command_testTx},
    {(int8_t*)"trans",                          command_testTransaction},
    {(int8_t*)"per",                            command_perTest},
    {(int8_t*)"sleep",                          command_testSleep},
#if defined(APTX_ED_EPD_CLI) && APTX_ED_EPD_CLI
    {(int8_t*)"epd",                            command_epd},
    {(int8_t*)"img",                            command_img},
#endif

    //debug: raw 32-bit register / memory access
    {(int8_t*)"r32",                            command_r32},
    {(int8_t*)"w32",                            command_w32},

    {NULL,                                      NULL}, //end of table
};

static void command_info(struct command_format* format)
{
    //aptx_ap_show_info();
    system_config_debug_info();
}

/* The ED network is off after boot; "net_start [mode]" brings it up once
 * (there is no stop: aptx_nwk has no teardown, use "reset" to get back to the
 * idle CLI).
 *   mode 0 (default): normal ED - the node sleeps between its MAC windows, the
 *                     console receiver is turned off and the CLI stops.
 *   mode 1          : debug ED - no sleep, the CLI keeps working. */
static void command_start(struct command_format* format)
{
    static uint8_t started = 0;
    uint32_t mode = 0;

    if(started)
    {
        PLATFORM_PRINTF("network already started\n");
        return;
    }

    if(format->paramNum >= 1)
    {
        char* end = NULL;

        mode = strtoul((char*)format->params[0], &end, 10);
        if((end == NULL) || (*end != '\0') || (mode > 1))
        {
            PLATFORM_PRINTF("Usage: net_start [mode]   (0 = normal, sleep + no CLI; 1 = debug, no sleep + CLI)\n");
            return;
        }
    }

    if(APTX_NO_ERR == aptx_ed_start((uint8_t)mode))
    {
        started = 1;
        PLATFORM_PRINTF("ED network started, ch=%u, %s mode\n", system_config_get_channel(), mode ? "debug" : "normal");

        if(mode == 0)
        {
            PLATFORM_PRINTF("CLI off, node will sleep between MAC windows; reset to get the CLI back\n");
            cli_suspend();
        }
    }
    else
        PLATFORM_PRINTF("ED network start failed\n");
}

static void command_reboot(struct command_format* format)
{
    platform_soft_reset();
}

static void command_channel(struct command_format* format)
{
    uint32_t freq = 0;
    int ch;
    
    if(format->paramNum != 1)
    {
        goto help;
    }
    else 
    {
        if(0 == strcmp(format->params[0], "list"))
        {
            PLATFORM_PRINTF("channel frequency:\n");
            
            ch = 0;
            while((APTX_NO_ERR == platform_rf_get_frequence(ch, &freq)))
            {
                PLATFORM_PRINTF("   ch %02d %luHz\n", ch, freq);
                ch++;
            }
        }
        else
        {
            if(1 != sscanf(format->params[0], "%d", &ch))
                goto help;
            
            if(APTX_NO_ERR != system_config_set_channel(ch))
            {
                PLATFORM_PRINTF("Invalid channel\n");
                return;
            }

            ch = system_config_get_channel();
            if(APTX_NO_ERR == platform_rf_get_frequence(ch, &freq))
            {
                PLATFORM_PRINTF("Channel %d freq %lu Hz\n", ch, freq);
            }
            else
                PLATFORM_PRINTF("BUG!! Invalid channel setting\n");
        }
    }
    
    return;
    
help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   channel [0-40]\n");
    PLATFORM_PRINTF("   channel list\n");
}

static void command_save(struct command_format* format)
{
    (void)format;
    system_config_save();
}

static void command_txpwr(struct command_format* format)
{
    int deci = 0;
        
    if(format->paramNum != 1)
    {
        goto help;
    }
    else 
    {
        if(1 != sscanf(format->params[0], "%d", &deci))
            goto help;

        system_config_set_txpwr(deci);
        platform_rf_set_txpwr(deci);
    }

    deci = platform_rf_get_txpwr();
    PLATFORM_PRINTF("TxPwr %d.%1d dBm\n", deci/10, abs(deci)%10);

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   txpwr [decidbm_dec]\n");
}

static void command_csma(struct command_format* format)
{
}

static void command_addr(struct command_format* format)
{
    /* Derived from the chip (wise_get_device_addr on ER8130); not settable. */
    (void)format;
    PLATFORM_PRINTF("device addr: %08lX\n", (unsigned long)platform_get_device_addr());
}


static void command_testSleep(struct command_format* format)
{
    uint32_t sleepMs = 0, sleepRound = 0;
    
    if(format->paramNum != 2)
        goto help;

    if(0 != hex_str_to_num(format->params[0], &sleepMs))
    {
        goto help;
    }

    if(0 != hex_str_to_num(format->params[1], &sleepRound))
    {
        goto help;
    }

    /* sleep timer belongs to the platform; nothing to init here. */
    while(sleepRound--)
    {
        platform_enter_sleep(sleepMs * 1000);
        platform_debug_io_toggle(0);
    }

    PLATFORM_PRINTF("Sleep test finished\n");
    return;
    
help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   sleep [sleep_interval_ms] [sleep_count]\n");
}

/* Hex argument with or without a 0x prefix; the value must be 4-byte aligned
 * for a 32-bit access. */
static int cliParseAddr(int8_t* str, unsigned long* out)
{
    if((str[0] == '0') && ((str[1] == 'x') || (str[1] == 'X')))
        str += 2;

    if(0 != hex_str_to_num(str, out))
        return -1;

    if(*out & 0x3)
    {
        PLATFORM_PRINTF("address must be 4-byte aligned\n");
        return -1;
    }

    return 0;
}

#define R32_MAX_WORDS   64

/* r32 <addr_hex> [count]: read <count> (default 1, max 64) consecutive 32-bit
 * words. No address check: a read from an unmapped address faults the MCU. */
static void command_r32(struct command_format* format)
{
    unsigned long addr = 0;
    unsigned long count = 1;
    unsigned long i;

    if((format->paramNum < 1) || (format->paramNum > 2))
        goto help;

    if(0 != cliParseAddr(format->params[0], &addr))
        goto help;

    if(format->paramNum == 2)
    {
        count = strtoul((char*)format->params[1], NULL, 10);
        if((count == 0) || (count > R32_MAX_WORDS))
        {
            PLATFORM_PRINTF("count must be 1..%u\n", R32_MAX_WORDS);
            return;
        }
    }

    for(i = 0; i < count; i++)
    {
        volatile uint32_t* p = (volatile uint32_t*)(addr + i * 4);

        if((i % 4) == 0)
            PLATFORM_PRINTF("%s%08lX:", i ? "\n" : "", addr + i * 4);
        PLATFORM_PRINTF(" %08lX", (unsigned long)*p);
    }
    PLATFORM_PRINTF("\n");

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   r32 [addr_hex] [count_dec]    read 32-bit words (count 1..%u, default 1)\n", R32_MAX_WORDS);
}

/* w32 <addr_hex> <value_hex>: write one 32-bit word and read it back. */
static void command_w32(struct command_format* format)
{
    unsigned long addr = 0;
    unsigned long value = 0;
    int8_t* v;
    volatile uint32_t* p;

    if(format->paramNum != 2)
        goto help;

    if(0 != cliParseAddr(format->params[0], &addr))
        goto help;

    v = format->params[1];
    if((v[0] == '0') && ((v[1] == 'x') || (v[1] == 'X')))
        v += 2;
    if(0 != hex_str_to_num(v, &value))
        goto help;

    p = (volatile uint32_t*)addr;
    *p = (uint32_t)value;
    PLATFORM_PRINTF("%08lX: wrote %08lX, read back %08lX\n", addr, value, (unsigned long)*p);

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   w32 [addr_hex] [value_hex]    write one 32-bit word\n");
}
