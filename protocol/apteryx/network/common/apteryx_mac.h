#ifndef __APTERYX_MAC_H 
#define __APTERYX_MAC_H

#include <stdint.h>
#include "apteryx_app_config.h"
#include "apteryx_mac_format.h"

#if (!defined APTERYX_MODE_MASTER) && (!defined APTERYX_MODE_SLAVE)
    #error "APTERYX_MODE not defined!!"
#endif

#if (defined APTERYX_MODE_MASTER) && (defined APTERYX_MODE_SLAVE)
    #error "APTERYX_MODE conflict!!"
#endif


typedef enum
{
    E_MAC_CSMA_OFF = 0,
    E_MAC_CSMA_ON = 1,
} E_MAC_CSMA_MODE_T;

typedef struct
{
    uint32_t timestamp;
    uint32_t frequency;
    int8_t rssi;
    uint8_t channel;
    uint8_t frameLen;
    uint8_t rxLatency;
} ST_FRAME_META_T;

typedef struct
{
    int (*init)();
    int (*activate)(uint8_t on);
    int (*rx_frame)(ST_FRAME_META_T* meta, uint8_t* pFrame);
    int (*tx_frame)(uint8_t* pFrame, uint8_t frameLen);
    int (*ack_allowed)(uint32_t timeStampTu, uint8_t* pFrame);
    /* Duplicate check for a received data frame: 1 when (srcAddr, seq) is the
     * frame accepted last from that source (a retransmission whose ACK was
     * lost), otherwise 0 and the pair is recorded. NULL = no check. */
    int (*rx_dup)(uint32_t srcAddr, uint32_t seq);
} ST_MAC_INTF_T;

typedef enum
{
    E_MAC_TRANS_STS_ERROR = -1,
    E_MAC_TRANS_STS_TIMEOUT = -2,
    E_MAC_TRANS_STS_WIATING_ACK = 0,
    E_MAC_TRANS_STS_GROUP_XFERING = 1,
    E_MAC_TRANS_STS_FINISHED = 2,
} E_MAC_TRANS_STS_T;


int aptx_mac_init();
uint32_t aptx_mac_get_my_addr();
int aptx_mac_init_transciver();

void aptx_mac_set_channel(uint8_t ch);
uint8_t aptx_mac_get_channel();
int aptx_mac_activate(uint8_t on);
void aptx_mac_flush_rx(void);    //drop received frames not processed yet (MAC stopped, they are stale)

int aptx_mac_send_data(uint32_t dstAddr, uint8_t* data, uint8_t len);
int aptx_mac_do_transaction(uint8_t* pFrame, uint8_t frameLen, E_MAC_CSMA_MODE_T csmaMode); //finish a transaction in one API call

int aptx_mac_start_transaction(uint8_t* pFrame, uint8_t frameLen, E_MAC_CSMA_MODE_T csmaMode); //start a transaction state machine
E_MAC_TRANS_STS_T aptx_mac_check_transaction_finish(uint8_t* pFrame);
int aptx_mac_abort_transaction(uint8_t* pFrame);

int aptx_mac_group_ack_send_frame(uint8_t* pFrame, uint8_t frameLen, E_MAC_CSMA_MODE_T csmaMode, uint8_t reqAck);
E_MAC_TRANS_STS_T aptx_mac_check_group_ack();

void aptx_mac_fill_frame_header(uint8_t* pFrame, uint8_t type, uint32_t dstAddr);
int aptx_mac_send_frame(uint8_t* pFrame, uint8_t frameLen, E_MAC_CSMA_MODE_T csmaMode);
void aptx_mac_frame_receive(uint32_t timeStamp, uint16_t channel, int8_t rssi, uint32_t freq, uint8_t* pFrame, uint8_t frameLen);

uint8_t aptx_mac_is_key_bcn(uint32_t bcnIndex, uint8_t roundSkip);

void aptx_mac_set_csma_mode(E_MAC_CSMA_MODE_T mode);
E_MAC_CSMA_MODE_T aptx_mac_get_csma_mode();

/* Stream feeder. Called with buffer != NULL to fill segment segIndex (return
 * >= 0 with *segDataLen = 0 for "nothing yet", < 0 on failure). Called with
 * buffer == NULL to end the stream: segIndex = the next segment when it
 * finished, MAC_DL_SEG_IDX_ABORTED when the ED stopped acknowledging,
 * MAC_DL_SEG_IDX_DROPPED when the feeder itself failed. */
#define MAC_DL_SEG_IDX_ABORTED      0xffff
#define MAC_DL_SEG_IDX_DROPPED      0xfffe
typedef int (*MAC_FILL_DATA_CALLBACK)(uint32_t addr, uint16_t segIndex, uint8_t* buffer, uint8_t* segDataLen, void* pData);

#endif

