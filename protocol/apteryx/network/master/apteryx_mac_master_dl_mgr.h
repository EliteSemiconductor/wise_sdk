#ifndef __APTERYX_MAC_MASTER_DL_MGR_H 
#define __APTERYX_MAC_MASTER_DL_MGR_H

#include <stdint.h>
#include <stdlib.h>

#include "apteryx.h"

int aptx_mac_dl_init();
int aptx_mac_dl_add_req(uint32_t addr, uint8_t *pFrame, uint8_t len);
uint8_t aptx_mac_dl_allocate_slots(uint32_t* slotMap, uint32_t bcnCounter, uint8_t rsMode);   /* next round's plan */
int aptx_mac_dl_get_req_num(uint32_t addr);
int aptx_mac_dl_get_device_num(void);           /* devices with at least one pending request */
int aptx_mac_dl_get_total_req_num(void);        /* pending requests of all devices */
void aptx_mac_dl_set_slot_start(uint32_t addr, uint8_t start);
uint8_t* aptx_mac_dl_peek_req(uint32_t addr, uint8_t* len);
void aptx_mac_dl_finish_one_req(uint32_t addr);
E_MAC_TRANS_STS_T aptx_mac_dl_transfer_one_req(uint32_t addr);
void aptx_mac_dl_abort_transfer(uint32_t addr);

E_MAC_TRANS_STS_T aptx_mac_dl_process_group_req(uint32_t addr);
void aptx_mac_dl_abort_group(uint32_t addr);

int aptx_mac_dl_add_stream(uint32_t addr, uint32_t totalLen, MAC_FILL_DATA_CALLBACK fillData, void* pData);

/* Why a DL slot ended (the "dl" log line, and ESL_DL_END_* of an RCP AP) */
typedef enum
{
    E_MAC_DL_EXIT_COUNT = 0,        /* transaction limit reached */
    E_MAC_DL_EXIT_TIME,             /* the 200 ms budget cannot fit another transaction */
    E_MAC_DL_EXIT_ABORT,            /* a transaction was still waiting for its ACK at the budget end */
    E_MAC_DL_EXIT_TIMEOUT,          /* NACK limit, or the device was declared lost */
    E_MAC_DL_EXIT_EMPTY,            /* nothing queued */
    E_MAC_DL_EXIT_ERROR,
} E_MAC_DL_EXIT_T;

/* Start and end of a planned DL slot (slot index 1..28) */
void aptx_mac_dl_slot_begin(uint8_t slotIndex, uint32_t addr);
void aptx_mac_dl_slot_end(uint8_t slotIndex, uint32_t addr, E_MAC_DL_EXIT_T exitCode);

#ifdef APTX_AP_MODE_RCP
/* RCP AP (spec 6.13): the DL frames come from the PC tool slot by slot. The
 * ESL layer turns these callbacks into ESL_APRPT_DL_FETCH / ESL_APRPT_DL_RESULT. */
typedef struct
{
    uint8_t fetchId;                /* 0 = the slot had no fetch */
    uint32_t addr;
    uint8_t received;
    uint8_t acked;
    uint8_t reason;                 /* ESL_DL_END_* */
    uint8_t final;
    uint8_t left;
    uint32_t unconfirmedSeq;
} ST_MAC_DL_RCP_RESULT_T;

typedef void (*MAC_DL_RCP_FETCH_CB)(uint8_t fetchId, uint32_t bcnCounter, uint8_t slotIndex, uint32_t addr, uint8_t maxFrames);
typedef void (*MAC_DL_RCP_RESULT_CB)(const ST_MAC_DL_RCP_RESULT_T* result);

void aptx_mac_dl_rcp_register(MAC_DL_RCP_FETCH_CB fetchCb, MAC_DL_RCP_RESULT_CB resultCb);
void aptx_mac_dl_rcp_reset(void);      /* tool registered or released: drop its demand, frames and fetches */

/* ESL_REQ_AP_DL_DEMAND entry: APTX_ERR when the table is full for a new ED */
int aptx_mac_dl_rcp_set_demand(uint32_t addr, uint16_t frames, uint8_t rxLatency, uint32_t lastSeenTu);

/* ESL_REQ_AP_DL_DATA, in two steps around aptx_nwk_send_data(), which builds
 * the MAC frame and hands it to aptx_mac_dl_add_req():
 *   begin  checks the frame against its fetch; E_MAC_DL_RCP_DATA_STORE means
 *          "build it now" and *outAddr is the ED;
 *   end    tells whether the frame was stored. */
typedef enum
{
    E_MAC_DL_RCP_DATA_STORE = 0,    /* build and store the frame */
    E_MAC_DL_RCP_DATA_DONE,         /* nothing to build: a repeated index, or a count of 0 */
    E_MAC_DL_RCP_DATA_REFUSED,      /* unknown or expired fetch, index gap or beyond the maximum, pool full */
} E_MAC_DL_RCP_DATA_T;

E_MAC_DL_RCP_DATA_T aptx_mac_dl_rcp_data_begin(uint8_t fetchId, uint8_t index, uint8_t count, uint32_t seq, uint32_t* outAddr);
int aptx_mac_dl_rcp_data_end(void);    /* APTX_NO_ERR when the frame was stored */

/* RX latency and last-seen time of the EDs in the demand table, used through
 * the device table API (apteryx_device_table_rcp.c): heard() refreshes an
 * entry on an uplink, get_ed() returns APTX_ERR for an ED not in the table. */
void aptx_mac_dl_rcp_heard(uint32_t addr, uint8_t rxLatency, uint32_t nowTu);
int aptx_mac_dl_rcp_get_ed(uint32_t addr, uint8_t* rxLatency, uint32_t* lastSeenTu);
void aptx_mac_dl_rcp_debug_list(void);
#endif

#endif
