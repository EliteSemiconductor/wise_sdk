#ifndef __PLATFORM_INTF_RF_H 
#define __PLATFORM_INTF_RF_H

#include <stdint.h>
#include "apteryx.h"

#define RF_DEFAULT_TX_PWR           20

/* The over-the-air PHR ([0] bit-reversed payload length, [1] payload length)
 * is added by platform_rf_tx_frame() and stripped before the rx callback:
 * pFrame/length in this API are the payload only, PHR excluded. */
#define PLATFORM_RF_PHR_LEN         2
#define PLATFORM_RF_MAX_PAYLOAD_LEN 254                     /* PHR + payload <= 256 (radio max_pkt_length) */

typedef enum
{
    E_RF_TX_MODE_NORMAL = 0,
    E_RF_TX_MODE_CSMA = 1,
    E_RF_TX_MODE_LBT = 2
} E_RF_TX_MODE_T;

typedef struct
{
    E_RF_TX_MODE_T mode;
    uint32_t timeUs;
} ST_RF_TX_CONFIG_T;

#if 0
typedef int32_t (*INTF_RF_INIT)();
typedef void (*INTF_RF_DEINIT)();
typedef int32_t (*INTF_RF_GET_FREQ)(uint8_t channel, uint32_t* freq);
typedef int32_t (*INTF_RF_SET_TXPWR)(int16_t deciDBm);
typedef int16_t (*INTF_RF_GET_TXPWR)();
typedef int16_t (*INTF_RF_GET_LAST_RSSI)();
typedef int32_t (*INTF_RF_START_RX)(uint8_t channel);
typedef int32_t (*INTF_RF_STOP_RX)();
typedef int32_t (*INTF_RF_TX_FRAME)(uint16_t channel, uint8_t* pFrame, uint8_t length, ST_RF_TX_CONFIG_T* mode);

typedef struct
{
    INTF_RF_INIT init;
    INTF_RF_DEINIT deinit;
    INTF_RF_GET_FREQ getFreq;
    INTF_RF_SET_TXPWR setTxPwr;
    INTF_RF_GET_TXPWR getTxPwr;
    INTF_RF_GET_LAST_RSSI getLastRssi;
    INTF_RF_START_RX startRx;
    INTF_RF_STOP_RX stopRx;
    INTF_RF_TX_FRAME txFrame;
} INTF_RF_DRV_T;

void platform_rf_probe(INTF_RF_DRV_T* rfDrv);
#endif

typedef void (*APTX_RX_CALLBACK_T)(uint32_t timeStamp, 
                                    uint16_t channel, 
                                    int8_t rssi, 
                                    uint32_t freq, 
                                    uint8_t* pFrame, 
                                    uint8_t frameLen);

int32_t platform_rf_init();
void platform_rf_deinit();

int32_t platform_rf_get_frequence(uint8_t channel, uint32_t* freq);
int32_t platform_rf_set_txpwr(int16_t deciDBm);
int16_t platform_rf_get_txpwr();
int16_t platform_rf_get_last_rssi();

/* Frames the radio detected but rejected (CRC / length / abort), counted since
 * boot; the PER test reports the difference over a run to tell "never seen"
 * from "seen but corrupt". */
uint32_t platform_rf_get_rx_err_count();

int32_t platform_rf_start_rx(uint8_t channel);
int32_t platform_rf_stop_rx();
int32_t platform_rf_tx_frame(uint16_t channel, 
                                uint8_t* pFrame, 
                                uint8_t length, 
                                ST_RF_TX_CONFIG_T* mode);

void platform_rf_set_rx_callback(APTX_RX_CALLBACK_T callback);

extern void aptx_mac_frame_receive(uint32_t timeStamp, 
                                    uint16_t channel, 
                                    int8_t rssi, 
                                    uint32_t freq, 
                                    uint8_t* pFrame, 
                                    uint8_t frameLen);

#endif

