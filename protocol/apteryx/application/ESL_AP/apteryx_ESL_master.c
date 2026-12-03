#include "apteryx_ESL_master.h"


#include "apteryx.h"

static void appConfigNetworkParam();
static void apEventHandler(uint8_t module, uint32_t event, uint32_t param);
static void apMacEventHandler(uint32_t event);
static void apNwkEventHandler(uint32_t event, uint32_t param);
static void apAutoIdleCheck();

/* Auto idle (system_config autoIdle): the DL queue has been empty since
 * autoIdleSince; a level asked for by anyone else (CLI, PC tool) restarts the
 * wait, so after "idle 0" the AP waits the full time again. */
static uint32_t autoIdleSince = 0;
static uint8_t autoIdleSeenLevel = 0;


void appConfigNetworkParam()
{
    aptx_nwk_set_channel(system_config_get_channel());
    aptx_mac_set_csma_mode(system_config_get_csma());
    platform_rf_set_txpwr(system_config_get_txpwr());
}


int32_t aptx_ap_init()
{
    uint8_t apMode = 0;

    if(APTX_NO_ERR != platform_storage_init())
    {
        PLATFORM_PRINTF("AP storage failed\n");
        return APTX_ERR;
    }
    
    if(APTX_NO_ERR != platform_rf_init())
    {
        PLATFORM_PRINTF("AP RF failed\n");
        return APTX_ERR;
    }

    aptx_ap_show_info();

    system_config_init();

    apMode = system_config_get_ap_mode();

    aptx_event_init();
    aptx_device_table_init();

    #if 0
    if(apMode == AP_RUNNING_MODE_APTERYX)
    {
        aptx_nwk_init(esl_process_command, NULL);
    }
    else
    {
        APTX_DEBUG("Start transceiver mode\n");
        aptx_nwk_init_transceiver_mode(esl_process_command, NULL);
        
        //aptx_mac_init_transciver(&macTranscIntf);
    }
    #else
    aptx_nwk_init(esl_process_command, NULL);
    #endif
#ifdef APTX_AP_MODE_RCP
    esl_ap_rcp_init();
#endif

    esl_ds_ap_init();
    
    appConfigNetworkParam();
    
    return APTX_NO_ERR;
}

void aptx_ap_start()
{
    aptx_event_register_handler(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_BCN_TIME, apEventHandler);
    aptx_event_register_handler(APTX_EVT_MODULE_NWK, APTX_EVT_NWK_NEW_DEVICE | APTX_EVT_NWK_DEVICE_LOST | APTX_EVT_NWK_DL_IDLE |
                                APTX_EVT_NWK_IDLE_MODE_CHANGED, apEventHandler);

    autoIdleSince = platform_get_tu();

    platform_pm_enable(0);
    aptx_nwk_start();
}

static void apEventHandler(uint8_t module, uint32_t event, uint32_t param)
{
    switch(module)
    {
        case APTX_EVT_MODULE_MAC:
            apMacEventHandler(event);
        break;

        case APTX_EVT_MODULE_NWK:
            apNwkEventHandler(event, param);
        break;
    }
}

static void apMacEventHandler(uint32_t event)
{
    if(event & APTX_EVT_MAC_BCN_TIME)
    {
        apAutoIdleCheck();
    }
}

static void apNwkEventHandler(uint32_t event, uint32_t param)
{
    /* param = ED address. Both reports reach the PC tool only while one is registered (6.6). */
    if(event & APTX_EVT_NWK_NEW_DEVICE)
    {
        #define DEV_INFO_LEN        4
        uint8_t devInfo[DEV_INFO_LEN];

        PUT_BE_32(&devInfo[0], param);
        esl_ap_report_new_device(param, devInfo, DEV_INFO_LEN);
    }

    if(event & APTX_EVT_NWK_DEVICE_LOST)
    {
        esl_ap_job_abort(param);
        esl_ap_report_lost_device(param);
    }

    if(event & APTX_EVT_NWK_DL_IDLE)
    {
        autoIdleSince = platform_get_tu();     /* a downlink just finished, also one that came and went between beacons */
        esl_ap_job_dl_idle(param);
    }

    if(event & APTX_EVT_NWK_IDLE_MODE_CHANGED)     /* the requested idle level is now in the beacons */
    {
        uint8_t active = (uint8_t)nwk_master_get_idle_level();

        PLATFORM_PRINTF("Idle level %u active\n", active);
        esl_ap_report_idle_level(ESL_IDLE_LEVEL_NOTICE_SEQ, ESL_IDLE_LEVEL_RESULT_OK);
    }
}

static void apAutoIdleCheck()
{
    uint8_t cfg = system_config_get_auto_idle();
    uint8_t level = AP_AUTO_IDLE_LEVEL(cfg);
    uint8_t minutes = AP_AUTO_IDLE_MINUTES(cfg);
    uint8_t requested = (uint8_t)nwk_master_get_requested_idle_level();
    uint32_t now = platform_get_tu();

    if((aptx_mac_dl_get_device_num() != 0) || (requested != autoIdleSeenLevel))
    {
        autoIdleSince = now;
        autoIdleSeenLevel = requested;
        return;
    }

    if((level == 0) || (minutes == 0) || (requested == level))
        return;

    if(platform_time_diff(autoIdleSince, now) >= PLATFORM_MS_TO_TU((uint32_t)minutes * AP_AUTO_IDLE_UNIT_SEC * 1000))
    {
        nwk_master_set_idle_level((E_NWK_IDLE_LEVEL_T)level);
        autoIdleSeenLevel = level;
        autoIdleSince = now;
    }
}

void aptx_ap_show_info()
{
    printf("\n\n");
    printf("*************************************************\n");
    printf("Apteryx AP V%d.%02d @%s %s\n", FW_VERSION_MAJOR, FW_VERSION_MINOR, __DATE__, __TIME__);
    printf("DEV addr: %08X\n", platform_get_device_addr());
    printf("*************************************************\n");
}

