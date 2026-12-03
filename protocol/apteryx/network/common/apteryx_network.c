#include <stdint.h>
#include <stdlib.h>

//#include "apteryx_scheduler.h"
#include "apteryx.h"
//#include "common_util.h"

typedef struct
{
    int (*init)(NWK_PACKET_RECV_CALLBACK recvCB, NWK_SEG_RECV_CALLBACK segRecvCB);
    void (*mac_event_handler)(uint8_t module, uint32_t event, uint32_t param);
    void (*nwk_process_join_req)(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);
    void (*nwk_process_join_resp)(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);
    void (*nwk_process_single_data)(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);
    void (*nwk_process_segment_data)(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);
    int (*nwk_start_segments_xfer)(uint32_t addr, uint32_t totalLen, NWK_FILL_DATA_CALLBACK fillData);
} ST_NWK_INTF_T;


#ifdef APTERYX_MODE_SLAVE
//#include "apteryx_network_slave.h"

#define NWK_LISTEN_MAC_EVENTS       (APTX_EVT_MAC_SYNCED | APTX_EVT_MAC_LOST_SYNC)

ST_NWK_INTF_T nwkIntf =
{
    .init = nwk_slave_init,
    .mac_event_handler = nwk_slave_mac_event_handler,
    .nwk_process_join_req = NULL,                                   //no need for slave
    .nwk_process_join_resp = nwk_slave_process_join_resp,
    .nwk_process_single_data = nwk_slave_process_single_data,
    .nwk_process_segment_data = nwk_slave_process_segments,
    .nwk_start_segments_xfer = NULL                                 //no need for slave
};
#elif defined APTERYX_MODE_MASTER
//#include "apteryx_network_master.h"

#define NWK_LISTEN_MAC_EVENTS       (APTX_EVT_MAC_RS_MODE_CHANGED | APTX_EVT_MAC_DL_DEVICE_LOST | APTX_EVT_MAC_DL_QUEUE_EMPTY)

ST_NWK_INTF_T nwkIntf =
{
    .init = nwk_master_init,
    .mac_event_handler = nwk_master_mac_event_handler,
    .nwk_process_join_req = nwk_master_process_join_req,
    .nwk_process_join_resp = NULL,                                  //no need for master
    .nwk_process_single_data = nwk_master_process_single_data,
    .nwk_process_segment_data = NULL,                               //no need for master
    .nwk_start_segments_xfer = nwk_master_segments_xfer,
};
#endif


static void nwkMACEventHandler(uint8_t module, uint32_t event, uint32_t param);

int aptx_nwk_init(NWK_PACKET_RECV_CALLBACK recvCB, NWK_SEG_RECV_CALLBACK segRecvCB)
{
    aptx_mac_init();

    if(nwkIntf.init)
        (nwkIntf.init)(recvCB, segRecvCB);

#ifdef NWK_LISTEN_MAC_EVENTS
    aptx_event_register_handler(APTX_EVT_MODULE_MAC, NWK_LISTEN_MAC_EVENTS, nwkMACEventHandler);
#endif

    return APTX_NO_ERR;
}

int aptx_nwk_init_transceiver_mode(NWK_PACKET_RECV_CALLBACK recvCB, NWK_SEG_RECV_CALLBACK segRecvCB)
{
    aptx_mac_init_transciver();

    if(nwkIntf.init)
        (nwkIntf.init)(recvCB, segRecvCB);

#ifdef NWK_LISTEN_MAC_EVENTS
    aptx_event_register_handler(APTX_EVT_MODULE_MAC, NWK_LISTEN_MAC_EVENTS, nwkMACEventHandler);
#endif

    return APTX_NO_ERR;
}


int aptx_nwk_set_channel(uint8_t ch)
{
    aptx_mac_set_channel(ch);

    return APTX_NO_ERR;
}

int aptx_nwk_start()
{
    aptx_mac_activate(1);
    return APTX_NO_ERR;
}

int aptx_nwk_stop()
{
    aptx_mac_activate(0);
    return APTX_NO_ERR;
}

static void nwkMACEventHandler(uint8_t module, uint32_t event, uint32_t param)
{
    if(nwkIntf.mac_event_handler)
        (nwkIntf.mac_event_handler)(module, event, param);
}

int aptx_nwk_process_rx(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len)
{
    uint8_t type = pNwkPacket[NWK_PKT_TYPE_OFFSET];

    if(len < NWK_PKT_HEADER_LEN)
    {
        APTX_DEBUG("[NWK] invalid packet\n");
        return APTX_ERR;
    }
    
    switch(type)
    {
        case NWK_PKT_TYPE_JOIN_REQ:
            if(nwkIntf.nwk_process_join_req)
                (nwkIntf.nwk_process_join_req)(meta, srcAddr, pNwkPacket, len);
        break;

        case NWK_PKT_TYPE_JOIN_RESP:
            if(nwkIntf.nwk_process_join_resp)
                (nwkIntf.nwk_process_join_resp)(meta, srcAddr, pNwkPacket, len);
        break;

        case NWK_PKT_TYPE_SINGLE_DATA:
            if(nwkIntf.nwk_process_single_data)
                (nwkIntf.nwk_process_single_data)(meta, srcAddr, pNwkPacket, len);
        break;

        case NWK_PKT_TYPE_SEGMENT_DATA:
        {
            uint16_t total = LOAD_BE_16(&pNwkPacket[NWK_SEG_DATA_OFFSET_TOTAL_NUM]);
            uint16_t curr = LOAD_BE_16(&pNwkPacket[NWK_SEG_DATA_OFFSET_CUR_SEG]);
            
            if(nwkIntf.nwk_process_segment_data)
                (nwkIntf.nwk_process_segment_data)(meta, srcAddr, pNwkPacket, len);
        }
        break;

        default:
            APTX_DEBUG("[NWK] unknown type\n");
        break;
    }

    return APTX_NO_ERR;
}

int aptx_nwk_send_data(uint32_t addr, uint8_t* pData, uint8_t len)
{
    uint8_t nwkPacket[NWK_PKT_MAX_LEN];
    int status = APTX_NO_ERR;
    
    if(len > NWK_PKT_MAX_PAYLOAD_LEN)
    {
        APTX_DEBUG("length err\n");
        return APTX_ERR;
    }

    memset(nwkPacket, 0, NWK_PKT_MAX_LEN);
    memcpy(&nwkPacket[NWK_PKT_OFFSET_PAYLOAD], pData, len);

    nwkPacket[NWK_PKT_OFFSET_TYPE] = NWK_PKT_TYPE_SINGLE_DATA;
    nwkPacket[NWK_SINGLE_DATA_OFFSET_LEN] = len;

    status = aptx_mac_send_data(addr, nwkPacket, len + NWK_PKT_HEADER_LEN);

    return status;
}

int aptx_nwk_init_data_transfer(uint32_t addr, uint32_t totalLen, NWK_FILL_DATA_CALLBACK fillData)
{
    if(nwkIntf.nwk_start_segments_xfer)
        return (nwkIntf.nwk_start_segments_xfer)(addr, totalLen, fillData);
    else
        return APTX_ERR;
}

