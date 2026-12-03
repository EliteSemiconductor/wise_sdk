#ifndef __APTERYX_MAC_SLAVE_H 
#define __APTERYX_MAC_SLAVE_H

#include <stdint.h>
#include "apteryx.h"

// API
int aptx_mac_slave_init();
int aptx_mac_slave_activate(uint8_t on);
int aptx_mac_slave_process_rx(ST_FRAME_META_T* meta, uint8_t* pFrame);
int aptx_mac_slave_process_tx(uint8_t* pFrame, uint8_t frameLen);
int aptx_mac_slave_rx_dup(uint32_t srcAddr, uint32_t seq);
uint8_t aptx_mac_slave_ul_pending(void);    // UL frames queued or in flight; APTX_EVT_MAC_UL_DONE / UL_DROPPED report each outcome

uint32_t aptx_mac_slave_get_master_addr();
#endif
