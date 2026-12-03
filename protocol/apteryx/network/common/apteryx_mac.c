#include <stdint.h>
#include <stdlib.h>

#include "apteryx.h"

typedef struct
{
    uint8_t channel;
    int8_t checkRxTaskId;
    uint32_t frameSeq;
    uint32_t deviceAddr;

    uint8_t waitingAck;
    uint32_t waitAckNo;
    uint32_t transStartTime;
    uint32_t transTimeout;

    E_MAC_CSMA_MODE_T csmaMode;
} ST_APTERYX_MAC_T;

typedef struct
{
    uint32_t deadline;
    uint8_t deliver;        /* pass the frame up after the ACK (0 for a duplicate: ACK only) */
    ST_FRAME_T frame;
} ST_DELAY_ACK_REQ_T;

#ifdef APTERYX_MODE_MASTER
//#include "apteryx_mac_master.h"

#define APTERYX_MAC_RX_MAX_FRAME        8
#define APTERYX_MAC_MAX_DELAY_ACK_REQ   8

static ST_MAC_INTF_T macInterface =
{
    .init = aptx_mac_master_init,
    .activate  = aptx_mac_master_activate,
    .rx_frame = aptx_mac_master_process_rx,
    .tx_frame = aptx_mac_master_process_tx,
    .ack_allowed = aptx_mac_master_is_ack_allowed,
    .rx_dup = aptx_mac_master_rx_dup,
};
#else
//#include "apteryx_mac_slave.h"

#define APTERYX_MAC_RX_MAX_FRAME        12
#define APTERYX_MAC_MAX_DELAY_ACK_REQ   4

static ST_MAC_INTF_T macInterface =
{
    .init = aptx_mac_slave_init,
    .activate  = aptx_mac_slave_activate,
    .rx_frame = aptx_mac_slave_process_rx,
    .tx_frame = aptx_mac_slave_process_tx,
    .ack_allowed = NULL,
    .rx_dup = aptx_mac_slave_rx_dup,
};


#endif

static int transceiverMacInit();
static int transceiverMacActivate(uint8_t on);
static int transceiverMacRxFrame(ST_FRAME_META_T* meta, uint8_t* pFrame);
static int transceiverMacTxFrame(uint8_t* pFrame, uint8_t frameLen);
static int transceiverMacAckAllowed(uint32_t timeStampTu, uint8_t* pFrame);

static ST_MAC_INTF_T macTranscIntf =
{
    .init = transceiverMacInit,
    .activate  = transceiverMacActivate,
    .rx_frame = transceiverMacRxFrame,
    .tx_frame = transceiverMacTxFrame, 
    .ack_allowed = transceiverMacAckAllowed,
};


CREATE_FRAME_QUEUE(mac_rx, APTERYX_MAC_RX_MAX_FRAME);

static ST_APTERYX_MAC_T stMacCtrl;
static ST_DELAY_ACK_REQ_T stDelayAckReq[APTERYX_MAC_MAX_DELAY_ACK_REQ];

static void aptxMACCheckRx(void* pData);
static int aptxMACRxFrameFilter(uint8_t* pFrame);
static void aptxMACSendAck(uint32_t addr, uint32_t ackNo);
static void aptxMACDelayAckProc(void* pData);

uint32_t aptx_mac_get_my_addr()
{
    return stMacCtrl.deviceAddr; 
}

int aptx_mac_init()
{
    memset(&stMacCtrl, 0, sizeof(stMacCtrl));
    memset(&stDelayAckReq, 0, sizeof(stDelayAckReq));

    aptx_frame_queue_reset(FRAME_QUEUE_REF(mac_rx));
    
    stMacCtrl.checkRxTaskId = PLATFORM_INVALID_INDEX;
    stMacCtrl.channel = 0;
    stMacCtrl.deviceAddr = platform_get_device_addr();

    platform_rf_set_rx_callback(aptx_mac_frame_receive);
    
    /* The rx task runs only while frames are queued: aptx_mac_frame_receive()
     * activates it from the radio callback and it idles itself when the
     * queue is empty, so a node with nothing to do is free to sleep. */
    stMacCtrl.checkRxTaskId = platform_task_create(aptxMACCheckRx, 0, "aptxMac", E_PLATFORM_TASK_PRI_HIGH);

    (macInterface.init)();

    platform_task_set_idle(stMacCtrl.checkRxTaskId);
    
    return APTX_NO_ERR;
}

/* Called with the radio off (MAC stopped): frames still queued were received for
 * the old timing and would be processed after a restart with stale timestamps. */
void aptx_mac_flush_rx(void)
{
    aptx_declare_critical;

    aptx_enter_critical();
    aptx_frame_queue_reset(FRAME_QUEUE_REF(mac_rx));
    aptx_exit_critical();
}

int aptx_mac_init_transciver()
{
    memcpy(&macInterface, &macTranscIntf, sizeof(ST_MAC_INTF_T));
    
    aptx_mac_init();
    
    return APTX_NO_ERR;
}


int aptx_mac_activate(uint8_t on)
{
    return (macInterface.activate)(on);
}

void aptx_mac_set_channel(uint8_t ch)
{
    stMacCtrl.channel = ch;
}

uint8_t aptx_mac_get_channel()
{
    return stMacCtrl.channel;
}

// The sequence number is assigned here, when the frame is built, so a
// retransmission of the same frame carries the same number and the receiver
// can recognise it (rx_dup). Every frame type consumes one number.
void aptx_mac_fill_frame_header(uint8_t* pFrame, uint8_t type, uint32_t dstAddr)
{
    MAC_FRAME_SET_TYPE(pFrame[MAC_FRAME_HDR_OFFSET_FrameType], type);
    MAC_FRAME_SET_RF_ATTR(pFrame[MAC_FRAME_HDR_OFFSET_FrameType], RF_RX_ON_LATENCY);
    PUT_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr], dstAddr);
    PUT_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr], stMacCtrl.deviceAddr);
    PUT_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SeqNo], stMacCtrl.frameSeq);
    stMacCtrl.frameSeq++;
}

int aptx_mac_send_frame(uint8_t* pFrame, uint8_t frameLen, E_MAC_CSMA_MODE_T csmaMode)
{
    ST_RF_TX_CONFIG_T txCfg = {E_RF_TX_MODE_NORMAL, 0};

    if(csmaMode == 1)
    {
        txCfg.mode = E_RF_TX_MODE_CSMA;
        txCfg.timeUs = MAC_CSMA_TIME;
    }
    
    if(APTX_NO_ERR != platform_rf_tx_frame(stMacCtrl.channel, pFrame, frameLen, &txCfg))
    {
        //APTX_INFO("Tx fail\n");
        //PLATFORM_DUMP_BUFFER(pFrame, frameLen, 1);
    }
    
    return APTX_NO_ERR;
}

int aptx_mac_group_ack_send_frame(uint8_t* pFrame, uint8_t frameLen, E_MAC_CSMA_MODE_T csmaMode, uint8_t reqAck)
{
    uint32_t timeoutUS = (csmaMode == E_MAC_CSMA_OFF) ? MAC_SLOT_TRANSACTION_TIMEOUT : MAC_SLOT_CSMA_TRANSACTION_TIMEOUT;

    aptx_mac_send_frame(pFrame, frameLen, csmaMode);

    if(reqAck)
    {
#ifdef PLATFORM_RF_RX_PREOPEN_TIME
        timeoutUS += (PLATFORM_RF_RX_PREOPEN_TIME * 1000);
#endif

#ifdef APTERYX_MODE_SLAVE
        platform_rf_start_rx(aptx_mac_get_channel());
#endif
        aptx_declare_critical;
        aptx_enter_critical();
        stMacCtrl.waitAckNo = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SeqNo]);
        stMacCtrl.transStartTime = platform_get_tu();
        stMacCtrl.transTimeout = PLATFORM_US_TO_TU(timeoutUS);
        stMacCtrl.waitingAck = 1;
        aptx_exit_critical();
    }
    
    return APTX_NO_ERR;
}

E_MAC_TRANS_STS_T aptx_mac_check_group_ack()
{
    E_MAC_TRANS_STS_T result = 0;
    
    if(stMacCtrl.waitingAck == 0)
        result = E_MAC_TRANS_STS_FINISHED; //finished
    else if(platform_time_diff(stMacCtrl.transStartTime, platform_get_tu()) > stMacCtrl.transTimeout)
        result = E_MAC_TRANS_STS_TIMEOUT; //timeout
    else
        result = E_MAC_TRANS_STS_WIATING_ACK;

#ifdef APTERYX_MODE_SLAVE
    if((result == E_MAC_TRANS_STS_FINISHED) || (result == E_MAC_TRANS_STS_TIMEOUT))
        platform_rf_stop_rx();
#endif

    return result; //waiting
}

int aptx_mac_start_transaction(uint8_t* pFrame, uint8_t frameLen, E_MAC_CSMA_MODE_T csmaMode)
{
    uint32_t timeoutUS = (csmaMode == E_MAC_CSMA_OFF) ? MAC_SLOT_TRANSACTION_TIMEOUT : MAC_SLOT_CSMA_TRANSACTION_TIMEOUT;
    
#ifdef PLATFORM_RF_RX_PREOPEN_TIME
    timeoutUS += (PLATFORM_RF_RX_PREOPEN_TIME * 1000);
#endif

    aptx_mac_send_frame(pFrame, frameLen, csmaMode);

#ifdef APTERYX_MODE_SLAVE
    platform_rf_start_rx(aptx_mac_get_channel());
#endif

    aptx_declare_critical;
    aptx_enter_critical();
    stMacCtrl.waitAckNo = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SeqNo]);
    stMacCtrl.transStartTime = platform_get_tu();
    stMacCtrl.transTimeout = PLATFORM_US_TO_TU(timeoutUS);
    stMacCtrl.waitingAck = 1;
    aptx_exit_critical();
    
    return APTX_NO_ERR;
}

E_MAC_TRANS_STS_T aptx_mac_check_transaction_finish(uint8_t* pFrame) //return value: 0=waiting, 1=finished, -1=timeout
{
    E_MAC_TRANS_STS_T result = 0;
    
    if(stMacCtrl.waitingAck == 0)
        result = E_MAC_TRANS_STS_FINISHED; //finished
    else if(platform_time_diff(stMacCtrl.transStartTime, platform_get_tu()) > stMacCtrl.transTimeout)
        result = E_MAC_TRANS_STS_TIMEOUT; //timeout
    else
        result = E_MAC_TRANS_STS_WIATING_ACK;

#ifdef APTERYX_MODE_SLAVE
    if((result == E_MAC_TRANS_STS_FINISHED) || (result == E_MAC_TRANS_STS_TIMEOUT))
        platform_rf_stop_rx();
#endif

    return result; //waiting
}

int aptx_mac_abort_transaction(uint8_t* pFrame)
{
    aptx_declare_critical;
    aptx_enter_critical();
    stMacCtrl.waitAckNo = 0;
    stMacCtrl.waitingAck = 0;
    aptx_exit_critical();

    return APTX_NO_ERR;
}

#if 0
int aptx_mac_do_transaction(uint8_t* pFrame, uint8_t frameLen, E_MAC_CSMA_MODE_T csmaMode)
{
    uint32_t startTime = 0;
    uint8_t ack = 0;
    uint32_t timeout = PLATFORM_US_TO_TU((csmaMode == E_MAC_CSMA_OFF)? MAC_SLOT_TRANSACTION_TIMEOUT : MAC_SLOT_CSMA_TRANSACTION_TIMEOUT);

    aptx_mac_send_frame(pFrame, frameLen, csmaMode);

#ifdef APTERYX_MODE_SLAVE
    platform_rf_start_rx(aptx_mac_get_channel());
#endif

    aptx_declare_critical;
    aptx_enter_critical();
    stMacCtrl.waitAckNo = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SeqNo]);
    stMacCtrl.waitingAck = 1;
    aptx_exit_critical();

    startTime = platform_get_tu();
    while(1)
    {
        if(stMacCtrl.waitingAck == 0)
        {
            ack = 1;
            break;
        }

        if(platform_time_diff(startTime, platform_get_tu()) > timeout)
        {
            break;
        }
    }

#ifdef APTERYX_MODE_SLAVE
    platform_rf_stop_rx();
#endif

    if(ack)
    {
        return APTX_NO_ERR;
    }
    else
    {
        APTX_DEBUG("NA %lu\n", stMacCtrl.waitAckNo);
        return APTX_ERR;
    }
}
#endif

static int aptxMACRxFrameFilter(uint8_t* pFrame)
{
    uint32_t dstAddr;
    
    //if(pFrame[MAC_FRAME_HDR_OFFSET_FrameType] > MAC_FRAME_TYPE_INDICATOR)
    //    return APTX_ERR;

    if(MAC_FRAME_GET_TYPE(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]) > MAC_FRAME_TYPE_INDICATOR)
        return APTX_ERR;

    dstAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr]);
    if((dstAddr != MAC_BCST_ADDR) && (dstAddr != stMacCtrl.deviceAddr) && (dstAddr != 0))
    {
        return APTX_ERR;
    }
    
    return APTX_NO_ERR;
}

static void aptxMACSendAck(uint32_t addr, uint32_t ackNo)
{
    uint8_t ackFrame[ACK_FRAME_LEN];
    uint8_t* pAck = &ackFrame[MAC_FRAME_OFFSET_PAYLOAD];
    
    //APTX_DEBUG("ACK %X-%lu\n", addr, ackNo);
    memset(ackFrame, 0, sizeof(ackFrame));
    
    aptx_mac_fill_frame_header(ackFrame, MAC_FRAME_TYPE_ACK, addr);
    PUT_BE_32(&pAck[ACK_FRAME_OFFSET_ACK_NO], ackNo);
    aptx_mac_send_frame(ackFrame, ACK_FRAME_LEN, aptx_mac_get_csma_mode());
}

//called from ISR
void aptx_mac_frame_receive(uint32_t timeStamp, uint16_t channel, int8_t rssi, uint32_t freq, uint8_t* pFrame, uint8_t frameLen)
{    
    if(APTX_NO_ERR == aptxMACRxFrameFilter(pFrame))
    {
        //if(pFrame[MAC_FRAME_HDR_OFFSET_FrameType] == MAC_FRAME_TYPE_ACK)
        if(MAC_FRAME_GET_TYPE(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]) == MAC_FRAME_TYPE_ACK)
        {
            uint8_t* pAck = &pFrame[MAC_FRAME_OFFSET_PAYLOAD];
            uint32_t ackNum = LOAD_BE_32(&pAck[ACK_FRAME_OFFSET_ACK_NO]);
                        
            if(ackNum == stMacCtrl.waitAckNo)
            {
                stMacCtrl.waitingAck = 0;
            }
            
            //APTX_INFO("Ack %lu\n", ackNum);
        }
        else
        {
            ST_FRAME_META_T meta = {0};
            
            meta.timestamp = timeStamp;
            //meta.timestamp = platform_get_tu();
            meta.channel = channel;
            meta.rssi = rssi;
            meta.frequency = freq;
            meta.frameLen = frameLen;
            meta.rxLatency = MAC_FRAME_GET_RF_ATTR(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]);
            
            aptx_frame_queue_push(FRAME_QUEUE_REF(mac_rx), pFrame, frameLen, meta);
            platform_task_set_active(stMacCtrl.checkRxTaskId);
        }
    }
}

static int32_t addDelayAckRequest(ST_FRAME_T* frame, uint8_t deliver)
{
    int i;
    int emptySlot = -1;
    
    for(i = 0; i < APTERYX_MAC_MAX_DELAY_ACK_REQ; i++)
    {
        if(stDelayAckReq[i].frame.frameMeta.rxLatency == 0)
        {
            emptySlot = i;
            break;
        }
    }

    if(emptySlot != -1)
    {
        memcpy(&stDelayAckReq[emptySlot].frame, frame, sizeof(ST_FRAME_T));
        stDelayAckReq[emptySlot].deliver = deliver;
    }
    else
        APTX_DEBUG("DAR full\n");
    
    return emptySlot;
}

static void aptxMACDelayAckProc(void* pData)
{
    int ackIndex = (int)pData;
    ST_DELAY_ACK_REQ_T* ackReq = &stDelayAckReq[ackIndex];
    uint8_t* pFrame = NULL;
    
    if((ackIndex < 0) || (ackIndex >= APTERYX_MAC_MAX_DELAY_ACK_REQ))
    {
        APTX_DEBUG("Invalid delay ACK index\n");
        return;
    }

    pFrame = &ackReq->frame.buffer[0];
    aptxMACSendAck(LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]), LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SeqNo]));
    if(ackReq->deliver)
        (macInterface.rx_frame)(&ackReq->frame.frameMeta, ackReq->frame.buffer);

    memset(ackReq, 0, sizeof(ST_DELAY_ACK_REQ_T));
}


static void aptxMACCheckRx(void* pData)
{
    ST_FRAME_T tempFrame;
    
    if(APTX_NO_ERR == aptx_frame_queue_pop(FRAME_QUEUE_REF(mac_rx), tempFrame.buffer, &tempFrame.frameMeta))
    {
        uint8_t* pFrame = tempFrame.buffer;
        //uint8_t rxLatency = MAC_FRAME_GET_RF_ATTR(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]);
        uint8_t delayAck = 0;
        uint8_t deliver = 1;

        if(MAC_FRAME_GET_TYPE(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]) == MAC_FRAME_TYPE_DATA)
        {
            uint8_t* pDataHdr = &pFrame[MAC_FRAME_OFFSET_PAYLOAD];
            uint32_t srcAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]);
            uint32_t seqNo = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SeqNo]);

            //APTX_DEBUG("dst=%x\n", LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr]));

            if((macInterface.ack_allowed != NULL) && (1 != (macInterface.ack_allowed)(tempFrame.frameMeta.timestamp, tempFrame.buffer)))
            {
                // Sent outside the slot it was allowed in: no ACK, and not
                // delivered either (the sender will retry in a proper slot).
                deliver = 0;
            }
            else
            {
                // A retransmission whose ACK was lost: acknowledge it again so
                // the sender stops, but the upper layers must not see it twice.
                if((macInterface.rx_dup != NULL) && (macInterface.rx_dup)(srcAddr, seqNo))
                    deliver = 0;

                if((MAC_BCST_ADDR != LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr])) && (pDataHdr[DATA_FRAME_HDR_OFFSET_FLAG] & DATA_FLAG_ACK_REQUEST))
                {
                    if(tempFrame.frameMeta.rxLatency == 0)
                        aptxMACSendAck(srcAddr, seqNo);
                    else
                        delayAck = 1;
                }
            }
        }

        if(!delayAck)
        {
            if(deliver)
                (macInterface.rx_frame)(&tempFrame.frameMeta, tempFrame.buffer);
        }
        else
        {
            int ackIndex = addDelayAckRequest(&tempFrame, deliver);

            if(ackIndex != -1)
            {
                //int8_t aptx_scheduler_add_single(uint32_t afterTick, SCHEDULER_CALLBACK eventCb, void* pData)
                platform_schlr_add_single(PLATFORM_MS_TO_TU(tempFrame.frameMeta.rxLatency << 2), aptxMACDelayAckProc, (void*)ackIndex);
            }
            
            /*
            platform_delay_us((rxLatency << 2) * 1000);
            aptxMACSendAck(LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]), LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SeqNo]));
            (macInterface.rx_frame)(&tempFrame.frameMeta, tempFrame.buffer);
            */
        }
    }

    if(aptx_frame_queue_query(FRAME_QUEUE_REF(mac_rx)) == 0)
    {
        /* Idle first, then re-check: a frame pushed in between has already
         * re-activated the task from the radio callback. */
        platform_task_set_idle(stMacCtrl.checkRxTaskId);
        if(aptx_frame_queue_query(FRAME_QUEUE_REF(mac_rx)) != 0)
            platform_task_set_active(stMacCtrl.checkRxTaskId);
    }
}

int aptx_mac_send_data(uint32_t dstAddr, uint8_t* data, uint8_t len)
{
    uint8_t dataFrame[APTERYX_MAX_FRAME_LEN];
    uint8_t frameLen = MAC_FRAME_HDR_LEN + DATA_FRAME_HDR_LEN + len;
    uint8_t* pDataHdr = &dataFrame[MAC_FRAME_OFFSET_PAYLOAD];
    
    if(len > DATA_FRAME_MAX_LEN)
    {
        APTX_DEBUG("invalid data len\n");
        return APTX_ERR;
    }
    
    memset(dataFrame, 0, sizeof(dataFrame));

    //fill MAC header
    aptx_mac_fill_frame_header(dataFrame, MAC_FRAME_TYPE_DATA, dstAddr);

    //fill DATA frame header
    if(dstAddr != MAC_BCST_ADDR)
        pDataHdr[DATA_FRAME_HDR_OFFSET_FLAG] |= DATA_FLAG_ACK_REQUEST;
    DATA_FRAME_SET_GROUP_FN(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO], 1);
    DATA_FRAME_SET_GROUP_IDX(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO], 0);

    memcpy(&dataFrame[DATA_FRMAE_PAYLOAD_OFFSET], data, len);

    if(APTX_NO_ERR != (macInterface.tx_frame)(dataFrame, frameLen))
        return APTX_ERR;
    
    return APTX_NO_ERR;
}

uint8_t aptx_mac_is_key_bcn(uint32_t bcnIndex, uint8_t roundSkip)
{
    uint8_t key = 0;
    uint8_t mask = (1 << roundSkip) - 1;

    if(((bcnIndex & 0xf) & mask) == 0)
        key = 1;
    
    return key;
}

void aptx_mac_set_csma_mode(E_MAC_CSMA_MODE_T mode)
{
    stMacCtrl.csmaMode = mode;
}

E_MAC_CSMA_MODE_T aptx_mac_get_csma_mode()
{
    return stMacCtrl.csmaMode;
}

static int transceiverMacInit()
{
    //APTX_DEBUG("%s\n", __FUNCTION__);
    
    return APTX_NO_ERR;
}

static int transceiverMacActivate(uint8_t on)
{
    //APTX_DEBUG("%s\n", __FUNCTION__);

    platform_rf_start_rx(aptx_mac_get_channel());
    
    return APTX_NO_ERR;
}

static int transceiverMacRxFrame(ST_FRAME_META_T* meta, uint8_t* pFrame)
{
    uint8_t frameLen = 0;
    uint8_t frameType = MAC_FRAME_GET_TYPE(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]); //pFrame[MAC_FRAME_HDR_OFFSET_FrameType];
    uint8_t* pNwk = NULL;

    //APTX_DEBUG("transceiverMacRxFrame\n");
    
    //process rx frame here
    frameLen = meta->frameLen;
    
    switch(frameType)
    {
        case MAC_FRAME_TYPE_DATA:
            pNwk = &pFrame[DATA_FRMAE_PAYLOAD_OFFSET];
            frameLen -= (MAC_FRAME_HDR_LEN + DATA_FRAME_HDR_LEN);
            aptx_nwk_process_rx(meta, LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]), pNwk, frameLen);
        break;

        case MAC_FRAME_TYPE_ACK:
        break;
    }

    return APTX_NO_ERR;
}

static int transceiverMacTxFrame(uint8_t* pFrame, uint8_t frameLen)
{
    APTX_DEBUG("%s\n", __FUNCTION__);

    aptx_mac_send_frame(pFrame, frameLen, E_MAC_CSMA_ON);
    
    return APTX_NO_ERR;
}

static int transceiverMacAckAllowed(uint32_t timeStampTu, uint8_t* pFrame)
{
    uint32_t srcAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]);
    uint32_t dstAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr]);

    if(dstAddr == MAC_BCST_ADDR)
        return 0;
    
    return 1;
}

