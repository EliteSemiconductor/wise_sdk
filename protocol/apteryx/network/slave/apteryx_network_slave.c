#include <stdint.h>
#include <stdlib.h>

#include "apteryx.h"

#ifdef APTERYX_MODE_SLAVE

#define NWK_RECONNECT_TIME              10000 //ms
#define NWK_CONNECT_TIMEOUT             30000 //ms
#define NWK_CONNECT_RETRY               3

typedef enum
{
    E_NWK_SLAVE_STATE_NONE = 0,
    E_NWK_SLAVE_STATE_CONNECTING,
    E_NWK_SLAVE_STATE_CONNECTED,
} E_NWK_SLAVE_STATE_T; 

typedef struct
{
    uint32_t devAddr;
} ST_HOST_INFO_T;

typedef struct
{
    E_NWK_SLAVE_STATE_T state;

    //connecting
    uint32_t joinReqTime;
    int8_t connectTimeoutSchID;
    uint8_t connectRetry;
    uint8_t joinReqNo;
    
    ST_HOST_INFO_T connectedHost;
    NWK_PACKET_RECV_CALLBACK packetRecvCb;
    NWK_SEG_RECV_CALLBACK segRecvCb;
} ST_NWK_SLAVE_CTRL_T;

static void nwkStartJoinProc(void* pData);
static void nwkConnectTimeoutProc(void* pData);

static ST_NWK_SLAVE_CTRL_T stNwkSlaveCtrl;

int nwk_slave_init(NWK_PACKET_RECV_CALLBACK recvCB, NWK_SEG_RECV_CALLBACK segRecvCB)
{
    memset(&stNwkSlaveCtrl, 0, sizeof(stNwkSlaveCtrl));

    stNwkSlaveCtrl.connectTimeoutSchID = PLATFORM_INVALID_INDEX;
    stNwkSlaveCtrl.state = E_NWK_SLAVE_STATE_NONE;

    stNwkSlaveCtrl.joinReqNo = (uint8_t)rand();

    stNwkSlaveCtrl.packetRecvCb = recvCB;
    stNwkSlaveCtrl.segRecvCb = segRecvCB;

    return APTX_NO_ERR;
}


int32_t nwk_slave_start_join(uint32_t masterAddr)
{
    uint8_t joinReq[NWK_PKT_HEADER_LEN];
    int i;
    static uint8_t pattern = 0;

    APTX_DEBUG("Connecting...\n");
    
    memset(joinReq, 0, sizeof(joinReq));
    
    joinReq[NWK_PKT_OFFSET_TYPE] = NWK_PKT_TYPE_JOIN_REQ;
    joinReq[NWK_JOIN_REQ_OFFSET_NO] = stNwkSlaveCtrl.joinReqNo;

    stNwkSlaveCtrl.joinReqNo++;

    if(APTX_NO_ERR == aptx_mac_send_data(aptx_mac_slave_get_master_addr(), joinReq, NWK_PKT_HEADER_LEN))
    {
        int8_t schID = platform_schlr_add_single(PLATFORM_MS_TO_TU(NWK_CONNECT_TIMEOUT), nwkConnectTimeoutProc, NULL);
        if(schID != PLATFORM_INVALID_INDEX)
            stNwkSlaveCtrl.connectTimeoutSchID = schID;
        else
        {
            APTX_INFO("[NWK] schedule fail\n");
        }
        
        return APTX_NO_ERR;
    }
    
    return APTX_ERR;
}

void nwkStartJoinProc(void* pData)
{
    nwk_slave_start_join(aptx_mac_slave_get_master_addr());
}

static void nwkConnectTimeoutProc(void* pData)
{
    APTX_DEBUG("connect timeout\n");
    
    stNwkSlaveCtrl.connectTimeoutSchID = PLATFORM_INVALID_INDEX;
    stNwkSlaveCtrl.connectRetry++;
    if(stNwkSlaveCtrl.connectRetry <=  NWK_CONNECT_RETRY)
    {
        platform_schlr_add_single(PLATFORM_MS_TO_TU(NWK_RECONNECT_TIME), nwkStartJoinProc, NULL);
    }
    else
    {
        //do something
        APTX_DEBUG("Cannot connect to host\n");
    }
}

void nwk_slave_process_join_resp(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len)
{
    if(srcAddr != aptx_mac_slave_get_master_addr())
    {
        APTX_INFO("Unknow host\n");
        return;
    }

    if(pNwkPacket[NWK_JOIN_RESP_OFFSET_RESULT] != NWK_JOIN_RESP_ACCEPT)
    {
        APTX_INFO("Rejected by host\n");
        return;
    }

    if(pNwkPacket[NWK_JOIN_RESP_OFFSET_NO] != (stNwkSlaveCtrl.joinReqNo - 1))
    {
        APTX_INFO("ERR REQ_NO\n");
        return;
    }
    
    //APTX_INFO("Connected to %08X, NID=%04X\n", srcAddr, LOAD_BE_16(&pNwkPacket[NWK_JOIN_RESP_OFFSET_NID]));

    if(stNwkSlaveCtrl.connectTimeoutSchID != PLATFORM_INVALID_INDEX)
        platform_schlr_remove(stNwkSlaveCtrl.connectTimeoutSchID);

    stNwkSlaveCtrl.connectTimeoutSchID = PLATFORM_INVALID_INDEX;
    stNwkSlaveCtrl.connectRetry = 0;

    stNwkSlaveCtrl.state = E_NWK_SLAVE_STATE_CONNECTED;

    aptx_event_post(APTX_EVT_MODULE_NWK, APTX_EVT_NWK_CONNECTED, 0);
}

void nwk_slave_process_single_data(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len)
{
    ST_NWK_META_T nwkMeta;
    
    //APTX_INFO("recv %d\n", len);
    //PLATFORM_DUMP_BUFFER(pNwkPacket, len, 0);

    if(stNwkSlaveCtrl.packetRecvCb)
    {
        if(len > NWK_PKT_HEADER_LEN)
        {
            nwkMeta.timestamp = meta->timestamp;
            nwkMeta.channel = meta->channel;
            nwkMeta.frequency = meta->frequency;
            nwkMeta.rssi = meta->rssi;
            
            (stNwkSlaveCtrl.packetRecvCb)(srcAddr, &pNwkPacket[NWK_PKT_OFFSET_PAYLOAD], len - NWK_PKT_HEADER_LEN, &nwkMeta);
        }
        else
        {
            APTX_DEBUG("Invalid NWK packet length\n");
        }
    }
}

void nwk_slave_process_segments(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len)
{
    ST_NWK_SEG_T nwkSeg = {0};
    //uint16_t transID;
    //uint16_t totalSeg;
    //uint16_t segIndex;

    nwkSeg.transID = pNwkPacket[NWK_SEG_DATA_OFFSET_TRANS_ID];
    nwkSeg.totalSeg = LOAD_BE_16(&pNwkPacket[NWK_SEG_DATA_OFFSET_TOTAL_NUM]);
    nwkSeg.segIndex = LOAD_BE_16(&pNwkPacket[NWK_SEG_DATA_OFFSET_CUR_SEG]);
    nwkSeg.data = &pNwkPacket[NWK_PKT_OFFSET_PAYLOAD];
    nwkSeg.len = len - NWK_PKT_HEADER_LEN;
    
    if(stNwkSlaveCtrl.segRecvCb)
    {
        //(stNwkSlaveCtrl.segRecvCb)(srcAddr, transID, totalSeg, segIndex, &pNwkPacket[NWK_PKT_OFFSET_PAYLOAD], len - NWK_PKT_HEADER_LEN);
        (stNwkSlaveCtrl.segRecvCb)(srcAddr, &nwkSeg);
    }
}

void nwk_slave_mac_event_handler(uint8_t module, uint32_t event, uint32_t param)
{
    (void)param;

    switch(stNwkSlaveCtrl.state)
    {
        case E_NWK_SLAVE_STATE_NONE:
            if(module == APTX_EVT_MODULE_MAC)
            {
                #if 1
                if(event & APTX_EVT_MAC_SYNCED)
                {
                    //APTX_INFO("[NWK] mac synced\n");
                    
                    nwk_slave_start_join(aptx_mac_slave_get_master_addr());
                    stNwkSlaveCtrl.state = E_NWK_SLAVE_STATE_CONNECTING;
                }

                if(event & APTX_EVT_MAC_LOST_SYNC)
                {
                    APTX_INFO("[NWK] lost conn\n");
                }
                #else
                if(event & APTX_EVT_MAC_SYNCED)
                {
                    stNwkSlaveCtrl.state = E_NWK_SLAVE_STATE_CONNECTED;
                }

                if(event & APTX_EVT_MAC_LOST_SYNC)
                {
                    APTX_INFO("[NWK] lost conn\n");
                }
                #endif
            }
        break;

        case E_NWK_SLAVE_STATE_CONNECTING:
        break;

        case E_NWK_SLAVE_STATE_CONNECTED:
        break;
    }

        
    
}

#endif
