#ifndef __APTERYX_MAC_MASTER_H
#define __APTERYX_MAC_MASTER_H

#include <stdint.h>
#include "apteryx.h"

// API
//int aptx_mac_master_setup_interface(ST_MAC_INTF* intf);
int aptx_mac_master_init();
int aptx_mac_master_activate(uint8_t on);
int aptx_mac_master_process_rx(ST_FRAME_META_T* meta, uint8_t* pFrame);
int aptx_mac_master_process_tx(uint8_t* pFrame, uint8_t frameLen);
int aptx_mac_master_is_ack_allowed(uint32_t timeStampUs, uint8_t* pFrame);
int aptx_mac_master_rx_dup(uint32_t srcAddr, uint32_t seq);

int aptx_mac_master_register_stream(uint32_t addr, uint16_t totalSegNum, MAC_FILL_DATA_CALLBACK fillData, void* pData);

int aptx_mac_master_set_roundskip(uint8_t roundskip);
uint8_t aptx_mac_master_get_roundskip();
uint8_t aptx_mac_master_get_requested_roundskip();

// Per-beacon log line ("b:<n>", "B:<n> *" for a key beacon); on by default.
void aptx_mac_master_set_bcn_log(uint8_t on);
uint8_t aptx_mac_master_get_bcn_log();

#endif

