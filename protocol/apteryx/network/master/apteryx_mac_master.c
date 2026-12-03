#include <stdlib.h>

#include "apteryx.h"

#ifdef APTERYX_MODE_MASTER


#if 0
#include "apteryx_mac_format.h"
#include "apteryx_mac_master.h"
//#include "common_util.h"
//#include "apteryx_scheduler.h"
#include "apteryx_mac.h"
#include "apteryx_event.h"
#include "apteryx_mac_master_dl_mgr.h"
#endif

//#define ENABLE_GROUP_ACK //not finished implementation yet.

typedef struct
{
    uint8_t slotIndex;
    int8_t bcnSchId;
    int8_t subBcnSchId;
    int8_t idrSchId;
    int8_t bcnIndex;
    uint8_t roundSkip; //[0:3] active RS mode, [4:7] reqest RS mode
    uint8_t dlSlotNum;
    uint32_t dlSlotMap[MAC_DATA_SLOT_NUM_PER_ROUND];
    uint32_t bcnCounter;
    
    uint8_t frameBuffer[APTERYX_MAX_FRAME_LEN];

    uint8_t bcnDataLen;
    uint8_t beaconBuffer[APTERYX_MAX_FRAME_LEN];
    uint8_t indicatorBuffer[MAC_FRAME_HDR_LEN+IND_FRAME_LENGTH];
} ST_APTX_MAC_MASTER_T;

typedef struct
{
    uint32_t devAddr;
    uint32_t dlStartTime;
    uint8_t slotIndex;
    uint8_t dlCount;
    uint8_t maxTransCount;
    int8_t procIndex;           /* platform task id, PLATFORM_INVALID_INDEX when none */
    uint8_t rxLatency;
    uint32_t rxStartTime;
    uint8_t exitCode;           /* E_MAC_DL_EXIT_T: why the slot ended */
} ST_DL_PROCESS_INFO_T;

/* E_MAC_DL_EXIT_T names for the per-slot summary line */
static const char* const dlExitName[] = {"count", "time", "abort", "timeout", "empty", "error"};


// Local functions
static void masterBeaconProc(void* pData);
static void masterSubBeaconProc(void* pData);
static void masterIndicatorProc(void* pData);
static void masterSendBeacon();
static void masterSendSubBeacon();
static void masterSendIndicator(uint8_t index);
static uint8_t masterCreateBeaconPayload(uint8_t* buffer);
static void masterPlanDownlinkSlots();
static void masterDownlinkProc(void* data);
#ifdef  ENABLE_GROUP_ACK
static void processGroupACKDLProc(void* pData);
#endif

// External functions
extern void aptx_mac_fill_frame_header(uint8_t* pFrame, uint8_t type, uint32_t dstAddr);
extern int aptx_mac_send_frame(uint8_t* pFrame, uint8_t frameLen, E_MAC_CSMA_MODE_T csmaMode);
extern void aptx_mac_frame_receive(uint32_t timeStamp, uint16_t channel, int8_t rssi, uint32_t freq, uint8_t* pFrame, uint8_t frameLen);
extern int aptx_nwk_process_rx(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);


// Local variables
static ST_APTX_MAC_MASTER_T stMACMaster;
static uint8_t bcnLogOn = 1;    //print "b:<n>" / "B:<n> *" for every beacon sent (CLI "bcninfo")


int aptx_mac_master_init()
{
    uint32_t now = 0;

    memset(&stMACMaster, 0, sizeof(stMACMaster));

    stMACMaster.slotIndex = 1; //for indicator
    stMACMaster.bcnSchId = PLATFORM_INVALID_INDEX;
    stMACMaster.idrSchId = PLATFORM_INVALID_INDEX;
    stMACMaster.subBcnSchId = PLATFORM_INVALID_INDEX;
    
    stMACMaster.roundSkip = (BCN_ROUND_SKIP_NoSkipping << 4) | BCN_ROUND_SKIP_NoSkipping; //default no skipping

    aptx_mac_dl_init();
    
    return APTX_NO_ERR;
}

int aptx_mac_master_activate(uint8_t on)
{    
    if(on)
    {
        platform_rf_start_rx(aptx_mac_get_channel());
        stMACMaster.bcnSchId = platform_schlr_add_periodical(PLATFORM_MS_TO_TU(MAC_BEACON_INTERVAL), 
                                                                masterBeaconProc, 
                                                                NULL);

        if(stMACMaster.bcnSchId == PLATFORM_INVALID_INDEX)
        {
            PLATFORM_PRINTF("failed to activate master\n");
        }
    }
    else
    {
        if(stMACMaster.subBcnSchId != PLATFORM_INVALID_INDEX)
        {
            platform_schlr_remove(stMACMaster.subBcnSchId);
            stMACMaster.subBcnSchId = PLATFORM_INVALID_INDEX;
        }

        if(stMACMaster.idrSchId != PLATFORM_INVALID_INDEX)
        {
            platform_schlr_remove(stMACMaster.idrSchId);
            stMACMaster.idrSchId = PLATFORM_INVALID_INDEX;
        }

        if(stMACMaster.bcnSchId != PLATFORM_INVALID_INDEX)
        {
            platform_schlr_remove(stMACMaster.bcnSchId);
            stMACMaster.bcnSchId = PLATFORM_INVALID_INDEX;
        }
    }
}


static uint8_t masterCreateBeaconPayload(uint8_t* buffer)
{
    uint8_t dataLen = 0;
    uint8_t activeRSmode = stMACMaster.roundSkip & 0xf;

    buffer[BCN_FRAME_OFFSET_COUNTER] = (stMACMaster.bcnCounter >> 16) & 0xff;
    buffer[BCN_FRAME_OFFSET_COUNTER+1] = (stMACMaster.bcnCounter >> 8) & 0xff;
    buffer[BCN_FRAME_OFFSET_COUNTER+2] = stMACMaster.bcnCounter & 0xff;

    buffer[BCN_FRAME_OFFSET_BCN_INFO] = (stMACMaster.bcnIndex & BCN_INFO_BCN_IDX_BIT_MASK) << BCN_INFO_BCN_IDX_BIT_SHIFT;

    buffer[BCN_FRAME_OFFSET_SLOT_INFO] = 0;
    buffer[BCN_FRAME_OFFSET_SLOT_INFO] |= ((activeRSmode & BCN_RUOND_SKIP_BIT_MASK) << BCN_RUOND_SKIP_BIT_SHIFT);
    buffer[BCN_FRAME_OFFSET_SLOT_INFO] |= ((stMACMaster.dlSlotNum & BCN_DL_SLOT_NUM_BIT_MASK) << BCN_DL_SLOT_NUM_BIT_SHIFT);

    buffer[BCN_FRAME_OFFSET_UTC] = 0; //fill UTC

    
    if(stMACMaster.dlSlotNum)
    { 
        int i;
        uint8_t* pSlotMap = (uint8_t*)&buffer[BCN_FRAME_OFFSET_SLOT_MAP];

        for(i = 0; i < stMACMaster.dlSlotNum; i++)
        {
            PUT_BE_32(pSlotMap, stMACMaster.dlSlotMap[i]);
            pSlotMap += 4;
        }
    }
    
    return (9 + sizeof(uint32_t) * stMACMaster.dlSlotNum);
}


static void masterSendSubBeacon()
{
    uint8_t* pFrame = &stMACMaster.beaconBuffer[0];
    uint8_t* pBcnInfo = &pFrame[MAC_FRAME_OFFSET_PAYLOAD + BCN_FRAME_OFFSET_BCN_INFO];
    uint8_t frameLen = 0;
    
    *pBcnInfo = (*pBcnInfo & ~BCN_INFO_BCN_IDX_BIT_MASK) | (stMACMaster.bcnIndex & BCN_INFO_BCN_IDX_BIT_MASK);

    frameLen = MAC_FRAME_HDR_LEN + stMACMaster.bcnDataLen;
    aptx_mac_send_frame(pFrame, frameLen, aptx_mac_get_csma_mode());
}

static void masterSubBeaconProc(void* pData)
{
    stMACMaster.bcnIndex++;
    
    //APTX_INFO("B %d-%d\n", stMACMaster.bcnCounter, stMACMaster.bcnIndex);
    masterSendSubBeacon();

    if(stMACMaster.bcnIndex == (MAC_SLOT_BCN_NUMBER - 1))
    {
        platform_schlr_remove(stMACMaster.subBcnSchId);
        stMACMaster.subBcnSchId = PLATFORM_INVALID_INDEX;
    }
}

static void masterSendBeacon()
{
    uint8_t* pFrame = &stMACMaster.beaconBuffer[0];
    uint8_t frameLen = 0;

    memset(pFrame, 0, APTERYX_MAX_FRAME_LEN);

    stMACMaster.bcnIndex = 0;
    aptx_mac_fill_frame_header(pFrame, MAC_FRAME_TYPE_BEACON, MAC_BCST_ADDR);
    
    stMACMaster.bcnDataLen = masterCreateBeaconPayload(&pFrame[MAC_FRAME_OFFSET_PAYLOAD]); //header len not included

    frameLen = MAC_FRAME_HDR_LEN + stMACMaster.bcnDataLen;
    aptx_mac_send_frame(pFrame, frameLen, aptx_mac_get_csma_mode());
}

static void masterBeaconProc(void* pData)
{
    uint32_t now = platform_get_tu();
    uint8_t activeRSMode = stMACMaster.roundSkip & 0xf;
    uint8_t newRSMode = (stMACMaster.roundSkip >> 4) & 0xf;
    
    masterSendBeacon();
    aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_BCN_TIME, 0);
    
    stMACMaster.subBcnSchId = platform_schlr_add_periodical(PLATFORM_MS_TO_TU(MAC_SUB_BEACON_INTERVAL), 
                                                            masterSubBeaconProc, 
                                                            NULL);

    stMACMaster.slotIndex = 1;
    stMACMaster.idrSchId = platform_schlr_add_periodical(PLATFORM_MS_TO_TU(MAC_SLOT_INTERVAL), 
                                                        masterIndicatorProc, 
                                                        NULL);

    if((newRSMode != activeRSMode) &&
        (aptx_mac_is_key_bcn(stMACMaster.bcnCounter + 1, activeRSMode) && aptx_mac_is_key_bcn(stMACMaster.bcnCounter + 1, newRSMode)))
    {
        stMACMaster.roundSkip &= ~0x0f;
        stMACMaster.roundSkip |= newRSMode;
        
        aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_RS_MODE_CHANGED, 0);

        activeRSMode = newRSMode;
    }

    if(bcnLogOn)
    {
        if((activeRSMode != BCN_ROUND_SKIP_NoSkipping) && (aptx_mac_is_key_bcn(stMACMaster.bcnCounter, activeRSMode)))
            APTX_INFO("B:%d *\n", stMACMaster.bcnCounter);
        else
            APTX_INFO("b:%d\n", stMACMaster.bcnCounter);
    }

    stMACMaster.bcnCounter++;
}

static void masterSendIndicator(uint8_t index)
{
    uint8_t* pFrame = &stMACMaster.indicatorBuffer[0];
    uint8_t* pIndicator = &pFrame[MAC_FRAME_OFFSET_PAYLOAD];
    uint8_t frameLen = 0;
    
    memset(pFrame, 0, IND_FRAME_LENGTH);
    aptx_mac_fill_frame_header(pFrame, MAC_FRAME_TYPE_INDICATOR, MAC_BCST_ADDR);
    
    pIndicator[IND_FRAME_OFFSET_SLOT_INDEX] = index;

    frameLen = MAC_FRAME_HDR_LEN + IND_FRAME_LENGTH;
    aptx_mac_send_frame(pFrame, frameLen, aptx_mac_get_csma_mode());
}


static void dlFinished(ST_DL_PROCESS_INFO_T* dlInfo)
{
    const char* exitName = (dlInfo->exitCode < sizeof(dlExitName) / sizeof(dlExitName[0])) ? dlExitName[dlInfo->exitCode] : "?";

    /* One line per DL slot: ED, slot, transactions done / allowed, time used,
     * and why it ended (count = budget of transactions reached, time = the
     * 200 ms budget could not fit another one, abort = a transaction was still
     * waiting for its ACK at the budget end and is resent later, empty = nothing
     * queued, timeout/error = the transaction itself failed). */
    APTX_DEBUG("dl %08lx s%u %u/%u %lums %s\n", (unsigned long)dlInfo->devAddr, dlInfo->slotIndex,
               dlInfo->dlCount, dlInfo->maxTransCount,
               (unsigned long)PLATFORM_TU_TO_MS(platform_time_diff(dlInfo->dlStartTime, platform_get_tu())),
               exitName);

    aptx_mac_dl_set_slot_start(dlInfo->devAddr, 0);
    aptx_mac_dl_slot_end(dlInfo->slotIndex, dlInfo->devAddr, (E_MAC_DL_EXIT_T)dlInfo->exitCode);

    /*
    aptx_scheduler_set_polling(dlInfo->procIndex, 0);
    aptx_scheduler_remove_polling(dlInfo->procIndex);
    */
    platform_task_set_idle(dlInfo->procIndex);
    platform_task_remove(dlInfo->procIndex);
    
    free(dlInfo);
}

#ifdef ENABLE_GROUP_ACK
void processGroupACKDLProc(void* pData)
{
    ST_DL_PROCESS_INFO_T* info = (ST_DL_PROCESS_INFO_T*)pData;
    int reqNum = 0;
    E_MAC_TRANS_STS_T transResult;
    uint32_t now;
    
    if(!info)
    {
        APTX_DEBUG("BUG!! no dev info\n");
        return;
    }

    reqNum = aptx_mac_dl_get_req_num(info->devAddr);
    if(!reqNum)
        goto dl_finish;

    now = platform_get_tu();
    if(platform_time_diff(info->dlStartTime, now) > PLATFORM_MS_TO_TU(MAC_DL_MAX_TRANSACTION_TIME))
    {
        //should abort the last transfer
        aptx_mac_dl_abort_group(info->devAddr);
        APTX_DEBUG("#G\n");
        goto dl_finish;
    }

    transResult = aptx_mac_dl_process_group_req(info->devAddr);

    switch(transResult)
    {
        case E_MAC_TRANS_STS_WIATING_ACK:
        break;

        case E_MAC_TRANS_STS_GROUP_XFERING:
        break;

        case E_MAC_TRANS_STS_FINISHED:
            APTX_DEBUG("$G\n");
            goto dl_finish;
        break;

        case E_MAC_TRANS_STS_TIMEOUT:
            APTX_DEBUG("$TO\n");
            goto dl_finish;
        break;
        
        case E_MAC_TRANS_STS_ERROR:
        break;        
    }
    
    return;

dl_finish:
    dlFinished(info);
}
#endif

void processDownlinkProc(void* pData)
{
    ST_DL_PROCESS_INFO_T* info = (ST_DL_PROCESS_INFO_T*)pData;
    E_MAC_TRANS_STS_T transResult;
    uint32_t now;
    uint32_t latency = (PLATFORM_MS_TO_TU((uint32_t)info->rxLatency << 2));

    if(aptx_mac_dl_get_req_num(info->devAddr) == 0)
    {
        info->exitCode = E_MAC_DL_EXIT_EMPTY;
        goto dl_finish;
    }

    if((info->rxLatency != 0) && ((platform_get_tu() - info->rxStartTime) <= latency))
    {
        return;
    }
    
    transResult = aptx_mac_dl_transfer_one_req(info->devAddr);
    now = platform_get_tu();

    if(transResult == E_MAC_TRANS_STS_WIATING_ACK) //under transferring
    {
        if(platform_time_diff(info->dlStartTime, now) > PLATFORM_MS_TO_TU(MAC_DL_MAX_TRANSACTION_TIME))
        {
            //should abort the last transfer
            aptx_mac_dl_abort_transfer(info->devAddr);
            info->exitCode = E_MAC_DL_EXIT_ABORT;
            goto dl_finish;
        }
    }
    else if(transResult == E_MAC_TRANS_STS_FINISHED) //finished one request
    {
        uint32_t transEndTime;
        
        info->dlCount++;
        
        if(info->dlCount >= info->maxTransCount)
        {
            info->exitCode = E_MAC_DL_EXIT_COUNT;
            goto dl_finish;
        }

        transEndTime = now + (PLATFORM_MS_TO_TU((uint32_t)info->rxLatency << 2)) + PLATFORM_MS_TO_TU(MAC_SLOT_TRANSACTION_UNIT);
        if((platform_time_diff(info->dlStartTime, now) > PLATFORM_MS_TO_TU(MAC_DL_MAX_TRANSACTION_TIME)) ||
            (platform_time_diff(info->dlStartTime, transEndTime) > PLATFORM_MS_TO_TU(MAC_DL_MAX_TRANSACTION_TIME)))
        {
            info->exitCode = E_MAC_DL_EXIT_TIME;
            goto dl_finish;
        }

        info->rxStartTime = now;
    }
    else if((transResult == E_MAC_TRANS_STS_TIMEOUT) || (transResult == E_MAC_TRANS_STS_ERROR)) //timeout
    {
        info->exitCode = (transResult == E_MAC_TRANS_STS_TIMEOUT) ? E_MAC_DL_EXIT_TIMEOUT : E_MAC_DL_EXIT_ERROR;
        goto dl_finish;
    }
        
    return;
    
dl_finish:
    dlFinished(info);
}

static void masterDownlinkProc(void* data)
{
    uint8_t slotIndex = (uint8_t)data;
    uint32_t devAddr = stMACMaster.dlSlotMap[slotIndex - 1];
    uint32_t dlStartTime = 0;
    uint8_t dlCount = 0;
    uint8_t maxTransCount = (aptx_mac_get_csma_mode() == E_MAC_CSMA_OFF)? MAC_DL_MAX_TRANSACTION_NUM : MAC_DL_MAX_CSMA_TRANSACTION_NUM;
    ST_DL_PROCESS_INFO_T* dlInfo = malloc(sizeof(ST_DL_PROCESS_INFO_T));

    if(!dlInfo)
    {
        PLATFORM_PRINTF("%s: out of memory\n", __FUNCTION__);
        aptx_mac_dl_slot_end(slotIndex, devAddr, E_MAC_DL_EXIT_ERROR);    /* the slot is lost, but it still ends */
        return;
    }

    memset(dlInfo, 0, sizeof(ST_DL_PROCESS_INFO_T));
    dlInfo->exitCode = E_MAC_DL_EXIT_ERROR;
    //APTX_DEBUG("DL start %08X %d\n", devAddr, slotIndex);
    aptx_mac_dl_set_slot_start(devAddr, 1);
    aptx_mac_dl_slot_begin(slotIndex, devAddr);

    dlInfo->devAddr = devAddr;
    dlInfo->dlCount = 0;
    dlInfo->slotIndex = slotIndex;
    dlInfo->maxTransCount = maxTransCount;
    dlInfo->rxLatency = 0;
    if(dlInfo->devAddr != MAC_BCST_ADDR)
        aptx_dev_table_get_rx_latency(devAddr, &dlInfo->rxLatency);
    dlInfo->dlStartTime = platform_get_tu();
    // The ED opened its receiver before the slot began, so the first frame
    // needs no RX-latency wait: date the "previous ACK" one latency back.
    dlInfo->rxStartTime = dlInfo->dlStartTime - PLATFORM_MS_TO_TU((uint32_t)dlInfo->rxLatency << 2);

#ifdef ENABLE_GROUP_ACK
    if(dlInfo->rxLatency)
        dlInfo->procIndex = platform_task_create(processGroupACKDLProc, (void*)dlInfo, NULL, E_PLATFORM_TASK_PRI_HIGH);
    else
#endif
        dlInfo->procIndex = platform_task_create(processDownlinkProc, (void*)dlInfo, NULL, E_PLATFORM_TASK_PRI_HIGH);

    if(dlInfo->procIndex != PLATFORM_INVALID_INDEX)
        platform_task_set_active(dlInfo->procIndex);
    else
    {
        PLATFORM_PRINTF("%s: create task failed\n", __FUNCTION__);
        aptx_mac_dl_set_slot_start(devAddr, 0);
        aptx_mac_dl_slot_end(slotIndex, devAddr, E_MAC_DL_EXIT_ERROR);
        free(dlInfo);
    }
}

static void masterPlanDownlinkSlots()
{
    uint8_t dlSlotNum = 0;
    
    /* for the next beacon: bcnCounter is already its number, and the active round-skip
     * mode is the one it will carry (masterBeaconProc switches modes right after a beacon) */
    dlSlotNum = aptx_mac_dl_allocate_slots(stMACMaster.dlSlotMap, stMACMaster.bcnCounter, stMACMaster.roundSkip & 0xf);
    if(dlSlotNum)
    {
        stMACMaster.dlSlotNum = dlSlotNum;

#if 0
        {
            int i;
            uint8_t *pSlotPtr = stMACMaster.dlSlotMap;
            
            printf("        Slot:\n");
            for(i = 0; i < dlSlotNum; i++)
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
#endif
    }
    else
    {
        stMACMaster.dlSlotNum = 0;
        memset(stMACMaster.dlSlotMap, 0, sizeof(uint32_t) * MAC_DATA_SLOT_NUM_PER_ROUND);
    }
}

static void masterIndicatorProc(void* pData)
{
    masterSendIndicator(stMACMaster.slotIndex);
    //APTX_INFO("I %d\n", stMACMaster.slotIndex);
    
    if(stMACMaster.slotIndex == (MAC_SLOT_NUM_PER_ROUND - 1))
    {
        platform_schlr_remove(stMACMaster.idrSchId);
        stMACMaster.idrSchId = PLATFORM_INVALID_INDEX;
        stMACMaster.slotIndex = 1;

        //The last slot, prepare DL for the next round.
        masterPlanDownlinkSlots();
    }
    else
    {
        if((stMACMaster.dlSlotNum != 0) && (stMACMaster.slotIndex <= stMACMaster.dlSlotNum))
        {
            uint32_t transStart = (aptx_mac_get_csma_mode() == E_MAC_CSMA_OFF)? MAC_SLOT_TRANS_START_OFFSET: MAC_SLOT_CSMA_TRANS_START_OFFSET; 
            platform_schlr_add_single(PLATFORM_MS_TO_TU(transStart), masterDownlinkProc, stMACMaster.slotIndex);
        }
        
        stMACMaster.slotIndex++;
    }
}

int aptx_mac_master_process_rx(ST_FRAME_META_T* meta, uint8_t* pFrame)
{
    uint8_t frameLen = 0;
    uint8_t frameType = MAC_FRAME_GET_TYPE(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]); //pFrame[MAC_FRAME_HDR_OFFSET_FrameType];
    uint8_t* pNwk = NULL;
    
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
}

int aptx_mac_master_is_ack_allowed(uint32_t timeStampUs, uint8_t* pFrame)
{
    uint8_t firstUL = MAC_UL_FIRST_SLOT(stMACMaster.dlSlotNum);
    uint32_t srcAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]);
    uint8_t curSlotIndex = stMACMaster.slotIndex - 1;
    
    if((curSlotIndex != 0) && (curSlotIndex < firstUL))
    {
        if(srcAddr == stMACMaster.dlSlotMap[curSlotIndex - 1])
            return 1;
    }
    else if((curSlotIndex >= firstUL) && (curSlotIndex < (MAC_SLOT_NUM_PER_ROUND-1)))
    {
        return 1;
    }

    APTX_DEBUG("Illegal UL from %08X\n", srcAddr);
    return 0;
}

// Duplicate check against the device table (ST_MAC_INTF_T.rx_dup).
int aptx_mac_master_rx_dup(uint32_t srcAddr, uint32_t seq)
{
    return (int)aptx_dev_table_rx_seq_check(srcAddr, seq);
}

int aptx_mac_master_process_tx(uint8_t* pFrame, uint8_t frameLen)
{
    uint32_t targetAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr]);

    //APTX_DEBUG("to %X\n", targetAddr);
    //PLATFORM_DUMP_BUFFER(pFrame, frameLen , 0);

    return aptx_mac_dl_add_req(targetAddr, pFrame, frameLen);
}

int aptx_mac_master_register_stream(uint32_t addr, uint16_t totalSegNum, MAC_FILL_DATA_CALLBACK fillData, void* pData)
{
    return aptx_mac_dl_add_stream(addr, totalSegNum, fillData, pData);
}

int aptx_mac_master_set_roundskip(uint8_t roundskip)
{
    stMACMaster.roundSkip &= ~0xf0;
    stMACMaster.roundSkip |= ((roundskip & 0xf) << 4);
    
    return APTX_NO_ERR;
}

uint8_t aptx_mac_master_get_roundskip()
{
    return (stMACMaster.roundSkip & 0xf);
}

/* The mode asked for; it becomes the active one at the next beacon that is a key beacon for both. */
uint8_t aptx_mac_master_get_requested_roundskip()
{
    return ((stMACMaster.roundSkip >> 4) & 0xf);
}

void aptx_mac_master_set_bcn_log(uint8_t on)
{
    bcnLogOn = on ? 1 : 0;
}

uint8_t aptx_mac_master_get_bcn_log()
{
    return bcnLogOn;
}


#endif //APTERYX_MODE_MASTER

