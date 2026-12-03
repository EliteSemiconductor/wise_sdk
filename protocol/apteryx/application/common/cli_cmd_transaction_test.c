#include <stdio.h>
#include <stdlib.h>

#include "cli.h"
#include "apteryx.h"

extern int hex_str_to_num(signed char* str, unsigned long* num);
void aptx_mac_test_fill_frame_header(uint8_t* pFrame, uint8_t type, uint32_t dstAddr);

/* "trans" counts and delays are decimal; the target address stays hex (no 0x
 * prefix, same as the AP CLI). Returns 0 and the value, or -1 when the string
 * is empty or holds anything but decimal digits. */
static int decStrToNum(const signed char* str, uint32_t* num)
{
    char* end = NULL;
    unsigned long v;

    if((str == NULL) || (*str == '\0'))
        return -1;

    v = strtoul((const char*)str, &end, 10);
    if((end == NULL) || (*end != '\0'))
        return -1;

    *num = (uint32_t)v;
    return 0;
}

static uint32_t bcnCounter = 0;
static uint32_t frameSeqNo = 0;
static uint32_t myDevAddr = 0;
static uint8_t transTestChannel = 0;

static int8_t transRxTaskId = -1;
static int8_t transRxReceived = 0;
static uint32_t transRxLastTs = 0;
static uint32_t transRxSeqNo = 0;
static uint32_t transRxSenderAddr = 0;
#define TRANS_RX_ACK_DELAY_MIN_US   100     /* one scheduler tu; also the default */
static uint32_t transRxAckDelay = TRANS_RX_ACK_DELAY_MIN_US; //us, rounded down to 100 us steps
static uint8_t createBeaconPayload(uint8_t* buffer)
{
    uint8_t dataLen = 0;
    uint8_t activeRSmode = 0 & 0xf;
    uint8_t bcnIndex = 0;
    uint8_t dlSlotNum = 20;
    
    buffer[BCN_FRAME_OFFSET_COUNTER] = (bcnCounter >> 16) & 0xff;
    buffer[BCN_FRAME_OFFSET_COUNTER+1] = (bcnCounter >> 8) & 0xff;
    buffer[BCN_FRAME_OFFSET_COUNTER+2] = bcnCounter & 0xff;

    buffer[BCN_FRAME_OFFSET_BCN_INFO] = (bcnIndex & BCN_INFO_BCN_IDX_BIT_MASK) << BCN_INFO_BCN_IDX_BIT_SHIFT;

    buffer[BCN_FRAME_OFFSET_SLOT_INFO] = 0;
    buffer[BCN_FRAME_OFFSET_SLOT_INFO] |= ((activeRSmode & BCN_RUOND_SKIP_BIT_MASK) << BCN_RUOND_SKIP_BIT_SHIFT);
    buffer[BCN_FRAME_OFFSET_SLOT_INFO] |= ((dlSlotNum & BCN_DL_SLOT_NUM_BIT_MASK) << BCN_DL_SLOT_NUM_BIT_SHIFT);

    buffer[BCN_FRAME_OFFSET_UTC] = 0; //fill UTC

    if(dlSlotNum)
    { 
        int i;
        uint8_t* pSlotMap = (uint8_t*)&buffer[BCN_FRAME_OFFSET_SLOT_MAP];

        for(i = 0; i < dlSlotNum; i++)
        {
            PUT_BE_32(pSlotMap, (0xABCD0000 + i));
            pSlotMap += 4;
        }
    }
    
    return (9 + sizeof(uint32_t) * dlSlotNum);
}

void command_testTx(struct command_format* format)
{
    uint8_t testFrame[APTERYX_MAX_FRAME_LEN];
    uint8_t bcnDataLen = 0;
    uint8_t frameLen = 0;
    ST_RF_TX_CONFIG_T txCfg = {E_RF_TX_MODE_NORMAL, 0};
    uint16_t txChannel = system_config_get_channel();
    
    memset(testFrame, 0, APTERYX_MAX_FRAME_LEN);

    MAC_FRAME_SET_TYPE(testFrame[MAC_FRAME_HDR_OFFSET_FrameType], MAC_FRAME_TYPE_BEACON);
    MAC_FRAME_SET_RF_ATTR(testFrame[MAC_FRAME_HDR_OFFSET_FrameType], RF_RX_ON_LATENCY);
    PUT_BE_32(&testFrame[MAC_FRAME_HDR_OFFSET_DstAddr], MAC_BCST_ADDR);
    PUT_BE_32(&testFrame[MAC_FRAME_HDR_OFFSET_SrcAddr], 0xABCD1234);

    bcnDataLen = createBeaconPayload(&testFrame[MAC_FRAME_OFFSET_PAYLOAD]);

    frameLen = MAC_FRAME_HDR_LEN + bcnDataLen;
        
    PUT_BE_32(&testFrame[MAC_FRAME_HDR_OFFSET_SeqNo], frameSeqNo);
    frameSeqNo++;
    bcnCounter++;

    PLATFORM_PRINTF("Tx %d, ch=%d\n", frameLen, txChannel);
    PLATFORM_DUMP_BUFFER(testFrame, frameLen);
    if(APTX_NO_ERR != platform_rf_tx_frame(txChannel, testFrame, frameLen, &txCfg))
    {
        PLATFORM_PRINTF("Tx fail\n");
    }
}


void sendAck(uint8_t channel, uint32_t addr, uint32_t ackNo)
{
    uint8_t ackFrame[ACK_FRAME_LEN];
    uint8_t* pAck = &ackFrame[MAC_FRAME_OFFSET_PAYLOAD];
    
    //APTX_DEBUG("ACK %X-%lu\n", addr, ackNo);
    memset(ackFrame, 0, sizeof(ackFrame));
    
    aptx_mac_test_fill_frame_header(ackFrame, MAC_FRAME_TYPE_ACK, addr);
    PUT_BE_32(&pAck[ACK_FRAME_OFFSET_ACK_NO], ackNo);

    //aptx_mac_send_frame(ackFrame, ACK_FRAME_LEN, aptx_mac_get_csma_mode());
    PUT_BE_32(&ackFrame[MAC_FRAME_HDR_OFFSET_SeqNo], frameSeqNo);
    frameSeqNo++;

    if(APTX_NO_ERR != platform_rf_tx_frame(channel, ackFrame, ACK_FRAME_LEN, NULL))
    {
        PLATFORM_PRINTF("Tx fail\n");
    }
}

void transactionRxRecv(uint32_t timeStamp, 
                                    uint16_t channel, 
                                    int8_t rssi, 
                                    uint32_t freq, 
                                    uint8_t* pFrame, 
                                    uint8_t frameLen)
{
    uint8_t rxFrameType = MAC_FRAME_GET_TYPE(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]);

    if(rxFrameType == MAC_FRAME_TYPE_DATA)
    {
        if(transRxReceived)
        {
            PLATFORM_PRINTF("prev rx not handled\n");
        }
        
        if(myDevAddr == LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr]))
        {
            transRxLastTs = platform_get_tu();
            transRxReceived = 1;
            transRxSeqNo = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SeqNo]);
            transRxSenderAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]);
        }
    }
}

void transactionRxTask(void* pData)
{
    if(transRxReceived)
    {
        uint32_t timeLapsed = platform_get_tu() - transRxLastTs;
        
        if(timeLapsed >= PLATFORM_US_TO_TU(transRxAckDelay))
        {
            sendAck(transTestChannel, transRxSenderAddr, transRxSeqNo);
            transRxReceived = 0;

            //PLATFORM_PRINTF("Ack %08x in %d us\n", transRxSeqNo, PLATFORM_TU_TO_US(platform_get_tu() - transRxLastTs));
        }
    }
}

/* Shared by "trans rx" and "trans tx": the radio is initialised once, but the
 * rx callback, channel and receiver are (re)applied on every command so the
 * two directions can be switched back and forth on the same node and a
 * channel change takes effect. */
static void transRadioSetup(APTX_RX_CALLBACK_T rxCallback, uint16_t channel)
{
    static uint8_t radioInited = 0;

    if(!radioInited)
    {
        platform_rf_init();
        radioInited = 1;
    }

    platform_rf_stop_rx();
    platform_rf_set_rx_callback(rxCallback);
    aptx_mac_set_channel((uint8_t)channel);
    platform_rf_start_rx((uint8_t)channel);
}

void startTransactionRx(uint32_t testCount)
{
    if(transRxTaskId == -1)
    {
        transRxTaskId = platform_task_create(transactionRxTask, NULL, "transRx", E_PLATFORM_TASK_PRI_NORMAL);
        if(transRxTaskId >= 0)
            platform_task_set_active(transRxTaskId);
    }

    transRxReceived = 0; /* drop anything left from an earlier run */
    transRadioSetup(transactionRxRecv, transTestChannel);
}


uint32_t transTxLastSeq = 0;
uint32_t transTxTargetAddr = 0;
uint8_t transTxAckReceived = 0;
uint32_t transTxAckTime = 0;
void aptx_mac_test_fill_frame_header(uint8_t* pFrame, uint8_t type, uint32_t dstAddr)
{
    uint32_t devAddr = platform_get_device_addr();
    
    MAC_FRAME_SET_TYPE(pFrame[MAC_FRAME_HDR_OFFSET_FrameType], type);
    MAC_FRAME_SET_RF_ATTR(pFrame[MAC_FRAME_HDR_OFFSET_FrameType], RF_RX_ON_LATENCY);
    PUT_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr], dstAddr);
    PUT_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr], devAddr);
}

int aptx_mac_test_send_data(uint32_t dstAddr, uint8_t* data, uint8_t len)
{
    uint8_t dataFrame[APTERYX_MAX_FRAME_LEN];
    uint8_t frameLen = MAC_FRAME_HDR_LEN + DATA_FRAME_HDR_LEN + len;
    uint8_t* pDataHdr = &dataFrame[MAC_FRAME_OFFSET_PAYLOAD];
    uint16_t txChannel = transTestChannel;
    
    if(len > DATA_FRAME_MAX_LEN)
    {
        APTX_DEBUG("invalid data len\n");
        return APTX_ERR;
    }
    
    memset(dataFrame, 0, sizeof(dataFrame));

    //fill MAC header
    aptx_mac_test_fill_frame_header(dataFrame, MAC_FRAME_TYPE_DATA, dstAddr);

    //fill DATA frame header
    if(dstAddr != MAC_BCST_ADDR)
        pDataHdr[DATA_FRAME_HDR_OFFSET_FLAG] |= DATA_FLAG_ACK_REQUEST;
    DATA_FRAME_SET_GROUP_FN(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO], 1);
    DATA_FRAME_SET_GROUP_IDX(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO], 0);

    memcpy(&dataFrame[DATA_FRMAE_PAYLOAD_OFFSET], data, len);

    transTxTargetAddr = dstAddr;
    transTxLastSeq = frameSeqNo;
    
    PUT_BE_32(&dataFrame[MAC_FRAME_HDR_OFFSET_SeqNo], frameSeqNo);
    frameSeqNo++;

    platform_rf_tx_frame(txChannel, dataFrame, frameLen, NULL);
    
    return APTX_NO_ERR;
}

void transactionTxRecv(uint32_t timeStamp, 
                                    uint16_t channel, 
                                    int8_t rssi, 
                                    uint32_t freq, 
                                    uint8_t* pFrame, 
                                    uint8_t frameLen)
{
    uint8_t rxFrameType = MAC_FRAME_GET_TYPE(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]);

    if(rxFrameType == MAC_FRAME_TYPE_ACK)
    {
        uint32_t now = platform_get_tu();
        uint8_t* pAck = &pFrame[MAC_FRAME_OFFSET_PAYLOAD];
        uint32_t ackSeq = LOAD_BE_32(&pAck[ACK_FRAME_OFFSET_ACK_NO]);
        uint32_t srcAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]);

        if((srcAddr == transTxTargetAddr) && (ackSeq == transTxLastSeq))
        {
            transTxAckTime = now;
            transTxAckReceived = 1;
        }
    }
}

void startTransactionTx(uint32_t targetAddr, uint32_t testCount)
{
#define TEST_DATA_LEN       16
#define TEST_TX_INTERVAL    5 //ms
    uint16_t txChannel = transTestChannel;
    uint8_t testData[TEST_DATA_LEN];
    uint8_t testPattern = 0;
    int i;
    uint32_t lastTxTu = 0;
    uint8_t state = 0;
    uint32_t now = 0;
    uint32_t lastAckTu = 0;

    transTxAckReceived = 0;
    transRadioSetup(transactionTxRecv, txChannel);

    lastTxTu = platform_get_tu();
    lastAckTu = platform_get_tu();
    while(testCount)
    {        
        if(state == 0) //tx
        {
            now = platform_get_tu();
            
            if(PLATFORM_TU_TO_MS(now - lastAckTu) >= TEST_TX_INTERVAL)
            {
                for(i = 0; i < TEST_DATA_LEN; i++)
                {
                    testData[i] = testPattern++;
                }

                PLATFORM_PRINTF("Sending %08x --> ", transTxLastSeq);
                
                transTxAckReceived = 0;
                lastTxTu = platform_get_tu();
                aptx_mac_test_send_data(targetAddr, testData, TEST_DATA_LEN);
                platform_rf_start_rx(txChannel);
                
                state = 1;
            }
        }
        else //waiting ack
        {
            now = platform_get_tu();
            
            if(transTxAckReceived)
            {
                uint32_t transTime = transTxAckTime - lastTxTu;
                
                PLATFORM_PRINTF("Acked %08x in %d us\n", transTxLastSeq, PLATFORM_TU_TO_US(transTime));
                state = 0;

                lastAckTu = platform_get_tu();
                testCount--;
            }

            if((now - lastTxTu) >= PLATFORM_MS_TO_TU(3000))
            {
                PLATFORM_PRINTF("Target no response\n");
                break;
            }
        }
        
    }
}

void command_testTransaction(struct command_format *format)
{
    if(format->paramNum < 1)
        goto help;

    myDevAddr = platform_get_device_addr();
    transTestChannel = system_config_get_channel();

    if((0 == strcmp(format->params[0], "tx")) && (format->paramNum >= 2))
    {
        unsigned long targetAddr = 0;
        uint32_t testNum = 0;

        if(0 > hex_str_to_num(format->params[1], &targetAddr))
        {
            PLATFORM_PRINTF("Invalid target address (hex)\n");
            goto help;
        }

        if((format->paramNum >= 3) && (0 > decStrToNum(format->params[2], &testNum)))
        {
            PLATFORM_PRINTF("Invalid test number\n");
            goto help;
        }

        if(testNum == 0)
            testNum = 1;

        PLATFORM_PRINTF("Start transaction sender: target %08lX, %lu transactions\n",
                        targetAddr, (unsigned long)testNum);
        startTransactionTx((uint32_t)targetAddr, testNum);
    }
    else if(0 == strcmp(format->params[0], "rx"))
    {
        uint32_t ackDelay = 0;

        if(format->paramNum >= 2)
        {
            if((0 > decStrToNum(format->params[1], &ackDelay)) || (ackDelay < TRANS_RX_ACK_DELAY_MIN_US))
            {
                PLATFORM_PRINTF("Invalid ack delay (decimal us, min %u)\n", (unsigned)TRANS_RX_ACK_DELAY_MIN_US);
                goto help;
            }

            transRxAckDelay = ackDelay;
        }

        PLATFORM_PRINTF("Start transaction receiver: ack delay %lu us (%lu tu)\n",
                        (unsigned long)transRxAckDelay, (unsigned long)PLATFORM_US_TO_TU(transRxAckDelay));
        startTransactionRx(10);
    }
    else
        goto help;

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   trans tx <target_addr> [test_num]   (addr hex without 0x, test_num decimal)\n");
    PLATFORM_PRINTF("   trans rx [ack_delay_us]             (decimal, min and default 100, 100 us steps)\n");
}

