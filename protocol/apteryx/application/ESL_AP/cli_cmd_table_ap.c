#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cli.h"
#include "apteryx.h"

extern void command_help(struct command_format *format);
extern int hex_str_to_num(signed char *str, unsigned long *num);

/* 1. AP configuration */
static void command_info(struct command_format *format);
static void command_reboot(struct command_format *format);
static void command_channel(struct command_format *format);
static void command_txpwr(struct command_format *format);
static void command_csma(struct command_format *format);
static void command_autoidle(struct command_format *format);
static void command_save(struct command_format *format);
static void command_bcninfo(struct command_format *format);

/* 2. Apteryx network commands towards the EDs */
static void command_idle(struct command_format *format);
static void command_list(struct command_format *format);
static void command_deviceinfo(struct command_format *format);
static void command_edreboot(struct command_format *format);
static void command_dltest(struct command_format *format);

/* 3. RF performance tests (shared with the ED CLI) */
extern void command_perTest(struct command_format *format);
extern void command_testTransaction(struct command_format *format);
extern void command_rfRecv(struct command_format *format);
extern void command_rfSend(struct command_format *format);

uint8_t cmdTmpBuf[256];

struct {
    int8_t *command;
    void (*commandProc)(struct command_format *format);
} commandTable[] = {
    {(int8_t *)"help", command_help},

    /* Entries with a NULL handler are group headers for "help". */
    {(int8_t *)"AP configuration", NULL},
    {(int8_t *)"info", command_info},
    {(int8_t *)"reset", command_reboot},
    {(int8_t *)"channel", command_channel},
    {(int8_t *)"txpwr", command_txpwr},
    {(int8_t *)"csma", command_csma},
    {(int8_t *)"autoidle", command_autoidle},
    {(int8_t *)"save", command_save},
    {(int8_t *)"bcninfo", command_bcninfo},

    {(int8_t *)"Apteryx network commands towards the EDs", NULL},
    {(int8_t *)"idle", command_idle},
    {(int8_t *)"list", command_list},
    {(int8_t *)"deviceinfo", command_deviceinfo},
    {(int8_t *)"edreboot", command_edreboot},
    {(int8_t *)"dltest", command_dltest},

    {(int8_t *)"RF performance tests", NULL},
    {(int8_t *)"per", command_perTest},
    {(int8_t *)"trans", command_testTransaction},
    {(int8_t *)"recv", command_rfRecv},
    {(int8_t *)"send", command_rfSend},

    {NULL, NULL}, //end of table
};

static void command_info(struct command_format *format)
{
    aptx_ap_show_info();
    system_config_debug_info();
}

static void command_reboot(struct command_format *format)
{
    platform_soft_reset();
}

static void command_channel(struct command_format *format)
{
    uint32_t freq = 0;
    int ch;

    if (format->paramNum != 1) {
        goto help;
    } else {
        if (1 != sscanf(format->params[0], "%d", &ch)) {
            goto help;
        }

        if (APTX_NO_ERR != system_config_set_channel(ch)) {
            PLATFORM_PRINTF("Invalid channel\n");
            return;
        }
    }

    ch = system_config_get_channel();
    if (APTX_NO_ERR == platform_rf_get_frequence(ch, &freq)) {
        PLATFORM_PRINTF("Channel %d freq %lu Hz\n", ch, freq);
    } else {
        PLATFORM_PRINTF("BUG!! Invalid channel setting\n");
    }

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   channel [0-40]\n");
}

/* "autoidle <level> <min>": the AP config byte autoIdle (system_config.h);
 * takes effect now, "save" keeps it over a reset. */
static void command_autoidle(struct command_format *format)
{
    int level = 0;
    int minutes = 0;
    uint8_t cfg;

    if (format->paramNum == 2) {
        if ((1 != sscanf(format->params[0], "%d", &level)) || (1 != sscanf(format->params[1], "%d", &minutes))) {
            goto help;
        }

        if ((level < 0) || (level > E_NWK_IDLE_LEVEL_MAX) || (minutes < 0) || (minutes > 15)) {
            goto help;
        }

        system_config_set_auto_idle(AP_AUTO_IDLE_CFG(level, minutes));
    } else if (format->paramNum != 0) {
        goto help;
    }

    cfg = system_config_get_auto_idle();
    level = AP_AUTO_IDLE_LEVEL(cfg);
    minutes = AP_AUTO_IDLE_MINUTES(cfg);
    if (level && minutes) {
        PLATFORM_PRINTF("Auto idle: level %d after %d min of empty DL queue (cfg %02x)\n", level, minutes, cfg);
    } else {
        PLATFORM_PRINTF("Auto idle: off (cfg %02x)\n", cfg);
    }

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   autoidle [level_dec min_dec]    enter idle level 1-3 after the DL queue stays empty min x 60 s\n");
    PLATFORM_PRINTF("       min 1-15; level 0 or min 0 turns it off; \"save\" keeps it over a reset\n");
}

static void command_save(struct command_format *format)
{
    system_config_save();
}

static void command_txpwr(struct command_format *format)
{
    int deci = 0;

    if (format->paramNum != 1) {
        goto help;
    } else {
        if (1 != sscanf(format->params[0], "%d", &deci)) {
            goto help;
        }

        system_config_set_txpwr(deci);
        platform_rf_set_txpwr(deci);
    }

    deci = platform_rf_get_txpwr();
    PLATFORM_PRINTF("TxPwr %d.%1d dBm\n", deci / 10, abs(deci) % 10);

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   txpwr [decidbm_dec]\n");
}

static void command_csma(struct command_format *format)
{
}

/* "list update <sec>": periodic DEVICE_REPORT broadcast (every ED answers with
 * ESL_EDRPT_INFO, which refreshes the table), one scheduler slot. */
static int8_t listUpdateSchId = PLATFORM_INVALID_INDEX;
static uint32_t listUpdatePeriodSec = 0;

static void listUpdateProc(void *pData)
{
    (void)pData;
    esl_atoe_query_device_info(MAC_BCST_ADDR);
}

static void listUpdateStop(void)
{
    if (listUpdateSchId != PLATFORM_INVALID_INDEX) {
        platform_schlr_remove(listUpdateSchId);
        listUpdateSchId = PLATFORM_INVALID_INDEX;
    }
    listUpdatePeriodSec = 0;
}

static void command_list(struct command_format *format)
{
    if (format->paramNum == 0) {
        aptx_dev_table_debug_list();
        if (listUpdatePeriodSec)
            PLATFORM_PRINTF("  Auto update: every %lu s (\"list update 0\" to stop)\n", (unsigned long)listUpdatePeriodSec);
    } else if ((format->paramNum >= 1) && (0 == strcmp(format->params[0], "update"))) {
        if (format->paramNum == 1) {
            esl_atoe_query_device_info(MAC_BCST_ADDR);
        } else if (format->paramNum == 2) {
            char *end = NULL;
            unsigned long sec = strtoul((char *)format->params[1], &end, 10);

            if ((end == (char *)format->params[1]) || (*end != '\0')) {
                goto help;
            }

            listUpdateStop();
            if (sec == 0) {
                PLATFORM_PRINTF("auto update stopped\n");
            } else {
                listUpdateSchId = platform_schlr_add_periodical(PLATFORM_MS_TO_TU(sec * 1000), listUpdateProc, NULL);
                if (listUpdateSchId == PLATFORM_INVALID_INDEX) {
                    PLATFORM_PRINTF("no scheduler slot for auto update\n");
                    return;
                }
                listUpdatePeriodSec = sec;
                esl_atoe_query_device_info(MAC_BCST_ADDR);  /* first query now, then every <sec> */
                PLATFORM_PRINTF("auto update every %lu s (\"list update 0\" to stop)\n", sec);
            }
        } else {
            goto help;
        }
    } else {
        goto help;
    }

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   list                 joined EDs: NID, address, status, RX latency, DL queue, last seen\n");
    PLATFORM_PRINTF("   list update          ask every ED to reply alive once, then run \"list\" again\n");
    PLATFORM_PRINTF("   list update <sec>    repeat the query every <sec> seconds; 0 stops it\n");
}

/* "deviceinfo <addr>": ESL_REQ_DEVICE_REPORT to one ED, or to all with
 * ffffffff / all; each ED answers ESL_EDRPT_INFO in its UL slot and the AP
 * prints one "ED info" line per reply. */
static void command_deviceinfo(struct command_format *format)
{
    uint32_t devAddr = 0;

    if (format->paramNum != 1) {
        goto help;
    }

    if (0 == strcmp(format->params[0], "all")) {
        devAddr = MAC_BCST_ADDR;
    } else if (0 != hex_str_to_num(format->params[0], &devAddr)) {
        goto help;
    }

    if (devAddr == MAC_BCST_ADDR) {
        if (nwk_master_get_device_num() == 0) {
            PLATFORM_PRINTF("No EDs\n");
            return;
        }
    } else if (0 > aptx_dev_table_search_by_addr(devAddr)) {
        PLATFORM_PRINTF("Device %08x not found\n", devAddr);
        return;
    }

    esl_atoe_query_device_info(devAddr);
    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   deviceinfo [devAddr_hex]    ask an ED for its info (address, fw, product, battery, rssi, parent)\n");
    PLATFORM_PRINTF("       devAddr_hex: ED address; ffffffff or \"all\" broadcasts to every ED\n");
}

/* "edreboot <addr>": ESL_REQ_ED_REBOOT to one ED. The ED replies
 * ESL_EDRPT_REBOOTED ("ED <addr>: rebooting" here) and resets 2 s later. */
static void command_edreboot(struct command_format *format)
{
    uint32_t devAddr = 0;

    if (format->paramNum != 1) {
        goto help;
    }

    if (0 != hex_str_to_num(format->params[0], &devAddr)) {
        goto help;
    }

    if ((devAddr == MAC_BCST_ADDR) || (0 > aptx_dev_table_search_by_addr(devAddr))) {
        PLATFORM_PRINTF("Device %08x not found\n", devAddr);
        return;
    }

    esl_atoe_reboot(devAddr);
    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   edreboot [devAddr_hex]    ask one ED to reset (it replies first, then resets after 2 s)\n");
}

static void command_idle(struct command_format *format)
{
    int idle = 0;

    if (format->paramNum != 1) {
        goto help;
    } else {
        if (1 != sscanf(format->params[0], "%d", &idle)) {
            goto help;
        }

        if ((idle >= 0) && (idle <= E_NWK_IDLE_LEVEL_MAX)) {
            nwk_master_set_idle_level(idle);
        } else {
            APTX_INFO("Invalid idle mode\n");
            return;
        }
    }

    APTX_INFO("Change idle mode: %d->%d\n", nwk_master_get_idle_level(), idle);

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   idle [level_dec]\n");
}

static void command_bcninfo(struct command_format *format)
{
    if (format->paramNum == 1) {
        if (0 == strcmp((char *)format->params[0], "on")) {
            aptx_mac_master_set_bcn_log(1);
        } else if (0 == strcmp((char *)format->params[0], "off")) {
            aptx_mac_master_set_bcn_log(0);
        } else {
            goto help;
        }
    } else if (format->paramNum != 0) {
        goto help;
    }

    PLATFORM_PRINTF("Beacon log %s\n", aptx_mac_master_get_bcn_log() ? "on" : "off");

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   bcninfo [on|off]    show (default) or hide the per-beacon line \"b:<n>\" / \"B:<n> *\"\n");
}

#define TEST_SEND_LENGTH (30 * 1024)
#define MAX_STREAM_NUM 20
#define MAX_TEST_COUNT 3000
typedef struct {
    uint32_t addr;
    uint32_t dataResidue;
    uint8_t pattern;
} ST_APP_STREAM_CTRL_T;

ST_APP_STREAM_CTRL_T streamCtrl[MAX_STREAM_NUM] = {0};

int dsStreamFeeder(uint32_t addr, uint8_t *buffer, uint8_t maxLen,
                   uint8_t *filledLen)
{
    uint8_t wLen = 0;
    int i;
    int index = -1;

    //if(startTestTime == 0)
    //    startTestTime = aptx_get_tick();

    for (i = 0; i < MAX_STREAM_NUM; i++) {
        if (streamCtrl[i].addr == addr) {
            index = i;
            break;
        }
    }

    if (index == -1) {
        return -1;
    }

    //totalDataLen += maxLen;

    if (!buffer) {
        memset(&streamCtrl[index], 0, sizeof(ST_APP_STREAM_CTRL_T));
        return 0;
    }

    wLen = streamCtrl[index].dataResidue > maxLen
               ? maxLen
               : streamCtrl[index].dataResidue;
    if (wLen) {
        memset(buffer, streamCtrl[index].pattern, wLen);
        streamCtrl[index].pattern++;
    }

    *filledLen                     = wLen;
    streamCtrl[index].dataResidue -= wLen;

    if (streamCtrl[index].dataResidue == 0) {
        PLATFORM_PRINTF("stream finished\n");
        return 0;
    }

    return 1;
}

void dlStreamTest(uint32_t devAddr)
{
    uint32_t devCount  = nwk_master_get_device_num();
    uint32_t targetDev = 0;

    if (devCount) {
        int i;
        uint8_t found = 0;

        for (i = 0; i < devCount; i++) {
            if (devAddr == aptx_dev_table_get_device_addr(i)) {
                found = 1;
                break;
            }
        }

        if (!found) {
            return;
        }

        /* One control block per destination, one stream per ED at a time: a
         * second dltest to the same ED while its stream runs is refused (it
         * would queue a second network stream on the same control block);
         * otherwise take a free entry (addr 0, cleared when a stream ends). */
        for (i = 0; i < MAX_STREAM_NUM; i++) {
            if (streamCtrl[i].addr == devAddr) {
                PLATFORM_PRINTF("stream to %08lx still running (%lu bytes left)\n",
                                (unsigned long)devAddr, (unsigned long)streamCtrl[i].dataResidue);
                return;
            }
        }
        for (i = 0; i < MAX_STREAM_NUM; i++) {
            if (streamCtrl[i].addr == 0) {
                targetDev = i;
                found = 2;
                break;
            }
        }
        if (found != 2) {
            PLATFORM_PRINTF("no free stream control block (%d in use)\n", MAX_STREAM_NUM);
            return;
        }

        streamCtrl[targetDev].addr = devAddr;
        streamCtrl[targetDev].dataResidue =
            TEST_SEND_LENGTH + (1000 * (rand() % 10)) + rand() % 1000;
        streamCtrl[targetDev].pattern = 1;

        PLATFORM_PRINTF("start downlink stream test to %08lx size=%lu\n",
                    (unsigned long)devAddr, (unsigned long)streamCtrl[targetDev].dataResidue);
        aptx_nwk_init_data_transfer(streamCtrl[targetDev].addr,
                                    streamCtrl[targetDev].dataResidue, dsStreamFeeder);
    }
}

static void command_dltest(struct command_format *format)
{
    int mode          = 0;
    uint32_t devAddr  = 0;
    int testCount     = 0;
    uint32_t devCount = nwk_master_get_device_num();
    int i;

    if ((format->paramNum < 1) || (format->paramNum > 2)) {
        goto help;
    }

    if (1 != sscanf(format->params[0], "%d", &mode)) {
        goto help;
    }

    if (devCount == 0) {
        PLATFORM_PRINTF("No EDs\n");
        return;
    }

    if (mode == 0) {
        if (format->paramNum != 2) {
            goto help;
        }

        if (0 != hex_str_to_num(format->params[1], &devAddr)) {
            goto help;
        }

        if (devAddr == 0xffffffff) {
            for (i = 0; i < devCount; i++) {
                esl_atoe_test_dl(aptx_dev_table_get_device_addr(i));
            }
        } else if (0 <= aptx_dev_table_search_by_addr(devAddr)) {
            esl_atoe_test_dl(devAddr);
        } else {
            PLATFORM_PRINTF("Device %08x not found\n", devAddr);
            return;
        }
    } else if (mode == 1) {
        if (0 != hex_str_to_num(format->params[1], &devAddr)) {
            goto help;
        }

        dlStreamTest(devAddr);
    } else {
        goto help;
    }

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   dltest [mode_dec] [devAddr_hex]\n");
    PLATFORM_PRINTF("       mode_dec: 0 for single packet, 1 for mass stream\n");
    PLATFORM_PRINTF(
        "       devAddr_hex: device address of target, 0xffffffff for all");
}
