#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "system_config.h"

#define CFG_CRC16_SEED          0x0000

static ST_SYSTEM_CONFIG_T configData;

static uint8_t checkConfigValid(ST_SYSTEM_CONFIG_T* config);
static void createDefaultConfig(ST_SYSTEM_CONFIG_T* config);

int32_t system_config_init()
{
    memset(&configData, 0, sizeof(ST_SYSTEM_CONFIG_T));
    
    platform_storage_load_config((uint8_t*)&configData, sizeof(ST_SYSTEM_CONFIG_T));
    if(!checkConfigValid(&configData))
    {
        APTX_INFO("No config, create default...\n");
        createDefaultConfig(&configData);
        
        if(APTX_NO_ERR != platform_storage_update_config((uint8_t*)&configData, CONFIG_DATA_LEN))
        {
            //what to do?
            APTX_DEBUG("Fail to updata config\n");
            return APTX_ERR;
        }
    }
    else
    {
        APTX_INFO("config loaded\n");
        system_config_debug_info();
    }

    return APTX_NO_ERR;
}

int32_t system_config_save()
{
    if(configData.id != APTX_CONFIG_ID)
    {
        APTX_DEBUG("BUG!! no config data\n");
        return APTX_ERR;
    }

    configData.crc = platform_calc_crc16((uint8_t*)&configData, CONFIG_DATA_LEN - 2, CFG_CRC16_SEED);

    if(APTX_NO_ERR != platform_storage_update_config((uint8_t*)&configData, CONFIG_DATA_LEN))
    {
        //what to do?
        APTX_DEBUG("Fail to updata config\n");
        return APTX_ERR;
    }

    APTX_INFO("Config updated\n");
    return APTX_NO_ERR;
}



int32_t system_config_set_channel(uint8_t channel)
{
    uint32_t freq = 0;
    
    if(APTX_NO_ERR == platform_rf_get_frequence(channel, &freq))
    {
        //APTX_INFO("Set chanenl %d %lu Hz\n", channel, freq);
        configData.channel = channel;
        return APTX_NO_ERR;
    }
    else
        return APTX_ERR;
}

uint8_t system_config_get_channel()
{
    return configData.channel;
}

int32_t system_config_set_csma(uint8_t csmaMode)
{
    if((csmaMode != 0) && (csmaMode != 1))
    {
        APTX_INFO("Invalid csma mode\n");
        return APTX_ERR;
    }

    configData.csmaMode = csmaMode;
    return APTX_NO_ERR;
}

uint8_t system_config_get_csma()
{
    return configData.csmaMode;
}

int32_t system_config_set_txpwr(int16_t deciDBM)
{
    configData.txpwr = deciDBM;
    return APTX_NO_ERR;
}

int16_t system_config_get_txpwr()
{
    return configData.txpwr;
}

static uint8_t checkConfigValid(ST_SYSTEM_CONFIG_T* config)
{
    uint16_t crc = 0;
    
    if(!config)
        return APTX_FALSE;

    if(config->id != APTX_CONFIG_ID)
    {
        return APTX_FALSE;
    }
    
    crc = platform_calc_crc16((uint8_t*)config, CONFIG_DATA_LEN - 2, CFG_CRC16_SEED);
    if(crc != config->crc)
    {
        APTX_DEBUG("Config cruption %08x %08x\n", crc, config->crc);
        return APTX_FALSE;
    }
    
    return APTX_TRUE;
}

static void createDefaultConfig(ST_SYSTEM_CONFIG_T* config)
{
    if(!config)
        return;

    APTX_DEBUG("default cfg\n");

    memset(config, 0, CONFIG_DATA_LEN);
    
    config->id = APTX_CONFIG_ID;
    config->version = CONFIG_DATA_VERSION;
    
    config->channel = 0; //default channel 0
    config->csmaMode = 0;

#ifdef RF_DEFAULT_TX_PWR
    config->txpwr = RF_DEFAULT_TX_PWR;
#else
    config->txpwr = 0;
#endif

    //update CRC
    config->crc = platform_calc_crc16((uint8_t*)config, CONFIG_DATA_LEN - 2, CFG_CRC16_SEED);
}

void system_config_debug_info()
{
    uint32_t freq = 0;
    uint32_t devAddr = platform_get_device_addr();
    
    PLATFORM_PRINTF("\n");

    PLATFORM_PRINTF("DEV addr: %08X\n", devAddr);
    PLATFORM_PRINTF("config version: %08x\n", configData.version);

    platform_rf_get_frequence(configData.channel, &freq);
    PLATFORM_PRINTF("channel: %d %d.%dMHz\n", configData.channel, freq/1000000, (freq%1000000)/100000);
    PLATFORM_PRINTF("csma: %s\n", configData.csmaMode ? "ON":"OFF");
    PLATFORM_PRINTF("tx power: %d\n", configData.txpwr);

#ifdef APTERYX_MODE_MASTER
    PLATFORM_PRINTF("ap mode: %s\n", configData.apMode == AP_RUNNING_MODE_APTERYX ? "APTERYX" : "TRANSCEIVER");
    if(AP_AUTO_IDLE_LEVEL(configData.autoIdle) && AP_AUTO_IDLE_MINUTES(configData.autoIdle))
        PLATFORM_PRINTF("auto idle: level %u after %u min of empty DL queue\n",
                        AP_AUTO_IDLE_LEVEL(configData.autoIdle), AP_AUTO_IDLE_MINUTES(configData.autoIdle));
    else
        PLATFORM_PRINTF("auto idle: OFF\n");
#endif

    PLATFORM_PRINTF("\n");
}


#ifdef APTERYX_MODE_MASTER

int32_t system_config_set_ap_mode(uint8_t mode)
{
    if((mode != AP_RUNNING_MODE_APTERYX) && (mode != AP_RUNNING_MODE_TRANSCEIVER))
        return APTX_ERR;

    configData.apMode = mode;
    
    return APTX_NO_ERR;
}

int8_t system_config_get_ap_mode()
{
    return configData.apMode;
}

int32_t system_config_set_auto_idle(uint8_t cfg)
{
    if(AP_AUTO_IDLE_LEVEL(cfg) > E_NWK_IDLE_LEVEL_MAX)
        return APTX_ERR;

    configData.autoIdle = cfg;

    return APTX_NO_ERR;
}

uint8_t system_config_get_auto_idle()
{
    return configData.autoIdle;
}


#endif

