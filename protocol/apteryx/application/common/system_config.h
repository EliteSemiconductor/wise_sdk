#ifndef __SYSTEM_CONFIG_H 
#define __SYSTEM_CONFIG_H

#include <stdint.h>
#include "apteryx.h"

#define APTX_CONFIG_ID              0x41434647UL    /* 'ACFG' */

//version number should be increased while structuer member is modified.
#define CONFIG_DATA_VERSION         1

#define CONFIG_DATA_LEN             512

#ifdef APTERYX_MODE_MASTER

#define AP_RUNNING_MODE_APTERYX         0
#define AP_RUNNING_MODE_TRANSCEIVER     1

/* autoIdle: once the DL queue has stayed empty for <minutes> x 60 s the AP
 * requests idle level <level> (spec 4.9). minutes 0 or level 0 = off. */
#define AP_AUTO_IDLE_LEVEL(cfg)         (((cfg) >> 4) & 0x0F)
#define AP_AUTO_IDLE_MINUTES(cfg)       ((cfg) & 0x0F)
#define AP_AUTO_IDLE_CFG(level, min)    ((uint8_t)((((level) & 0x0F) << 4) | ((min) & 0x0F)))
#define AP_AUTO_IDLE_UNIT_SEC           60

typedef struct
{
    uint32_t id;                    //0 
    uint32_t version;               //4
    uint8_t channel;                //8
    uint8_t csmaMode;               //9     0: disable, 1: enable
    int16_t txpwr;                  //10    deci-dBm
    uint8_t apMode;                 //12
    uint8_t autoIdle;               //13    AP_AUTO_IDLE_*: idle level (high nibble) after minutes (low nibble) of empty DL queue
    uint8_t reserved[496];
    uint16_t crc;                   //510   
} ST_SYSTEM_CONFIG_T;

#elif defined APTERYX_MODE_SLAVE

typedef struct
{
    uint32_t id;                    //0 
    uint32_t version;               //4
    uint8_t channel;                //8
    uint8_t csmaMode;               //9     0: disable, 1: enable
    int16_t txpwr;                  //10    deci-dBm
    uint8_t reserved[498];
    uint16_t crc;                   //510  
} ST_SYSTEM_CONFIG_T;

#endif

int32_t system_config_init();
int32_t system_config_save();

int32_t system_config_set_channel(uint8_t channel);
uint8_t system_config_get_channel();

int32_t system_config_set_csma(uint8_t csmaMode);
uint8_t system_config_get_csma();

int32_t system_config_set_txpwr(int16_t deciDBM);
int16_t system_config_get_txpwr();

void system_config_debug_info();

#ifdef APTERYX_MODE_MASTER

int32_t system_config_set_ap_mode(uint8_t mode);
int8_t system_config_get_ap_mode();

int32_t system_config_set_auto_idle(uint8_t cfg);
uint8_t system_config_get_auto_idle();

#elif defined APTERYX_MODE_SLAVE
#endif

#endif

