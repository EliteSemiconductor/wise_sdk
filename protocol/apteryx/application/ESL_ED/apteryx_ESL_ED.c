#include "apteryx.h"
#include "apteryx_ESL_ED.h"
#include "platform_intf/platform_intf_console.h"
#include "esl_ed_image_store.h"
#include "application/ESLCommands/ESL_Command_ED.h"

/* Build number: generated before every build into build_info/aptx_ed_build_number.h by
 * app/Apteryx_ESL/aptx_ed_er8130/tools/build_number.bat (Eclipse pre-build step, CMake target).
 * Builds that do not generate it (EFR32 ED, a missing script) use 0. */
#if defined(__has_include)
#if __has_include("aptx_ed_build_number.h")
#include "aptx_ed_build_number.h"
#endif
#endif
#ifndef APTX_ED_BUILD_NUMBER
#define APTX_ED_BUILD_NUMBER    0
#endif
/* wise_fifo.h: not used */

#define ED_STREAM_BUFFER_LENGTH     4096
uint8_t edStreamBuffer[ED_STREAM_BUFFER_LENGTH];

typedef struct
{
    int32_t transID;
    uint16_t totalSeg;
    uint16_t lastSegIdx;
    uint32_t bufferIdx;
} ST_ED_STREAM_RECEIVER_T;
ST_ED_STREAM_RECEIVER_T streamReceiver = {0};

static int app_nwk_pkt_recv(uint32_t srcAddr, uint8_t* data, int len, ST_NWK_META_T* nwkMeta);
static int app_nwk_seg_recv(uint32_t srcAddr, ST_NWK_SEG_T* pSeg);
static void app_ed_event_handler(uint8_t module, uint32_t event, uint32_t param);

/* First join after a reboot: send ESL_EDRPT_INFO once on our own, so the server
 * (and the PC tool) learn the new firmware version, panel and storage without
 * asking. Delay = fixed part + random jitter, so EDs that come up together do
 * not all report in the same uplink slot. Re-joins after a lost connection and
 * re-syncs (image commit) do not report again. */
#define ED_BOOT_REPORT_DELAY_MS     1000
#define ED_BOOT_REPORT_JITTER_MS    8000    /* one round */
static uint8_t bootReportDone = 0;

static void edBootReportProc(void* pData)
{
    (void)pData;
    PLATFORM_PRINTF("Boot report: ESL_EDRPT_INFO\n");
    esl_cmd_ed_report_device_info();
}


void aptx_ed_show_info()
{
    unsigned long prodId = (unsigned long)APTX_ED_PROD_ID;
    unsigned long devAddr = (unsigned long)platform_get_device_addr();

    printf("\n");
    printf("\n");
    printf("========================================\n");
    printf("ESMT Apteryx ED V%d.%02d build %u\n", APTX_ED_VER_MAJOR, APTX_ED_VER_MINOR, (unsigned)APTX_ED_BUILD_NUMBER);
    printf("Built@ %s %s\n", __DATE__, __TIME__);
    printf("PROD=%08lx DEV_ADDR=%08lx\n", prodId, devAddr);
    printf("========================================\n");
    fflush(stdout);
}


int32_t aptx_ed_init()
{
    platform_init();
    
    if(APTX_NO_ERR != platform_storage_init())
    {
        PLATFORM_PRINTF("ED storage failed\n");
        return APTX_ERR;
    }

    esl_img_store_init_default();           /* image slots in the ESFU partition; prints the slot count */

    if(APTX_NO_ERR != platform_rf_init())
    {
        PLATFORM_PRINTF("ED RF failed\n");
        return APTX_ERR;
    }

    memset(&streamReceiver, 0, sizeof(streamReceiver));
    streamReceiver.transID = -1;

    system_config_init();

    /* Apply the stored TX power now that both the config and the radio are up
     * (the CLI txpwr command only changes it for the running session). */
    platform_rf_set_txpwr(system_config_get_txpwr());

    platform_srand(platform_get_device_addr() + platform_get_clk_counter());

    /* Stay awake for the CLI until aptx_ed_start() releases this lock. */
    platform_pm_sleep_lock();

    aptx_ed_show_info();

    return APTX_NO_ERR;
}

int32_t aptx_ed_start(uint8_t debugMode)
{
    aptx_event_init();

    aptx_nwk_init(app_nwk_pkt_recv, app_nwk_seg_recv);
    esl_cmd_ed_init();

    aptx_nwk_set_channel(system_config_get_channel());

    aptx_event_register_handler(APTX_EVT_MODULE_NWK, APTX_EVT_NWK_CONNECTED | APTX_EVT_NWK_LOST_CONN, app_ed_event_handler);
    aptx_event_register_handler(APTX_EVT_MODULE_APP_ED, APTX_EVT_APP_ED_IMG_RECV, app_ed_event_handler);

    platform_pm_enable(1);

    aptx_nwk_start();

    if(!debugMode)
    {
        /* Normal ED: no console input, and the MAC's own sleep locks are the
         * only thing keeping the node awake from now on. */
        platform_console_set_rx(0);
        platform_pm_sleep_unlock();
    }

    return APTX_NO_ERR;
}

static int app_nwk_pkt_recv(uint32_t srcAddr, uint8_t* data, int len, ST_NWK_META_T* nwkMeta)
{
    esl_process_command(srcAddr, data, len);
    
    return APTX_NO_ERR;
}

static int app_nwk_seg_recv(uint32_t srcAddr, ST_NWK_SEG_T* pSeg)
{
    PLATFORM_PRINTF("seg %d/%d len=%d\n", pSeg->segIndex, pSeg->totalSeg, pSeg->len);
    return APTX_NO_ERR;
}

static void app_ed_event_handler(uint8_t module, uint32_t event, uint32_t param)
{
    (void)param;

    if((module == APTX_EVT_MODULE_NWK) && (event & APTX_EVT_NWK_CONNECTED) && !bootReportDone)
    {
        uint32_t delayMs = ED_BOOT_REPORT_DELAY_MS + (platform_rand() % ED_BOOT_REPORT_JITTER_MS);

        bootReportDone = 1;
        if(PLATFORM_INVALID_INDEX == platform_schlr_add_single(PLATFORM_MS_TO_TU(delayMs), edBootReportProc, NULL))
            edBootReportProc(NULL);                 /* no scheduler slot: report now */
    }
}

uint32_t aptx_ed_get_fw_version()
{
    uint16_t build = APTX_ED_BUILD_NUMBER;
    uint32_t ver = (APTX_ED_VER_MAJOR << 24) | ((APTX_ED_VER_MINOR) << 16) | (build & 0xffff);
    
    return ver;
}

uint32_t aptx_ed_get_product_id()
{
    return APTX_ED_PROD_ID;
}


