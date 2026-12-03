#include <stdint.h>
#include <stdlib.h>

#include "apteryx.h"

#ifdef APTERYX_MODE_MASTER

#if 0
#include "apteryx_mac_format.h"
#include "apteryx_mac.h"
#include "apteryx_mac_master.h"
//#include "apteryx_scheduler.h"
#include "apteryx_network.h"
#include "apteryx_network_master.h"
#include "apteryx_event_define.h"

//#include "common_util.h"
#endif


NWK_PACKET_RECV_CALLBACK nwkPktRecvCb = NULL;

static void nwkMasterSendJoinResp(uint32_t addr, int8_t accept, uint8_t reqNo, uint16_t nid);
static int nwkFillSegCallback(uint32_t addr, uint16_t segIndex, uint8_t* buffer, uint8_t* segDataLen, void* pParam);
static void nwkMasterkProcessMacEvent(uint32_t event, uint32_t param);
static void nwkMasterSetDeviceStatus(uint32_t addr, E_NWK_SLAVE_DEVICE_STATUS_T status);

int nwk_master_init(NWK_PACKET_RECV_CALLBACK recvCB, NWK_SEG_RECV_CALLBACK segRecvCB)
{
    //memset(&deviceTable, 0, sizeof(deviceTable));

    nwkPktRecvCb = recvCB;
    
    return APTX_NO_ERR;
}

static void nwkMasterkProcessMacEvent(uint32_t event, uint32_t param)
{
    if(event & APTX_EVT_MAC_RS_MODE_CHANGED)
    {
        APTX_DEBUG("RS changed: %d\n", aptx_mac_master_get_roundskip());
        aptx_event_post(APTX_EVT_MODULE_NWK, APTX_EVT_NWK_IDLE_MODE_CHANGED, 0);
    }

    if(event & APTX_EVT_MAC_DL_DEVICE_LOST)     /* param = ED address */
    {
        nwkMasterSetDeviceStatus(param, E_NWK_SLAVE_DEVICE_INACTIVE);
    }

    if(event & APTX_EVT_MAC_DL_QUEUE_EMPTY)     /* param = ED address */
    {
        aptx_event_post(APTX_EVT_MODULE_NWK, APTX_EVT_NWK_DL_IDLE, param);
    }
}

void nwk_master_mac_event_handler(uint8_t module, uint32_t event, uint32_t param)
{
    switch(module)
    {
        case APTX_EVT_MODULE_MAC:
            nwkMasterkProcessMacEvent(event, param);
        break;
    }
}

static void nwkMasterSendJoinResp(uint32_t addr, int8_t accept, uint8_t reqNo, uint16_t nid)
{
    uint8_t joinResp[NWK_PKT_HEADER_LEN];
    
    memset(joinResp, 0, NWK_PKT_HEADER_LEN);

    joinResp[NWK_PKT_TYPE_OFFSET] = NWK_PKT_TYPE_JOIN_RESP;
    joinResp[NWK_JOIN_RESP_OFFSET_NO] = reqNo;
    
    if(accept)
    {    
        joinResp[NWK_JOIN_RESP_OFFSET_RESULT] = NWK_JOIN_RESP_ACCEPT;
        PUT_BE_16(&joinResp[NWK_JOIN_RESP_OFFSET_NID], nid);
    }
    else
    {
        joinResp[NWK_JOIN_RESP_OFFSET_RESULT] = NWK_JOIN_RESP_REJECT;
        PUT_BE_16(&joinResp[NWK_JOIN_RESP_OFFSET_NID], 0);
    }
    
    if(APTX_NO_ERR == aptx_mac_send_data(addr, joinResp, NWK_PKT_HEADER_LEN))
    {
    }
}


void nwk_master_process_join_req(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len)
{
    int32_t devIndex = -1;
    uint8_t newDev = 0;
    
    APTX_DEBUG("JOIN_REQ from %08X\n", srcAddr);
    
    devIndex = aptx_dev_table_update(srcAddr, E_NWK_SLAVE_DEVICE_ACTIVE, meta->rxLatency);
    if(devIndex >= 0)
        nwkMasterSendJoinResp(srcAddr, 1, pNwkPacket[NWK_JOIN_REQ_OFFSET_NO], (uint16_t)devIndex);
    else
        nwkMasterSendJoinResp(srcAddr, 0, 0, 0);

    aptx_event_post(APTX_EVT_MODULE_NWK, APTX_EVT_NWK_NEW_DEVICE, srcAddr);
}

void nwk_master_process_single_data(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len)
{
    int devIndex = -1;
    ST_NWK_META_T nwkMeta;
        
    if(nwkPktRecvCb)
    {
        if(len > NWK_PKT_HEADER_LEN)
        {
            nwkMeta.timestamp = meta->timestamp;
            nwkMeta.channel = meta->channel;
            nwkMeta.frequency = meta->frequency;
            nwkMeta.rssi = meta->rssi;
            nwkMeta.rxLatency = meta->rxLatency;
            
            (nwkPktRecvCb)(srcAddr, &pNwkPacket[NWK_PKT_OFFSET_PAYLOAD], len - NWK_PKT_HEADER_LEN, &nwkMeta);
        }
    }
    
    /* An ED that was marked inactive (aborted DL stream) is back once it talks to us. */
    devIndex = aptx_dev_table_search_by_addr(srcAddr);
    if((devIndex >= 0) && (aptx_dev_table_get_device_status((uint16_t)devIndex) == E_NWK_SLAVE_DEVICE_INACTIVE))
        aptx_event_post(APTX_EVT_MODULE_NWK, APTX_EVT_NWK_NEW_DEVICE, srcAddr);

    devIndex = aptx_dev_table_update(srcAddr, E_NWK_SLAVE_DEVICE_ACTIVE, meta->rxLatency);
}

void nwk_master_process_multi_frag(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len)
{
    
}

/* Reports APTX_EVT_NWK_DEVICE_LOST only on the ACTIVE -> INACTIVE transition: a
 * lost stream reaches here twice (stream callback and MAC event). */
static void nwkMasterSetDeviceStatus(uint32_t addr, E_NWK_SLAVE_DEVICE_STATUS_T status)
{
    int32_t devIndex = aptx_dev_table_search_by_addr(addr);
    uint8_t wasInactive;

    if(devIndex < 0)
        return;

    wasInactive = (aptx_dev_table_get_device_status((uint16_t)devIndex) == E_NWK_SLAVE_DEVICE_INACTIVE);
    aptx_dev_table_set_device_status(addr, status);

    if((status == E_NWK_SLAVE_DEVICE_INACTIVE) && !wasInactive)
        aptx_event_post(APTX_EVT_MODULE_NWK, APTX_EVT_NWK_DEVICE_LOST, addr);
}

#define NWK_MAX_DL_STREAM_NUM           28
typedef struct
{
    uint32_t addr;
    uint32_t timestamp;
    uint32_t totalLen;
    uint32_t finishLen;
    uint16_t totalSegNum;
    uint16_t segIndex;
    uint8_t transID;
    NWK_FILL_DATA_CALLBACK fillDataCB;
} ST_DL_STREAM_T;

static ST_DL_STREAM_T dlStream[NWK_MAX_DL_STREAM_NUM] = {0};
static uint8_t dlStreamTransID = 0;

static int dlStreamSearchEmptySlot()
{
    int index = -1;
    int i;

    for(i = 0; i < NWK_MAX_DL_STREAM_NUM; i++)
    {
        if(dlStream[i].addr == 0)
        {
            index = i;
            break;
        }
    }
    
    return index;
}

static int nwkFillSegCallback(uint32_t addr, uint16_t segIndex, uint8_t* buffer, uint8_t* segDataLen, void* pParam)
{
    ST_DL_STREAM_T* pStream = (ST_DL_STREAM_T*)pParam;
    uint8_t* pNwk = buffer;
    uint8_t dataLen = 0;
    int result = -1;
    
    if(addr != pStream->addr)
    {
        APTX_DEBUG("BUG!! address not match\n");
        return -1;
    }

    if(buffer == NULL)
    {
        if(segIndex == MAC_DL_SEG_IDX_ABORTED)
        {
            (pStream->fillDataCB)(addr, NULL, 0xff, 0);
            nwkMasterSetDeviceStatus(addr, E_NWK_SLAVE_DEVICE_INACTIVE);
        }
        else
            (pStream->fillDataCB)(addr, NULL, 0, 0);    /* finished, or dropped on a feeder error */
        memset(pStream, 0, sizeof(ST_DL_STREAM_T));
        return 0;
    }

    if(segIndex != pStream->segIndex)
    {
        APTX_DEBUG("BUG!! incorrect seg index\n");
        return -1;
    }
    
    result = (pStream->fillDataCB)(addr, &pNwk[NWK_PKT_OFFSET_PAYLOAD], NWK_PKT_MAX_PAYLOAD_LEN, &dataLen);
    if(result >= 0)
    {
        if(dataLen != 0)
        {
            pNwk[NWK_PKT_OFFSET_TYPE] = NWK_PKT_TYPE_SEGMENT_DATA;
            pNwk[NWK_SEG_DATA_OFFSET_TRANS_ID] = pStream->transID;
            PUT_BE_16(&pNwk[NWK_SEG_DATA_OFFSET_TOTAL_NUM], pStream->totalSegNum);
            PUT_BE_16(&pNwk[NWK_SEG_DATA_OFFSET_CUR_SEG], pStream->segIndex);
            
            *segDataLen = dataLen + NWK_PKT_HEADER_LEN;
            
            pStream->segIndex++;
            pStream->finishLen += dataLen;

            if(result == 0)
            {
                if(pStream->totalLen != pStream->finishLen)
                    APTX_DEBUG("BUG!! length error\n");
            }
            
            return 1;
        }
        else
        {
            *segDataLen = 0;    /* nothing to send right now: the MAC tries again next slot */
        }

        return 0;
    }

    /* The application's feeder failed: tell the MAC so it drops the stream
     * instead of reserving DL slots for it every round. */
    return -1;
}

int nwk_master_segments_xfer(uint32_t addr, uint32_t totalLen, NWK_FILL_DATA_CALLBACK fillData)
{
    uint16_t totalSegNum = ROUND_UP(totalLen, NWK_PKT_MAX_PAYLOAD_LEN);
    int streamIndex = dlStreamSearchEmptySlot();
    ST_DL_STREAM_T* pStream = NULL;

    if(streamIndex != -1)
    {
        //APTX_DEBUG("%d segments for %08X len=%lu\n", totalSegNum, addr, totalLen);

        pStream = &dlStream[streamIndex];
        pStream->addr = addr;
        pStream->fillDataCB = fillData;
        pStream->totalLen = totalLen;
        pStream->finishLen = 0;

        pStream->totalSegNum = totalSegNum;
        pStream->segIndex = 0;
        pStream->transID = dlStreamTransID;
        
        pStream->timestamp = platform_get_tu();
        
        if(APTX_NO_ERR != aptx_mac_master_register_stream(addr, totalSegNum, nwkFillSegCallback, (void*)pStream))
        {
            pStream->addr = 0;      /* out of heap: free the slot again */
            return APTX_ERR;
        }

        dlStreamTransID++;
        
        return APTX_NO_ERR;
    }
    else
    {
        APTX_DEBUG("No empty DL stream slot\n");
        return APTX_ERR;
    }
}

uint32_t nwk_master_get_device_num()
{
    return aptx_dev_table_get_device_num();
}

uint32_t nwk_master_get_device_addr(uint16_t nid)
{
    return aptx_dev_table_get_device_addr(nid);
}

E_NWK_SLAVE_DEVICE_STATUS_T nwk_master_get_device_status(uint16_t nid)
{
    return (E_NWK_SLAVE_DEVICE_STATUS_T)aptx_dev_table_get_device_status(nid);
}

void nwk_master_set_idle_level(E_NWK_IDLE_LEVEL_T level)
{
    if(level > E_NWK_IDLE_LEVEL_MAX)
        return;

    aptx_mac_master_set_roundskip((uint8_t)level);
}

E_NWK_IDLE_LEVEL_T nwk_master_get_idle_level()
{
    return aptx_mac_master_get_roundskip();
}

E_NWK_IDLE_LEVEL_T nwk_master_get_requested_idle_level()
{
    return aptx_mac_master_get_requested_roundskip();
}


#endif
