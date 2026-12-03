#ifndef __APTERYX_NETWORK_H 
#define __APTERYX_NETWORK_H

#include "apteryx.h"

#define NWK_PKT_MAX_LEN                 218
#define NWK_PKT_HEADER_LEN              8
#define NWK_PKT_MAX_PAYLOAD_LEN         (NWK_PKT_MAX_LEN - NWK_PKT_HEADER_LEN)

#define NWK_PKT_TYPE_OFFSET             0
#define NWK_PKT_OFFSET_PAYLOAD          8

#define NWK_PKT_TYPE_NULL               0x00
#define NWK_PKT_TYPE_JOIN_REQ           0x01
#define NWK_PKT_TYPE_JOIN_RESP          0x02
#define NWK_PKT_TYPE_SINGLE_DATA        0x03
#define NWK_PKT_TYPE_SEGMENT_DATA       0x04
#define NWK_PKT_TYPE_PING               0x05
#define NWK_PKT_TYPE_PING_RESP          0x06

// NWK packet header = 8 bytes
//  |---------|---------|---------|---------|---------|---------|---------|---------|
//  | Cmd     |                   depends on Cmd                                    |
//

#define NWK_PKT_OFFSET_TYPE             0

// NWK packet header - NWK_PKT_TYPE_JOIN_REQ
//  |---------|---------|---------|---------|---------|---------|---------|---------|
//  | Cmd 0x01|req no   |        reserved                                           |
//
#define NWK_JOIN_REQ_OFFSET_NO          1


// NWK packet header - NWK_PKT_TYPE_JOIN_RESP
//  |---------|---------|---------|---------|---------|---------|---------|---------|
//  | Cmd 0x02|req no   |accept   |NWK ID             |   reserved                  |
//
#define NWK_JOIN_RESP_OFFSET_NO         1
#define NWK_JOIN_RESP_OFFSET_RESULT     2
#define NWK_JOIN_RESP_OFFSET_NID        3

#define NWK_JOIN_RESP_ACCEPT            1
#define NWK_JOIN_RESP_REJECT            0


// NWK packet header - NWK_PKT_TYPE_SINGLE_DATA
//  |---------|---------|---------|---------|---------|---------|---------|---------|
//  | Cmd 0x03|len      |               reserved                                    |
//
#define NWK_SINGLE_DATA_OFFSET_LEN      1


// NWK packet header - NWK_PKT_TYPE_SEGMENT_DATA
//  |---------|---------|---------|---------|---------|---------|---------|---------|
//  | Cmd 0x04|trans_id |total_seg          |cur_seg            |      reserved     |
//
// 1. Data length can be calculated from MAC frame len
// 2. MUST NOT add padding in payload
// 3. Each segment should contain maximum length of data except to the last segment
#define NWK_SEG_DATA_OFFSET_TRANS_ID            1
#define NWK_SEG_DATA_OFFSET_TOTAL_NUM           2
#define NWK_SEG_DATA_OFFSET_CUR_SEG             4


typedef struct
{
    uint32_t timestamp;
    uint32_t frequency;
    int8_t rssi;
    uint8_t channel;
    uint8_t rxLatency;          /* RX latency field of the frame (spec 4.4.1); set by the AP */
} ST_NWK_META_T;

typedef struct
{
    uint16_t transID;
    uint16_t totalSeg;
    uint16_t segIndex;
    uint8_t* data;
    uint8_t len;
} ST_NWK_SEG_T;

typedef int (*NWK_FILL_DATA_CALLBACK)(uint32_t addr, uint8_t* buffer, uint8_t maxLen, uint8_t* filledLen);
typedef int (*NWK_PACKET_RECV_CALLBACK)(uint32_t srcAddr, uint8_t* data, int len, ST_NWK_META_T* nwkMeta);
//typedef int (*NWK_SEG_RECV_CALLBACK)(uint32_t srcAddr, uint16_t transID, uint16_t totalSeg, uint16_t curSeg, uint8_t* data, uint8_t len);
typedef int (*NWK_SEG_RECV_CALLBACK)(uint32_t srcAddr, ST_NWK_SEG_T *pSeg);

// MAC -> NWK delivery of a received DATA frame payload (called by the MAC rx path)
int aptx_nwk_process_rx(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);

int aptx_nwk_init(NWK_PACKET_RECV_CALLBACK recvCB, NWK_SEG_RECV_CALLBACK segRecvCB);
int aptx_nwk_init_transceiver_mode(NWK_PACKET_RECV_CALLBACK recvCB, NWK_SEG_RECV_CALLBACK segRecvCB); //start network with simple transceiver mode.

int aptx_nwk_set_channel(uint8_t ch);
int aptx_nwk_start();
int aptx_nwk_stop();

//for sending one-packet data
int aptx_nwk_send_data(uint32_t addr, uint8_t* pData, uint8_t len); 

//for sending multi-fragment data
int aptx_nwk_init_data_transfer(uint32_t addr, uint32_t totalLen, NWK_FILL_DATA_CALLBACK fillData);

#endif

