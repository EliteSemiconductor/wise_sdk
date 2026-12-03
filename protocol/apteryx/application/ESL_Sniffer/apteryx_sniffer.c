#include "apteryx_sniffer.h"

#include "apteryx.h"

#define SHOW_FLAG_DUMP_PACKET       0x00000001
#define SHOW_FLAG_BEACON            0x00000002
#define SHOW_FLAG_SUB_BEACON        0x00000004
#define SHOW_FLAG_INDICATOR         0x00000008
#define SHOW_FLAG_DATA              0x00000010
#define SHOW_FLAG_ACK               0x00000020
#define SHOW_FLAG_SIMPLE            0x00000040
#define SHOW_FLAG_COMPACT           0x00000080  /* one line per frame; wins over SIMPLE */

#define SNIFFER_FLAG_RX_ON          0x00000001

uint16_t snifferCh = 0;
uint32_t showFlag = SHOW_FLAG_BEACON | SHOW_FLAG_DATA | SHOW_FLAG_ACK;
uint8_t snifferFlag = 0;
uint32_t filterAddr = 0;


CREATE_FRAME_QUEUE(sniffer_rx, 64);

void aptx_sniffer_status();

void snifferProcessFrame(void* pData);
void dumpFrameInfo(uint32_t timeStamp, int8_t rssi, uint8_t* frame, uint8_t length);

void snifferProcessFrame(void* pData)
{
    ST_FRAME_T recvFrame;
    
    if(aptx_frame_queue_query(FRAME_QUEUE_REF(sniffer_rx)))
    {
        if(APTX_NO_ERR == aptx_frame_queue_pop(FRAME_QUEUE_REF(sniffer_rx), recvFrame.buffer, &recvFrame.frameMeta))
        {
            //PLATFORM_PRINTF("rx %d %08x\n", recvFrame.frameMeta.frameLen, recvFrame.frameMeta.timestamp);
            dumpFrameInfo(recvFrame.frameMeta.timestamp, recvFrame.frameMeta.rssi, recvFrame.buffer, recvFrame.frameMeta.frameLen);
        }
    }
}

void aptx_sniffer_show_info()
{
    printf("\n");
    printf("\n");
    printf("========================================\n");
    printf("ESMT Apteryx Sniffer V0.00\n");
    printf("Built@ %s %s\n", __DATE__, __TIME__);
    printf("========================================\n");
    fflush(stdout);
}


int32_t aptx_sniffer_init()
{
    int32_t taskId;

    /* Same persistent configuration as the AP (system_config in flash): the
     * working channel survives a reset; "channel <n>" + "save" changes it. */
    if(APTX_NO_ERR != platform_storage_init())
    {
        PLATFORM_PRINTF("Sniffer storage failed\n");
        return APTX_ERR;
    }

    if(APTX_NO_ERR != platform_rf_init())
    {
        PLATFORM_PRINTF("Sniffer RF failed\n");
        return APTX_ERR;
    }

    system_config_init();
    snifferCh = system_config_get_channel();
    
    platform_rf_set_rx_callback(aptx_sniffer_frame_receive);
    platform_rf_stop_rx();

    taskId = platform_task_create(snifferProcessFrame, NULL, "sniffer", E_PLATFORM_TASK_PRI_HIGH);
    if(taskId != PLATFORM_INVALID_INDEX)
        platform_task_set_active(taskId);

    aptx_sniffer_show_info();
    
    return APTX_NO_ERR;
}

void aptx_sniffer_start()
{
    PLATFORM_PRINTF("Sniffer Start on channel %d\n", snifferCh);

    snifferFlag |= SNIFFER_FLAG_RX_ON;
    platform_rf_start_rx(snifferCh);
}

void aptx_sniffer_stop()
{
    PLATFORM_PRINTF("Sniffer off\n", snifferCh);

    snifferFlag &= ~SNIFFER_FLAG_RX_ON;
    platform_rf_stop_rx();
}

void aptx_sniffer_set_channel(uint16_t chNum)
{
    int32_t status;
    uint32_t freq;

    if(APTX_NO_ERR != platform_rf_get_frequence(chNum, &freq))
    {
        PLATFORM_PRINTF("invalid channel number\n");
        return;
    }
    
    PLATFORM_PRINTF("set channel to %d freq=%d (\"save\" keeps it across resets)\n", chNum, freq);

    snifferCh = chNum;
    system_config_set_channel((uint8_t)chNum);
    if(snifferFlag & SNIFFER_FLAG_RX_ON)
    {
        platform_rf_stop_rx();
        aptx_sniffer_start();
    }
}

uint16_t aptx_sniffer_get_channel()
{
    return snifferCh;
}

void aptx_sniffer_set_filter_addr(uint32_t addr)
{
    filterAddr = addr;
}

uint32_t aptx_sniffer_get_filter_addr()
{
    return filterAddr;
}

void aptx_sniffer_frame_receive(uint32_t timeStamp, uint16_t channel, int8_t rssi, uint32_t freq, uint8_t* pFrame, uint8_t frameLen)
{
    ST_FRAME_META_T meta = {0};
    
    if(filterAddr != 0)
    {
        uint32_t srcAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]);
        uint32_t dstAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr]);

        if((dstAddr != 0xffffffff) && (dstAddr != filterAddr) && (srcAddr != filterAddr))
            return;
    }

    //PLATFORM_PRINTF("%08x %08x\n", wise_timestamp(), platform_get_tu());
    //meta.timestamp = wise_timestamp();
    meta.timestamp = platform_get_tu();
    meta.channel = channel;
    meta.rssi = rssi;
    meta.frequency = freq;
    meta.frameLen = frameLen;
    meta.rxLatency = MAC_FRAME_GET_RF_ATTR(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]);

    //PLATFORM_PRINTF("-> %08x\n", meta.timestamp);
    aptx_frame_queue_push(FRAME_QUEUE_REF(sniffer_rx), pFrame, frameLen, meta);
}

void aptx_sniffer_status()
{
    printf("\nLog:\n");
    printf("    dump packet: %s\n", (showFlag & SHOW_FLAG_DUMP_PACKET) ? "on" : "off");
    printf("    beacon:      %s\n", (showFlag & SHOW_FLAG_BEACON) ? "on" : "off");
    printf("    sub beacon:  %s\n", (showFlag & SHOW_FLAG_SUB_BEACON) ? "on" : "off");
    printf("    indicator:   %s\n", (showFlag & SHOW_FLAG_INDICATOR) ? "on" : "off");
    printf("    data:        %s\n", (showFlag & SHOW_FLAG_DATA) ? "on" : "off");
    printf("    ack:         %s\n", (showFlag & SHOW_FLAG_ACK) ? "on" : "off");
    printf("    log mode:    %s\n", (showFlag & SHOW_FLAG_COMPACT) ? "compact" : (showFlag & SHOW_FLAG_SIMPLE) ? "simple" : "full");

    printf("\n");
}

void sniffer_show_beacon(uint8_t on)
{
    if(on == 0)
        showFlag &= ~SHOW_FLAG_BEACON;
    else
        showFlag |= SHOW_FLAG_BEACON;
}

void sniffer_show_subbeacon(uint8_t on)
{
    if(on == 0)
        showFlag &= ~SHOW_FLAG_SUB_BEACON;
    else
    {
        showFlag |= SHOW_FLAG_SUB_BEACON;
        showFlag |= SHOW_FLAG_BEACON;
    }
}

void sniffer_show_packet(uint8_t on)
{
    if(on == 0)
        showFlag &= ~SHOW_FLAG_DUMP_PACKET;
    else
        showFlag |= SHOW_FLAG_DUMP_PACKET;
}

void sniffer_show_indicator(uint8_t on)
{
    if(on == 0)
        showFlag &= ~SHOW_FLAG_INDICATOR;
    else
        showFlag |= SHOW_FLAG_INDICATOR;
}

void sniffer_show_data(uint8_t on)
{
    if(on == 0)
        showFlag &= ~SHOW_FLAG_DATA;
    else
        showFlag |= SHOW_FLAG_DATA;
}

void sniffer_show_ack(uint8_t on)
{
    if(on == 0)
        showFlag &= ~SHOW_FLAG_ACK;
    else
        showFlag |= SHOW_FLAG_ACK;
}

void sniffer_show_simple(uint8_t on)
{
    if(on == 0)
        showFlag &= ~SHOW_FLAG_SIMPLE;
    else
        showFlag |= SHOW_FLAG_SIMPLE;
}

/* Compact log: one line per frame, short addresses, no blank lines. Meant for
 * dense traffic (19 data frames per DL slot) where the full and simple formats
 * overrun the UART and the frame queue (FQ OVF). */
void sniffer_show_compact(uint8_t on)
{
    if(on == 0)
        showFlag &= ~SHOW_FLAG_COMPACT;
    else
        showFlag |= SHOW_FLAG_COMPACT;
}

/* [tu] B#<n> dl<slots> <rssi>          beacon (index 0)
 * [tu] I<slot> <rssi>                  time indicator
 * [tu] D <src>><dst> #<seq> s<slot> <rssi> [A]   data, A = ACK requested
 * [tu] A <src>><dst> #<ackno> t<tu> <rssi>       ACK, t = time since its data frame
 * Addresses are the low 16 bits. */
static void print_compact_line(const char* type, uint8_t* pFrame, uint32_t timeStamp, int8_t rssi, const char* tail)
{
    printf("[%d.%04d] %s %04X>%04X %s %d\n", timeStamp / 10000, timeStamp % 10000, type,
           (unsigned)(LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]) & 0xffff),
           (unsigned)(LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr]) & 0xffff), tail, rssi);
}

void dump_frame(uint32_t timeStamp, uint8_t* frame, uint8_t length)
{
    printf("==============================================================\n");
    printf("[%d.%04d] Rx\n", timeStamp/10000, timeStamp%10000);
    PLATFORM_DUMP_BUFFER(frame, length);
}

void print_frame_header_info(uint8_t* pFrame, uint32_t timestamp, int8_t rssi)
{
    uint8_t* frameTypeStr[] = {"[B]", "[D]", "[A]", "[I]"};
    uint8_t frameType = MAC_FRAME_GET_TYPE(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]);
    
    //print_current_time();
    printf("[%d.%04d] rssi=%d\n", timestamp / 10000, timestamp % 10000, rssi);

    if(!(showFlag & SHOW_FLAG_SIMPLE))
    {
        printf("    %s %08X >> %08X\n", frameTypeStr[frameType], 
                                    LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]),
                                    LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr]));
        printf("        seq: %d\n", LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SeqNo]));
    }
    else
    {
        if(frameType == MAC_FRAME_TYPE_DATA)
        {
            printf("    %s %08X >> %08X\n", frameTypeStr[frameType], 
                                    LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]),
                                    LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr]));
            printf("        seq: %d\n", LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SeqNo]));
        }
        else if(frameType == MAC_FRAME_TYPE_ACK)
        {
            printf("    %s %08X >> %08X\n", frameTypeStr[frameType], 
                                    LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]),
                                    LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr]));
        }
        else if(frameType == MAC_FRAME_TYPE_INDICATOR)
        {
            
            printf("    %s %d\n", frameTypeStr[frameType], pFrame[MAC_FRAME_OFFSET_PAYLOAD]);
        }
        else
        {
            printf("    %s %08X\n", frameTypeStr[frameType], 
                                    LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]));
        }
    }
}


void print_data_packet(uint8_t* pData, uint8_t len)
{
    int8_t* NWK_TYPE_STR[4] =
    {
        "JOIN_REQEST",
        "JOIN_RESP",
        "SINGLE_DATA",
        "MULTI_FRAG"
    };
    
    if(len)
    {
        uint8_t* pNwkHdr = pData;
        
        printf("\n        [NWK]\n");
        printf("        type: ");

        if((pNwkHdr[0] > 0) && (pNwkHdr[0] <= 4))
        {
            printf("%s\n", NWK_TYPE_STR[pNwkHdr[0]-1]);

            switch(pNwkHdr[0])
            {
                case 1:
                break;

                case 2:
                break;

                case 3:
                break;

                case 4:
                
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

                    printf("        trans ID: %d\n", pNwkHdr[NWK_SEG_DATA_OFFSET_TRANS_ID]);
                    printf("        seg: %d/%d\n", LOAD_BE_16(&pNwkHdr[NWK_SEG_DATA_OFFSET_CUR_SEG]), LOAD_BE_16(&pNwkHdr[NWK_SEG_DATA_OFFSET_TOTAL_NUM]));
                break;
            }
        }
        else
            printf("Unknown\n");
    }
}

void dumpFrameInfo(uint32_t timeStamp, int8_t rssi, uint8_t* frame, uint8_t length)
{
    uint8_t frameType = MAC_FRAME_GET_TYPE(frame[MAC_FRAME_HDR_OFFSET_FrameType]);
    static uint32_t prevBcnTime = 0;
    static uint32_t prevBcnNo = 0;
    static uint32_t prevSubBcnTime = 0;
    static uint32_t prevIndiTime = 0;
    static uint8_t preSlotIdx = 0;
    static int8_t latestDLNum = -1;
    static uint32_t latestSlotMap[30];
    static uint32_t prevDataSeq = 0;
    static uint32_t prevDataTime = 0;
    /* An ACK belongs to the last data frame we saw only if it follows within
     * one transaction (ACK timeout 21 ms + RX latency + margin). A retransmission
     * keeps the sequence number, so when the sniffer misses the retried data
     * frame the ACK still matches prevDataSeq but may be a whole round later:
     * print "t?" instead of a misleading delay. */
    #define SNIFFER_ACK_MATCH_MAX_TU   PLATFORM_MS_TO_TU(60)
        
    if(!frame || (length == 0))
    {
        printf("[%d.%04d] Empty frame\n", timeStamp/10000, timeStamp%10000);
        return;
    }
    
    if(frameType > 3)
    {
        printf("Invalid frame type\n");
        PLATFORM_DUMP_BUFFER(frame, length);
        return;
    }
    
    if(frameType == MAC_FRAME_TYPE_BEACON)
    {
        uint32_t bcnNo = 0;
        uint8_t bcnIndex = 0;
        uint8_t* pBeacon = &frame[MAC_FRAME_OFFSET_PAYLOAD];
        uint8_t dlNum = 0;
        uint8_t* pSlotMap = &frame[MAC_FRAME_OFFSET_PAYLOAD+BCN_FRAME_OFFSET_SLOT_MAP];
        int i;
                                 
        bcnNo = (pBeacon[BCN_FRAME_OFFSET_COUNTER] << 16) | (pBeacon[BCN_FRAME_OFFSET_COUNTER+1] << 8) | (pBeacon[BCN_FRAME_OFFSET_COUNTER+2]);
        bcnIndex = pBeacon[BCN_FRAME_OFFSET_BCN_INFO] & BCN_INFO_BCN_IDX_BIT_MASK;
        dlNum = pBeacon[BCN_FRAME_OFFSET_SLOT_INFO] & BCN_DL_SLOT_NUM_BIT_MASK;

        latestDLNum = dlNum;
        if(dlNum)
        {
            memcpy(latestSlotMap, pSlotMap, sizeof(uint32_t) * dlNum);
        }

        if((showFlag & SHOW_FLAG_BEACON) && (bcnIndex == 0))
        {
            if(showFlag & SHOW_FLAG_COMPACT)
            {
                printf("[%d.%04d] B#%d dl%d %d\n", timeStamp / 10000, timeStamp % 10000, bcnNo, dlNum, rssi);
            }
            else
            {
                uint8_t* pSlotPtr = pSlotMap;

                if(showFlag & SHOW_FLAG_DUMP_PACKET)
                {
                    dump_frame(timeStamp, frame, length);
                }
            
                print_frame_header_info(frame, timeStamp, rssi);
                printf("        beacon: %d-%d\n", bcnNo, bcnIndex);
                
                if(!(showFlag & SHOW_FLAG_SIMPLE))
                {
                    if(bcnIndex == 0)
                    {
                        printf("        dl/ul: %d-%d\n", dlNum, 30 - dlNum);
                        printf("        Interval = %d\n", timeStamp - prevBcnTime);
                        
                        if(bcnNo != (prevBcnNo+1))
                            printf("        beacon lost: %d\n", bcnNo - (prevBcnNo+1));

                        
                    }
                }

                if(dlNum > 0)
                {
                    printf("        Slot:\n");
                    for(i = 0; i < dlNum; i++)
                    {
                        if((i % 6) == 0)
                            printf("        | ");
                        printf("%08x | ", LOAD_BE_32(pSlotPtr));
                        if((i % 6) == 5)
                            printf("\n");

                        pSlotPtr += 4;
                    }

                    printf("\n");
                }

                printf("\n");
            }
        }
        
        if(bcnIndex == 0)
        {
            prevBcnNo = bcnNo;
            prevBcnTime = timeStamp;
            prevIndiTime = timeStamp;
        }
        else
        {
            if(!(showFlag & (SHOW_FLAG_SIMPLE | SHOW_FLAG_COMPACT)))
            {
                if(showFlag & SHOW_FLAG_SUB_BEACON)
                {
                    if(showFlag & SHOW_FLAG_DUMP_PACKET)
                    {
                        dump_frame(timeStamp, frame, length);
                    }
                    
                    print_frame_header_info(frame, timeStamp, rssi);
                    printf("        beacon: %d-%d\n", bcnNo, bcnIndex);
                    printf("        Interval = %d\n", timeStamp - prevSubBcnTime);

                    printf("\n");
                }
            }
        }

        prevSubBcnTime = timeStamp;

        
    }
    else if(frameType == MAC_FRAME_TYPE_INDICATOR)
    {
        uint8_t* pIndicator = &frame[MAC_FRAME_OFFSET_PAYLOAD];
        
        if((showFlag & SHOW_FLAG_INDICATOR) && (showFlag & SHOW_FLAG_COMPACT))
        {
            printf("[%d.%04d] I%d %d\n", timeStamp / 10000, timeStamp % 10000, pIndicator[0], rssi);
        }
        else if(showFlag & SHOW_FLAG_INDICATOR)
        {
            if(showFlag & SHOW_FLAG_DUMP_PACKET)
            {
                dump_frame(timeStamp, frame, length);
            }

            print_frame_header_info(frame, timeStamp, rssi);

            if(!(showFlag & SHOW_FLAG_SIMPLE))
            {
                printf("        Slot index = %d\n", pIndicator[0]);
                
                if(pIndicator[0] != (preSlotIdx+1))
                    printf("        Slot lost: %d\n", preSlotIdx + 1);
                else
                    printf("        Interval = %d\n", timeStamp - prevIndiTime);

                printf("\n");
            }
        }
        
        prevIndiTime = timeStamp;
        preSlotIdx = pIndicator[0];
        if(preSlotIdx == 31)
            preSlotIdx = 0;
    }
    else if(frameType== MAC_FRAME_TYPE_DATA)
    {
        uint8_t* pData = &frame[DATA_FRMAE_PAYLOAD_OFFSET];
        uint8_t transIndex = 0;
        uint8_t isUL = 0;
        uint32_t timeOffset = timeStamp - prevIndiTime;
        uint32_t transOffset = 30;
        uint8_t inSpec = 1;
        uint8_t* pDataHdr = &frame[MAC_FRAME_OFFSET_PAYLOAD];

        prevDataSeq = LOAD_BE_32(&frame[MAC_FRAME_HDR_OFFSET_SeqNo]);
        prevDataTime = timeStamp;
        
        if(preSlotIdx > latestDLNum)
            isUL = 1;
        else
            isUL = 0;

        if((timeOffset < PLATFORM_MS_TO_TU(MAC_SLOT_TRANS_START_OFFSET)) || (timeOffset > (2200)))
            inSpec = 0;
        
        while(transOffset < timeOffset)
        {
            transIndex++;
            transOffset += PLATFORM_MS_TO_TU(MAC_SLOT_TRANSACTION_UNIT);
        }
        
        if((showFlag & SHOW_FLAG_DATA) && (showFlag & SHOW_FLAG_COMPACT))
        {
            char tail[24];

            snprintf(tail, sizeof(tail), "#%u s%d%s", (unsigned)prevDataSeq, preSlotIdx,
                     (pDataHdr[DATA_FRAME_HDR_OFFSET_FLAG] & DATA_FLAG_ACK_REQUEST) ? " A" : "");
            print_compact_line("D", frame, timeStamp, rssi, tail);
        }
        else if(showFlag & SHOW_FLAG_DATA)
        {
            if(showFlag & SHOW_FLAG_DUMP_PACKET)
            {
                dump_frame(timeStamp, frame, length);
            }

            print_frame_header_info(frame, timeStamp, rssi);

            if(!(showFlag & SHOW_FLAG_SIMPLE))
            {
                
                printf("        Slot type = %s\n", isUL? "UL":"DL");
                printf("        Offset = %lu\n", timeOffset);
                printf("        Trans index = %d\n", transIndex - 1);
                printf("        Trans interval = %d-%d\n", transOffset-PLATFORM_MS_TO_TU(MAC_SLOT_TRANSACTION_UNIT), transOffset);
                printf("        In spec = %s\n", inSpec? "yes":"no");
                printf("        Group ACK = %d/%d\n", DATA_FRAME_GET_GROUP_IDX(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO]), DATA_FRAME_GET_GROUP_FN(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO]));
                printf("        ACK req = %d\n", pDataHdr[DATA_FRAME_HDR_OFFSET_FLAG] & DATA_FLAG_ACK_REQUEST);
                
                print_data_packet(pData, length - MAC_FRAME_HDR_LEN);
            }
            else
            {
                printf("        Slot index = %d\n", preSlotIdx);
                printf("        Group ACK = %d/%d\n", DATA_FRAME_GET_GROUP_IDX(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO]), DATA_FRAME_GET_GROUP_FN(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO]));
                printf("        ACK req = %d\n", pDataHdr[DATA_FRAME_HDR_OFFSET_FLAG] & DATA_FLAG_ACK_REQUEST);
            }
            
            printf("\n");
        }
    }
    else if(frameType == MAC_FRAME_TYPE_ACK)
    { 
        uint8_t* pAck = &frame[MAC_FRAME_OFFSET_PAYLOAD];
        uint32_t ackNo = LOAD_BE_32(&pAck[0]);
        
        if((showFlag & SHOW_FLAG_ACK) && (showFlag & SHOW_FLAG_COMPACT))
        {
            char tail[24];

            if((prevDataSeq == ackNo) && ((timeStamp - prevDataTime) <= SNIFFER_ACK_MATCH_MAX_TU))
                snprintf(tail, sizeof(tail), "#%u t%u", (unsigned)ackNo, (unsigned)(timeStamp - prevDataTime));
            else if(prevDataSeq == ackNo)
                snprintf(tail, sizeof(tail), "#%u t?", (unsigned)ackNo);    /* data frame (a retry) not captured */
            else
                snprintf(tail, sizeof(tail), "#%u", (unsigned)ackNo);
            print_compact_line("A", frame, timeStamp, rssi, tail);
        }
        else if(showFlag & SHOW_FLAG_ACK)
        {
            if(showFlag & SHOW_FLAG_DUMP_PACKET)
            {
                dump_frame(timeStamp, frame, length);
            }

            print_frame_header_info(frame, timeStamp, rssi);
            printf("        Ack No = %d\n", ackNo);
            if(prevDataSeq == ackNo)
            {
                uint32_t timeDiff = timeStamp - prevDataTime;

                if(timeDiff <= SNIFFER_ACK_MATCH_MAX_TU)
                    printf("        Trans time = %d\n", timeDiff);
                else
                    printf("        Trans time = ? (data frame not captured)\n");
            }
            printf("\n");
        }
    }
}

