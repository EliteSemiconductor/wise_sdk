#ifndef __APTX_DEVICE_TABLE_H 
#define __APTX_DEVICE_TABLE_H

#include "apteryx.h"


/* 13 bytes of RAM per device; an AP with less RAM sets a smaller count in apteryx_app_config.h */
#ifndef MAX_SLAVE_COUNT
#define MAX_SLAVE_COUNT                 1500
#endif

int32_t aptx_device_table_init();
int32_t aptx_dev_table_search_by_addr(uint32_t addr);
int32_t aptx_dev_table_update(uint32_t addr, uint8_t status, uint8_t rxLatency);
void aptx_dev_table_set_device_status(uint32_t addr, uint8_t status);
uint8_t aptx_dev_table_get_device_status(uint16_t nid);
uint32_t aptx_dev_table_get_device_num();
uint32_t aptx_dev_table_get_device_addr(uint16_t nid);
int32_t aptx_dev_table_get_rx_latency(uint32_t addr, uint8_t* outLatency);
void aptx_dev_table_heard(uint32_t addr);                   /* a DL ACK from the ED: refresh its last-seen time */
uint32_t aptx_dev_table_get_last_seen_tu(uint32_t addr);    /* tu of the last frame from the ED, 0 = never */

/* Duplicate detection for received data frames: returns 1 when seq equals the
 * sequence number of the frame accepted last from addr, otherwise records seq
 * and returns 0. An address not in the table is never a duplicate. */
int32_t aptx_dev_table_rx_seq_check(uint32_t addr, uint32_t seq);


/* One exported entry: NID (2) | address (4) | status (1, E_NWK_SLAVE_DEVICE_*) |
 * RX latency ms (1) | seconds since last frame (2, 0xFFFF = never or >= 65535). */
#define APTX_DEV_TABLE_ENTRY_LEN        10

/* Copy up to maxEntries occupied entries with NID >= startNid into buf, in NID
 * order. Returns the number written; *outNext is the NID to continue from, or
 * 0xFFFF when the table has no occupied entry after the last one written. */
uint8_t aptx_dev_table_export(uint16_t startNid, uint8_t maxEntries, uint8_t* buf, uint16_t* outNext);

void aptx_dev_table_debug_list();

#ifdef APTX_AP_MODE_RCP
/* An RCP AP has no device table (spec 6.13): the API above is answered from a
 * cache of the last APTX_RCP_DUP_CACHE uplink senders and from the DL demand
 * table. recent() returns APTX_ERR for an ED not in the cache. */
int32_t aptx_dev_table_rcp_recent(uint32_t addr, uint8_t* rxLatency, uint32_t* lastSeenTu);
#endif

#endif

