#include <stdlib.h>
#include "apteryx.h"

#ifdef APTERYX_MODE_SLAVE

#if 0
#include "apteryx_mac_format.h"
#include "apteryx_mac.h"
#include "apteryx_mac_slave.h"
//#include "common_util.h"
#include "apteryx_scheduler.h"
#include "apteryx_common.h"
#include "apteryx_event.h"
#include "apteryx_frame_queue.h"
#endif

#define ENABLE_NONBLOCKING_TRANSACTION

#define APTERYX_MAC_SLAVE_TX_MAX_FRAME          2

#define APTERYX_MAC_SLAVE_UL_RETRY_MAX          3
#define APTERYX_MAC_SLAVE_UL_STATUS_MASK        0xF0
#define APTERYX_MAC_SLAVE_UL_RETRY_MASK         0x0F
#define APTERYX_MAC_SLAVE_UL_STS_BUSY           0x10
#define APTERYX_MAC_SLAVE_UL_STS_UNFINISHED     0x20

// Round-length estimate (see macSlaveUpdateRoundEstimate)
#define MAC_ROUND_TU_NOMINAL        PLATFORM_MS_TO_TU(MAC_BEACON_INTERVAL)
#define MAC_ROUND_TU_MAX_DEV        (MAC_ROUND_TU_NOMINAL / 50)     // +/-2 %: beyond this the sample is noise, not drift
#define MAC_ROUND_TU_FILTER_SHIFT   3                               // IIR: 1/8 of each new sample
#define MAC_ROUND_TU_MAX_SPAN       16                              // ignore samples spanning more rounds than this

typedef enum
{
    E_APTX_MAC_SLAVE_STATE_NONE,
    E_APTX_MAC_SLAVE_STATE_SEARCH,
    E_APTX_MAC_SLAVE_STATE_SYNCING,
    E_APTX_MAC_SLAVE_STATE_CAMP,
    E_APTX_MAC_SLAVE_STATE_SLEEP,
} E_APTX_MAC_SLAVE_STATE_T;

typedef struct
{
    uint32_t deviceAddr;
    uint32_t lastRxSeq;         //MAC sequence number of the data frame accepted last from the AP (aptx_mac_slave_rx_dup)
    uint8_t rxSeqValid;         //lastRxSeq holds a value; cleared on every (re)synchronisation
    uint32_t lastBcnNo;
    uint32_t lastBcnTU;
    uint32_t nextBcnTU;
    uint32_t expectBcnNo;
    uint8_t lostSyncCount;
    uint8_t roundSkip;      //[4:7] idle round counter, [0:3] round skip mode
    uint32_t roundTu;       //measured length of one AP round on this node's clock (filtered), nominal until measured
    uint8_t roundTuSamples; //0 until the first measurement, which is taken as is; later ones are filtered in

    //as system log
    uint32_t rxBcnCount;
    uint32_t rxLostBcnCount;
} ST_MASTER_INFO_T;

typedef struct
{
    uint8_t status; // b[4:7]=status, b[0:3]=retry
    uint8_t ulSlotIndex;
    uint32_t ulStartTime;
    uint32_t ulSlotEndTime;
    uint8_t ulFrame[APTERYX_MAX_FRAME_LEN];
    uint8_t ulFrameLen;
} ST_UL_REQ_T;

typedef struct
{
    E_APTX_MAC_SLAVE_STATE_T state;
    int8_t rxStopSchID;         //search window end (macSlaveSearchTimeoutProc)
    int8_t finSyncSchID;        //beacon window end (macSlaveFinishSyncProc)
    int8_t bcnWakeSchID;        //pending beacon wake-up (macSlaveStartSyncProc); at most one at a time
    int8_t searchRetrySchID;    //pending search retry (macSlaveStartSearchingProc)
    int8_t dlFinishSchID;       //DL window end (macSlaveFinishDownlinkProc)
    int8_t checkTransID;
    int8_t masterSearchRetry;   //empty windows in the current search burst
    uint8_t apNotFound;         //a whole burst found no AP: LOST_SYNC already posted, long sleeps between bursts
    
    ST_MASTER_INFO_T master;

    uint8_t dlSlotNum;
    uint8_t myFirstDL;
    uint8_t myDLNum;
    //uint32_t dlStartTime;
    uint32_t lastSlotMap[MAC_DATA_SLOT_NUM_PER_ROUND];
    uint32_t myDLMap;

    uint32_t bcnLeadTu;     //how early the receiver opens before the expected beacon; the window grows by the same amount

    ST_UL_REQ_T ulReq;
} ST_APTX_MAC_SLAVE_CTRL_T;

static ST_APTX_MAC_SLAVE_CTRL_T stSlaveCtrl;

CREATE_FRAME_QUEUE(mac_slave_tx, APTERYX_MAC_SLAVE_TX_MAX_FRAME);


static void macSlaveStartSyncProc(void* pData);
static void macSlaveFinishSyncProc(void* pData);
static void macSlaveSearchTimeoutProc(void* pData);
static void macSlaveStartSearchingProc(void *pData);
static void macSlaveStartUplinkProc(void* pData);
static void macSlaveStartDownlinkProc(void* pData);
static void macSlaveFinishDownlinkProc(void* pData);

static void macSlaveClearULReq();

static void macSlaveProcessBeacon(ST_FRAME_META_T* meta, uint8_t* pFrame);
static void macSlaveProcessIndicator(ST_FRAME_META_T* meta, uint8_t* pFrame);
static void macSlaveLostSync();
static void macSlaveScheduleUplink();
static void macSlaveScheduleNextUL();
static void macSlaveScheduleDownlink();
static uint8_t macSlaveCheckDownlink();
static void macSlaveScheduleNextBeacon(uint8_t shouldSkipRound);
static void macSlaveRoundSkipCountdown();

//external APIs
extern void aptx_mac_fill_frame_header(uint8_t* pFrame, uint8_t type, uint32_t dstAddr);
extern int aptx_mac_send_frame(uint8_t* pFrame, uint8_t frameLen, E_MAC_CSMA_MODE_T csmaMode);
extern int aptx_mac_do_transaction(uint8_t* pFrame, uint8_t frameLen, E_MAC_CSMA_MODE_T csmaMode);
extern void aptx_mac_frame_receive(uint32_t timeStamp, uint16_t channel, int8_t rssi, uint32_t freq, uint8_t* pFrame, uint8_t frameLen);


int aptx_mac_slave_init()
{
    memset(&stSlaveCtrl, 0, sizeof(stSlaveCtrl));

    stSlaveCtrl.state = E_APTX_MAC_SLAVE_STATE_NONE;
    stSlaveCtrl.rxStopSchID = PLATFORM_INVALID_INDEX;
    stSlaveCtrl.finSyncSchID = PLATFORM_INVALID_INDEX;
    stSlaveCtrl.bcnWakeSchID = PLATFORM_INVALID_INDEX;
    stSlaveCtrl.searchRetrySchID = PLATFORM_INVALID_INDEX;
    stSlaveCtrl.dlFinishSchID = PLATFORM_INVALID_INDEX;
    stSlaveCtrl.checkTransID = PLATFORM_INVALID_INDEX;
    stSlaveCtrl.masterSearchRetry = 0;
    stSlaveCtrl.apNotFound = 0;
    stSlaveCtrl.master.roundTu = MAC_ROUND_TU_NOMINAL;  // slot grid (macSlaveSlotOffsetTu) must never scale by 0

    aptx_frame_queue_reset(FRAME_QUEUE_REF(mac_slave_tx));

    //aptx_mac_set_csma_mode(E_MAC_CSMA_ON);
    
    return APTX_NO_ERR;
}

static void macSlaveLostSync()
{
    aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_LOST_SYNC, 0);
}

void macSlaveSearchTimeoutProc(void* pData)
{
    platform_rf_stop_rx();
    
    platform_pm_sleep_unlock();

    stSlaveCtrl.rxStopSchID = PLATFORM_INVALID_INDEX;

    if(stSlaveCtrl.state == E_APTX_MAC_SLAVE_STATE_SEARCH)
    {        
        uint32_t interval;

        APTX_INFO("No BCN/IND\n");

        stSlaveCtrl.masterSearchRetry++;

        if(stSlaveCtrl.masterSearchRetry < MAC_SEARCH_MASTER_RETRY)
        {
            // Within a burst: next window after 10 s plus a random 0 ... 1 s.
            interval = PLATFORM_MS_TO_TU(MAC_SEARCH_MASTER_INTERVAL) + (rand() % 10000);
        }
        else
        {
            // A whole burst of MAC_SEARCH_MASTER_RETRY windows found no AP: sleep
            // MAC_SEARCH_IDLE_INTERVAL_SEC (plus a random 0 ... 10 s), then run a
            // fresh burst. Repeats until an AP is heard; the application is told
            // once per outage.
            if(!stSlaveCtrl.apNotFound)
            {
                stSlaveCtrl.apNotFound = 1;
                macSlaveLostSync();
            }

            APTX_INFO("AP not found, sleep %d s\n", MAC_SEARCH_IDLE_INTERVAL_SEC);
            stSlaveCtrl.masterSearchRetry = 0;
            interval = PLATFORM_MS_TO_TU((uint32_t)MAC_SEARCH_IDLE_INTERVAL_SEC * 1000) + (rand() % 100000);
        }

        stSlaveCtrl.searchRetrySchID = platform_schlr_add_single(interval, macSlaveStartSearchingProc, NULL);
        if(stSlaveCtrl.searchRetrySchID == PLATFORM_INVALID_INDEX)
        {
            APTX_INFO("search retry schedule failed\n");
        }
    }
}

// Cancel a pending beacon wake-up and an open beacon window (with the sleep
// lock the window holds) so nothing from the synchronised state fires while
// the node is searching.
static void macSlaveCancelBeaconWatch()
{
    if(stSlaveCtrl.bcnWakeSchID != PLATFORM_INVALID_INDEX)
    {
        platform_schlr_remove(stSlaveCtrl.bcnWakeSchID);
        stSlaveCtrl.bcnWakeSchID = PLATFORM_INVALID_INDEX;
    }

    if(stSlaveCtrl.finSyncSchID != PLATFORM_INVALID_INDEX)
    {
        platform_schlr_remove(stSlaveCtrl.finSyncSchID);
        stSlaveCtrl.finSyncSchID = PLATFORM_INVALID_INDEX;
        platform_rf_stop_rx();
        platform_pm_sleep_unlock();
    }
}

static void macSlaveCancelSearchRetry()
{
    if(stSlaveCtrl.searchRetrySchID != PLATFORM_INVALID_INDEX)
    {
        platform_schlr_remove(stSlaveCtrl.searchRetrySchID);
        stSlaveCtrl.searchRetrySchID = PLATFORM_INVALID_INDEX;
    }
}

static void macSlaveStartSearchingProc(void* pData)
{
    uint32_t stopSearch = 0;

    stSlaveCtrl.searchRetrySchID = PLATFORM_INVALID_INDEX; //if this is the retry firing

    if(stSlaveCtrl.rxStopSchID != PLATFORM_INVALID_INDEX)
    {
        APTX_DEBUG("search already running\n"); //one search window at a time
        return;
    }

    macSlaveCancelBeaconWatch();

    APTX_INFO("Searching AP(ch=%d)\n", aptx_mac_get_channel());

    platform_pm_sleep_lock();
    platform_rf_start_rx(aptx_mac_get_channel());
    
    stopSearch = PLATFORM_MS_TO_TU(MAC_SEARCH_WINDOW);
    stSlaveCtrl.rxStopSchID = platform_schlr_add_single(stopSearch, macSlaveSearchTimeoutProc, NULL);
                                                            
    aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_START_SYNCING, 0);
    stSlaveCtrl.state = E_APTX_MAC_SLAVE_STATE_SEARCH;
}

// Begin a new search sequence from a synchronised state or on activation: a
// fresh burst, and the next "AP not found" is reported to the application again.
static void macSlaveRestartSearch()
{
    stSlaveCtrl.masterSearchRetry = 0;
    stSlaveCtrl.apNotFound = 0;
    macSlaveStartSearchingProc(NULL);
}

// Leave the network: cancel every pending wake-up and window, drop queued
// uplink, close the receiver. Nothing of the MAC runs until activate(1)
// searches for the AP again (the device table entry at the AP survives, so a
// re-sync is enough; no new join). Used while the ED writes an image to flash,
// which stalls the CPU for longer than the slot timing tolerates.
static void macSlaveStop(void)
{
    macSlaveCancelBeaconWatch();
    macSlaveCancelSearchRetry();

    if(stSlaveCtrl.rxStopSchID != PLATFORM_INVALID_INDEX)      // an open search window
    {
        platform_schlr_remove(stSlaveCtrl.rxStopSchID);
        stSlaveCtrl.rxStopSchID = PLATFORM_INVALID_INDEX;
        platform_rf_stop_rx();
        platform_pm_sleep_unlock();
    }

    /* An open DL window: its end (macSlaveFinishDownlinkProc) runs from the main
     * loop, which the caller may now block for a long time (EPD refresh ~25 s), so
     * close it here or the radio keeps receiving into a queue nobody drains. */
    if(stSlaveCtrl.dlFinishSchID != PLATFORM_INVALID_INDEX)
    {
        platform_schlr_remove(stSlaveCtrl.dlFinishSchID);
        stSlaveCtrl.dlFinishSchID = PLATFORM_INVALID_INDEX;
        platform_rf_stop_rx();
        platform_pm_sleep_unlock();
    }

    aptx_mac_flush_rx();                 // frames of the old timing must not drive the restart

    macSlaveClearULReq();
    stSlaveCtrl.state = E_APTX_MAC_SLAVE_STATE_NONE;
    APTX_INFO("MAC slave stopped\n");
}

int aptx_mac_slave_activate(uint8_t on)
{
    if(on)
    {
        macSlaveRestartSearch();
    }
    else
    {
        macSlaveStop();
    }

    return APTX_NO_ERR;
}

int aptx_mac_slave_process_rx(ST_FRAME_META_T* meta, uint8_t* pFrame)
{
    uint8_t frameLen = 0;
    uint8_t frameType = MAC_FRAME_GET_TYPE(pFrame[MAC_FRAME_HDR_OFFSET_FrameType]); //pFrame[MAC_FRAME_HDR_OFFSET_FrameType];
    
    switch(stSlaveCtrl.state)
    {
        case E_APTX_MAC_SLAVE_STATE_NONE:
        break;

        case E_APTX_MAC_SLAVE_STATE_SEARCH:
            if((frameType == MAC_FRAME_TYPE_BEACON) || (frameType == MAC_FRAME_TYPE_INDICATOR))
            {
                if(frameType == MAC_FRAME_TYPE_BEACON)
                {
                    macSlaveProcessBeacon(meta, pFrame);
                    aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_SYNCED, 0);

                    stSlaveCtrl.state = E_APTX_MAC_SLAVE_STATE_CAMP;
                }
                else
                {
                    macSlaveProcessIndicator(meta, pFrame);
                    stSlaveCtrl.state = E_APTX_MAC_SLAVE_STATE_SYNCING;
                }
            }
        break;

        case E_APTX_MAC_SLAVE_STATE_SYNCING:
            if(frameType == MAC_FRAME_TYPE_BEACON)
            {
                macSlaveProcessBeacon(meta, pFrame);
                
                aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_SYNCED, 0);
                stSlaveCtrl.state = E_APTX_MAC_SLAVE_STATE_CAMP;
                
                APTX_INFO("Camp on 0x%08X\n", stSlaveCtrl.master.deviceAddr);
            }
        break;

        case E_APTX_MAC_SLAVE_STATE_CAMP:
            if(frameType == MAC_FRAME_TYPE_BEACON)
            {
                macSlaveProcessBeacon(meta, pFrame);
            }
            else if(frameType == MAC_FRAME_TYPE_DATA)
            {
                uint8_t* pNwk = &pFrame[DATA_FRMAE_PAYLOAD_OFFSET];
                uint8_t nwkLen = meta->frameLen - MAC_FRAME_HDR_LEN - DATA_FRAME_HDR_LEN;
                
                aptx_nwk_process_rx(meta, LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]), pNwk, nwkLen);

                stSlaveCtrl.master.roundSkip &= ~0xf0;
                stSlaveCtrl.master.roundSkip |= (MAC_SLAVE_IDLE_ROUND << 4);
            }
        break;

        case E_APTX_MAC_SLAVE_STATE_SLEEP:
        break;
    }
    
    return APTX_NO_ERR;
}

// Closed-loop drift compensation. The AP's round, measured on this node's
// clock, differs from the nominal 8 s by the clock error between the two
// (-755 ppm, 6 ms/round, seen on an ER8130 ED against an EFR32 AP). Every
// beacon received gives one measurement of that length; it is low-pass
// filtered into master.roundTu and used instead of the nominal interval when
// the next wake-up is scheduled, so the fixed lead only has to cover the
// residual (about +/-0.6 ms/round measured).
// (MAC_ROUND_TU_* are defined with the other MAC slave constants at the top.)

// Offset of slot <slot> from the beacon, on this node's clock. The slot grid is
// scaled by the measured round length so that a clock error does not push the
// late slots out of place: an ED on an uncalibrated RC sleep clock was seen
// 3400 ppm slow, which is 25 ms by slot 30 on the nominal 250 ms grid - more
// than the DL pre-open lead and almost the whole UL guard. The sub-slot parts
// (transaction offset, positions, leads) stay nominal: under 1 ms of error.
static uint32_t macSlaveSlotOffsetTu(uint32_t slot)
{
    return (slot * stSlaveCtrl.master.roundTu) / MAC_SLOT_NUM_PER_ROUND;
}

static void macSlaveUpdateRoundEstimate(uint32_t prevBcnTU, uint32_t prevBcnNo, uint32_t bcnTU, uint32_t bcnNo)
{
    uint32_t rounds = (bcnNo - prevBcnNo) & 0xffffff;   // 24-bit beacon counter
    uint32_t sample;
    int32_t err;

    if((rounds == 0) || (rounds > MAC_ROUND_TU_MAX_SPAN))
        return;

    sample = (bcnTU - prevBcnTU) / rounds;
    err = (int32_t)(sample - MAC_ROUND_TU_NOMINAL);
    if((err > (int32_t)MAC_ROUND_TU_MAX_DEV) || (err < -(int32_t)MAC_ROUND_TU_MAX_DEV))
        return;

    if(stSlaveCtrl.master.roundTuSamples == 0)
        stSlaveCtrl.master.roundTu = sample;    // first measurement replaces the nominal value outright
    else
        stSlaveCtrl.master.roundTu += ((int32_t)(sample - stSlaveCtrl.master.roundTu)) / (1 << MAC_ROUND_TU_FILTER_SHIFT);

    if(stSlaveCtrl.master.roundTuSamples < 0xff)
        stSlaveCtrl.master.roundTuSamples++;
}

// Lead time of the beacon receive window for a beacon `roundsAhead` rounds
// after the last one actually heard: the fixed pre-open plus a drift allowance
// for every round slept through in between (residual after the round-length
// compensation above).
static uint32_t macSlaveBeaconLeadTu(uint32_t roundsAhead)
{
    uint32_t leadMs = MAC_RX_PRE_OPEN_MS;

    if(roundsAhead > 1)
        leadMs += (roundsAhead - 1) * MAC_RX_DRIFT_PER_ROUND_MS;

    return PLATFORM_MS_TO_TU(leadMs);
}

// Arm the wake-up for the beacon expected at master.nextBcnTU (the beacon
// time itself, not the wake-up time), opening the receiver early by the lead
// for the number of rounds since the last beacon heard.
static void macSlaveArmBeaconWakeup(uint32_t roundsAhead)
{
    uint32_t nextTimer = 0;

    // Only one wake-up may be pending: a second one for the same beacon would
    // open a second window whose end callback then reports a false loss.
    if(stSlaveCtrl.bcnWakeSchID != PLATFORM_INVALID_INDEX)
    {
        platform_schlr_remove(stSlaveCtrl.bcnWakeSchID);
        stSlaveCtrl.bcnWakeSchID = PLATFORM_INVALID_INDEX;
    }

    stSlaveCtrl.bcnLeadTu = macSlaveBeaconLeadTu(roundsAhead);
    nextTimer = platform_time_diff(platform_get_tu(), stSlaveCtrl.master.nextBcnTU - stSlaveCtrl.bcnLeadTu);

    stSlaveCtrl.bcnWakeSchID = platform_schlr_add_single(nextTimer, macSlaveStartSyncProc, NULL);
    if(stSlaveCtrl.bcnWakeSchID == PLATFORM_INVALID_INDEX)
        APTX_INFO("BCN wake-up schedule failed\n");
}

static void macSlaveScheduleNextBeacon(uint8_t shouldSkipRound)
{
    uint8_t skipRound = 1;
    uint8_t mode = stSlaveCtrl.master.roundSkip & 0xf;

    if((stSlaveCtrl.master.roundSkip & 0xf0) != 0)
        shouldSkipRound = 0;

    if((shouldSkipRound) && (mode != BCN_ROUND_SKIP_NoSkipping))
    {
        if(aptx_mac_is_key_bcn(stSlaveCtrl.master.lastBcnNo, mode))
        {
            skipRound = 1 << mode;
        }
    }

    stSlaveCtrl.master.nextBcnTU = stSlaveCtrl.master.lastBcnTU + skipRound * stSlaveCtrl.master.roundTu;
    stSlaveCtrl.master.expectBcnNo = stSlaveCtrl.master.lastBcnNo + skipRound + stSlaveCtrl.master.lostSyncCount;

    macSlaveArmBeaconWakeup(skipRound);
}

static void macSlaveRoundSkipCountdown()
{
    uint8_t idleRound = (stSlaveCtrl.master.roundSkip >> 4) & 0xf;
    uint8_t rsMode = stSlaveCtrl.master.roundSkip & 0x0f;

    if((idleRound > 0) && (rsMode != BCN_ROUND_SKIP_NoSkipping))
    {
        idleRound--;
        stSlaveCtrl.master.roundSkip &= ~0xf0;
        stSlaveCtrl.master.roundSkip |= ((idleRound << 4) & 0xf0);

        APTX_DEBUG("%d to idle\n", (stSlaveCtrl.master.roundSkip >> 4) & 0xf);
    }
}

static void macSlaveProcessBeacon(ST_FRAME_META_T* meta, uint8_t* pFrame)
{
    uint8_t frameLen = meta->frameLen;
    uint8_t* pBeacon = &pFrame[MAC_FRAME_OFFSET_PAYLOAD];
    uint32_t bcnNum = BCN_LOAD_COUNTER(&pBeacon[BCN_FRAME_OFFSET_COUNTER]);
    uint8_t bcnIndex = (pBeacon[BCN_FRAME_OFFSET_BCN_INFO] >> BCN_INFO_BCN_IDX_BIT_SHIFT) & BCN_INFO_BCN_IDX_BIT_MASK;
    uint32_t hostAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]);
    uint8_t roundSkip = BCN_ROUND_SKIP_NoSkipping;
    uint8_t shouldSkipRound = 1;
    uint8_t rxOff = 0;
    int16_t rssi;
    
    if(stSlaveCtrl.master.deviceAddr == MAC_INVALID_ADDR)
        stSlaveCtrl.master.deviceAddr = hostAddr;
    else if(stSlaveCtrl.master.deviceAddr != hostAddr)
    {
        APTX_INFO("Master changed??\n");
        stSlaveCtrl.master.deviceAddr = hostAddr;
    }
            
    if(stSlaveCtrl.state == E_APTX_MAC_SLAVE_STATE_CAMP)
    {
        if(stSlaveCtrl.master.lastBcnNo != bcnNum)
        {      
            //
            //  |         Beacon slot         |
            //  |-----|-----|-----|-----|-----|
            //  |bcn 0|bcn 1|bcn 2|bcn 3|Guard|
            //  |50 ms|50 ms|50 ms|50 ms|50 ms|
            //     

            stSlaveCtrl.master.rxBcnCount++;
            macSlaveRoundSkipCountdown();

            {
                uint32_t thisBcnTU = meta->timestamp - bcnIndex * PLATFORM_MS_TO_TU(MAC_SUB_BEACON_INTERVAL);

                macSlaveUpdateRoundEstimate(stSlaveCtrl.master.lastBcnTU, stSlaveCtrl.master.lastBcnNo, thisBcnTU, bcnNum);
                stSlaveCtrl.master.lastBcnTU = thisBcnTU;
            }
            stSlaveCtrl.master.lastBcnNo = bcnNum;
            stSlaveCtrl.master.lostSyncCount = 0;

            roundSkip = (pBeacon[BCN_FRAME_OFFSET_SLOT_INFO] >> BCN_RUOND_SKIP_BIT_SHIFT) & BCN_RUOND_SKIP_BIT_MASK;
            if(roundSkip != (stSlaveCtrl.master.roundSkip & 0xf))
            {
                APTX_INFO("RS=%d\n", roundSkip);
                stSlaveCtrl.master.roundSkip = (MAC_SLAVE_IDLE_ROUND << 4) | (roundSkip & 0xf);
            }

            memset(&stSlaveCtrl.lastSlotMap[0], 0, sizeof(stSlaveCtrl.lastSlotMap));
            stSlaveCtrl.dlSlotNum = pBeacon[BCN_FRAME_OFFSET_SLOT_INFO] & BCN_DL_SLOT_NUM_BIT_MASK;
            if(stSlaveCtrl.dlSlotNum > 0)
            {
                int i;
                uint8_t* pSlot = &pBeacon[BCN_FRAME_OFFSET_SLOT_MAP];
                
                for(i = 0; i < stSlaveCtrl.dlSlotNum; i++)
                {
                    stSlaveCtrl.lastSlotMap[i] = LOAD_BE_32(pSlot);
                    pSlot += sizeof(uint32_t);
                }
                
                if(macSlaveCheckDownlink())
                {
                    macSlaveScheduleDownlink();
                    shouldSkipRound = 0;
                }
            }

            if(MAC_UL_SLOT_NUM(stSlaveCtrl.dlSlotNum) > 0)
            {
                stSlaveCtrl.ulReq.ulSlotIndex = 0; //trigger UL slot calculation
                
                if((stSlaveCtrl.ulReq.status & APTERYX_MAC_SLAVE_UL_STS_UNFINISHED) || (aptx_frame_queue_query(FRAME_QUEUE_REF(mac_slave_tx)) > 0))
                {
                    stSlaveCtrl.ulReq.status &= ~APTERYX_MAC_SLAVE_UL_STS_UNFINISHED;
                    macSlaveScheduleUplink();
                    shouldSkipRound = 0;
                }
            }

            if(stSlaveCtrl.finSyncSchID != PLATFORM_INVALID_INDEX)
            {
                platform_schlr_remove(stSlaveCtrl.finSyncSchID);
                stSlaveCtrl.finSyncSchID = PLATFORM_INVALID_INDEX;

                rxOff = 1;
            }
            
            macSlaveScheduleNextBeacon(shouldSkipRound);

            rssi = meta->rssi;
            
            if(bcnIndex != 0)
                APTX_INFO("BCN:%d-%d (%d:%d) RSSI=%d RT=%lu\n", bcnNum, bcnIndex, stSlaveCtrl.master.rxBcnCount, stSlaveCtrl.master.rxLostBcnCount, rssi, (unsigned long)stSlaveCtrl.master.roundTu);
            else
                APTX_INFO("BCN:%d (%d:%d) RSSI=%d RT=%lu\n", bcnNum, stSlaveCtrl.master.rxBcnCount, stSlaveCtrl.master.rxLostBcnCount, rssi, (unsigned long)stSlaveCtrl.master.roundTu);
        }
    }
    else
    {
        stSlaveCtrl.master.lastBcnTU = meta->timestamp - bcnIndex * PLATFORM_MS_TO_TU(MAC_SUB_BEACON_INTERVAL);
        stSlaveCtrl.master.lastBcnNo = bcnNum;
        stSlaveCtrl.master.lostSyncCount = 0;
        stSlaveCtrl.master.rxSeqValid = 0;      // the AP may have restarted its sequence
        stSlaveCtrl.masterSearchRetry = 0;
        stSlaveCtrl.apNotFound = 0;
        stSlaveCtrl.master.expectBcnNo = stSlaveCtrl.master.lastBcnNo;
        stSlaveCtrl.master.roundSkip = (MAC_SLAVE_IDLE_ROUND << 4) | BCN_ROUND_SKIP_NoSkipping;
        stSlaveCtrl.master.roundTu = MAC_ROUND_TU_NOMINAL;   // no measurement yet (also after a re-sync: the AP may have changed)
        stSlaveCtrl.master.roundTuSamples = 0;

        memset(&stSlaveCtrl.lastSlotMap[0], 0, sizeof(stSlaveCtrl.lastSlotMap));
        
        if(stSlaveCtrl.rxStopSchID != PLATFORM_INVALID_INDEX)
        {
            platform_schlr_remove(stSlaveCtrl.rxStopSchID);
            stSlaveCtrl.rxStopSchID = PLATFORM_INVALID_INDEX;

            rxOff = 1;
        }

        if(stSlaveCtrl.finSyncSchID != PLATFORM_INVALID_INDEX)
        {
            platform_schlr_remove(stSlaveCtrl.finSyncSchID);
            stSlaveCtrl.finSyncSchID = PLATFORM_INVALID_INDEX;

            rxOff = 1;
        }
        
        macSlaveCancelSearchRetry(); //synchronised: no queued search may fire later
        macSlaveScheduleNextBeacon(0);

        APTX_INFO("BCN:%d (%d:%d)\n", bcnNum, stSlaveCtrl.master.rxBcnCount, stSlaveCtrl.master.rxLostBcnCount);  
    }

    if(rxOff)
    {
        platform_rf_stop_rx();
        platform_pm_sleep_unlock();
    }
}

static void macSlaveProcessIndicator(ST_FRAME_META_T* meta, uint8_t* pFrame)
{
    uint8_t slotIndex = pFrame[MAC_FRAME_OFFSET_PAYLOAD + IND_FRAME_OFFSET_SLOT_INDEX];
    uint32_t nextTimer = 0;

    if(stSlaveCtrl.rxStopSchID != PLATFORM_INVALID_INDEX)
    {
        platform_schlr_remove(stSlaveCtrl.rxStopSchID);
        stSlaveCtrl.rxStopSchID = PLATFORM_INVALID_INDEX;
    }

    platform_rf_stop_rx();
    platform_pm_sleep_unlock();
    
    stSlaveCtrl.master.deviceAddr = LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_SrcAddr]);
    // A (re)synchronisation: no round measurement yet for this AP, as in the
    // beacon sync path; the first beacon after this replaces the nominal value.
    stSlaveCtrl.master.roundTu = MAC_ROUND_TU_NOMINAL;
    stSlaveCtrl.master.roundTuSamples = 0;
    stSlaveCtrl.master.nextBcnTU = meta->timestamp + macSlaveSlotOffsetTu(MAC_SLOT_NUM_PER_ROUND - slotIndex);

    macSlaveCancelSearchRetry(); //found the AP: no queued search may fire later
    macSlaveArmBeaconWakeup(1); //less than a round away: fixed lead only
    stSlaveCtrl.master.rxSeqValid = 0;
    stSlaveCtrl.masterSearchRetry = 0;
    stSlaveCtrl.apNotFound = 0;
    
    APTX_INFO("IND: 0x%08X %d\n", stSlaveCtrl.master.deviceAddr, slotIndex);
}

static void macSlaveStartSyncProc(void* pData)
{
    stSlaveCtrl.bcnWakeSchID = PLATFORM_INVALID_INDEX; //this wake-up has fired

    if(stSlaveCtrl.finSyncSchID != PLATFORM_INVALID_INDEX)
    {
        APTX_DEBUG("BCN window already open\n"); //never stack a second window on the first
        return;
    }

    platform_pm_sleep_lock();
    platform_rf_start_rx(aptx_mac_get_channel());

    // The window covers the lead (however large) plus MAC_BCN_WINDOW after
    // the expected beacon time.
    stSlaveCtrl.finSyncSchID = platform_schlr_add_single(PLATFORM_MS_TO_TU(MAC_BCN_WINDOW) + stSlaveCtrl.bcnLeadTu,
                                                            macSlaveFinishSyncProc,
                                                            NULL);
}

void macSlaveFinishSyncProc(void* pData)
{
    //APTX_INFO("s-\n");
    platform_rf_stop_rx();
    platform_pm_sleep_unlock();
    
    stSlaveCtrl.finSyncSchID = PLATFORM_INVALID_INDEX;

    if(stSlaveCtrl.state == E_APTX_MAC_SLAVE_STATE_CAMP)
    {
        if(stSlaveCtrl.master.expectBcnNo != stSlaveCtrl.master.lastBcnNo)
        {
            APTX_INFO("BCN: lost %d\n", stSlaveCtrl.master.expectBcnNo);
            
            stSlaveCtrl.master.lostSyncCount++;
            stSlaveCtrl.master.rxLostBcnCount++;
            
            if(stSlaveCtrl.master.lostSyncCount < MAC_SLAVE_LOST_CONN_THRESHOLD)
            {
                uint32_t roundsAhead;

                stSlaveCtrl.master.nextBcnTU += stSlaveCtrl.master.roundTu;
                stSlaveCtrl.master.expectBcnNo++;
                stSlaveCtrl.master.roundSkip = BCN_ROUND_SKIP_NoSkipping;

                // One more round without a beacon: widen the lead accordingly.
                roundsAhead = (stSlaveCtrl.master.nextBcnTU - stSlaveCtrl.master.lastBcnTU) / stSlaveCtrl.master.roundTu;
                macSlaveArmBeaconWakeup(roundsAhead);
            }
            else
            {
                APTX_INFO("Lost Connection\n");
                stSlaveCtrl.master.lostSyncCount = 0;
                stSlaveCtrl.master.lastBcnNo = 0xffffffff;
                
                macSlaveRestartSearch();
            }
        }
    }
    else if(stSlaveCtrl.state == E_APTX_MAC_SLAVE_STATE_SYNCING)
    {
        // The beacon predicted from a time indicator did not come: search again.
        APTX_INFO("BCN after IND missed\n");
        macSlaveRestartSearch();
    }
    else
    {
        // A search is already running or queued (or the MAC is not started):
        // never start a second search chain from here.
        APTX_DEBUG("BCN window ended in state %d, ignored\n", stSlaveCtrl.state);
    }
}


uint32_t aptx_mac_slave_get_master_addr()
{
    return stSlaveCtrl.master.deviceAddr;
}

// Duplicate check for data frames from the AP (ST_MAC_INTF_T.rx_dup): a
// retransmission carries the sequence number of the frame accepted last.
int aptx_mac_slave_rx_dup(uint32_t srcAddr, uint32_t seq)
{
    if(srcAddr != stSlaveCtrl.master.deviceAddr)
        return 0;

    if(stSlaveCtrl.master.rxSeqValid && (stSlaveCtrl.master.lastRxSeq == seq))
        return 1;

    stSlaveCtrl.master.lastRxSeq = seq;
    stSlaveCtrl.master.rxSeqValid = 1;

    return 0;
}

/* UL frames not yet acknowledged: queued ones plus the one in flight. */
uint8_t aptx_mac_slave_ul_pending(void)
{
    uint8_t n = aptx_frame_queue_query(FRAME_QUEUE_REF(mac_slave_tx));

    if(stSlaveCtrl.ulReq.status & APTERYX_MAC_SLAVE_UL_STS_BUSY)
        n++;

    return n;
}

int aptx_mac_slave_process_tx(uint8_t* pFrame, uint8_t frameLen)
{
    ST_FRAME_META_T meta = {0};
    
    if(0 == LOAD_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr]))
    {
        PUT_BE_32(&pFrame[MAC_FRAME_HDR_OFFSET_DstAddr], stSlaveCtrl.master.deviceAddr);
    }
    
    stSlaveCtrl.master.roundSkip &= ~0xf0;
    stSlaveCtrl.master.roundSkip |= (MAC_SLAVE_IDLE_ROUND << 4);

    meta.timestamp = platform_get_tu();
    if(APTX_NO_ERR != aptx_frame_queue_push(FRAME_QUEUE_REF(mac_slave_tx), pFrame, frameLen, meta))
    {
        APTX_INFO("Tx queue push failed\n");
        return APTX_ERR;
    }
    
    return APTX_NO_ERR;
}

static void macSlaveClearULReq()
{
    stSlaveCtrl.ulReq.status = 0;
    memset(stSlaveCtrl.ulReq.ulFrame, 0, APTERYX_MAX_FRAME_LEN);
}

static void macSlaveScheduleNextUL()
{
    uint32_t transUnit = PLATFORM_MS_TO_TU((aptx_mac_get_csma_mode() == E_MAC_CSMA_OFF)? MAC_SLOT_TRANSACTION_UNIT: MAC_SLOT_CSMA_TRANSACTION_UNIT);
    uint32_t tempVal = stSlaveCtrl.ulReq.ulStartTime;
    uint32_t now = platform_get_tu();
    int8_t schResult = PLATFORM_INVALID_INDEX;
    uint32_t retryCount = 0;
    
#if 1
    while(schResult == PLATFORM_INVALID_INDEX)
    {
        uint32_t next;
        
        stSlaveCtrl.ulReq.ulStartTime += (transUnit + PLATFORM_MS_TO_TU(rand() & 0x7));

        if((stSlaveCtrl.ulReq.ulStartTime >= stSlaveCtrl.ulReq.ulSlotEndTime) || 
            ((stSlaveCtrl.ulReq.ulStartTime + transUnit) >= stSlaveCtrl.ulReq.ulSlotEndTime))
        {
            //end of slot, start retry in next beacon
            APTX_INFO("EOS\n");
            goto next_round;
        }
        
        next = platform_time_diff(now, stSlaveCtrl.ulReq.ulStartTime);
        schResult = platform_schlr_add_single(next, macSlaveStartUplinkProc, NULL);
        if(schResult == PLATFORM_INVALID_INDEX)
        {
            retryCount++;
            if(retryCount >= 20)
            {
                APTX_INFO("Failed to reschedule UL\n");
                goto next_round;
            }
        }
    }

    return;
    
next_round:
    stSlaveCtrl.ulReq.status |= APTERYX_MAC_SLAVE_UL_STS_UNFINISHED;
    return;

#else
    while(stSlaveCtrl.ulReq.ulStartTime < (now + transUnit))
        stSlaveCtrl.ulReq.ulStartTime += transUnit;
    stSlaveCtrl.ulReq.ulStartTime += PLATFORM_MS_TO_TU(rand() & 0x7);
    if(stSlaveCtrl.ulReq.ulStartTime < stSlaveCtrl.ulReq.ulSlotEndTime)
    {
        uint32_t next = platform_time_diff(now, stSlaveCtrl.ulReq.ulStartTime);
        platform_schlr_add_single(next, macSlaveStartUplinkProc, NULL);
    } 
    else
    {
        //end of slot, start retry in next beacon
        APTX_INFO("EOS\n");
        stSlaveCtrl.ulReq.status |= APTERYX_MAC_SLAVE_UL_STS_UNFINISHED;
    }
#endif
}

#ifdef ENABLE_NONBLOCKING_TRANSACTION
static void macSlaveCheckTransaction(void* pData)
{
    E_MAC_TRANS_STS_T transStatus = aptx_mac_check_transaction_finish(stSlaveCtrl.ulReq.ulFrame);

    if(transStatus == E_MAC_TRANS_STS_WIATING_ACK) //still waiting
    {
        //APTX_DEBUG("w\n");
        return;
    }
    
    //aptx_scheduler_set_polling(stSlaveCtrl.checkTransID, 0);
    platform_task_set_idle(stSlaveCtrl.checkTransID);
    platform_pm_sleep_unlock();
    //aptx_scheduler_remove_polling(stSlaveCtrl.checkTransID);
    platform_task_remove(stSlaveCtrl.checkTransID);
    stSlaveCtrl.checkTransID = PLATFORM_INVALID_INDEX;
        
    if(transStatus == E_MAC_TRANS_STS_FINISHED) //finished
    {
        //APTX_DEBUG("f\n");
        macSlaveClearULReq();

        if(aptx_frame_queue_query(FRAME_QUEUE_REF(mac_slave_tx)) > 0)
            macSlaveScheduleNextUL();

        aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_UL_DONE, aptx_frame_queue_query(FRAME_QUEUE_REF(mac_slave_tx)));
    }
    else //ACK timeout
    {
        stSlaveCtrl.ulReq.status++;
        if((stSlaveCtrl.ulReq.status & APTERYX_MAC_SLAVE_UL_RETRY_MASK) < APTERYX_MAC_SLAVE_UL_RETRY_MAX)
        {
            //APTX_DEBUG("n\n");
            stSlaveCtrl.ulReq.ulStartTime = platform_get_tu();
            macSlaveScheduleNextUL();
        }
        else
        {
            APTX_INFO("drop UL req\n");
            macSlaveClearULReq();
            aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_UL_DROPPED, aptx_frame_queue_query(FRAME_QUEUE_REF(mac_slave_tx)));
        }
    }
}

static void macSlaveStartUplinkProc(void* pData)
{
    if(stSlaveCtrl.state != E_APTX_MAC_SLAVE_STATE_CAMP)
        return;

    ST_FRAME_META_T meta;
    uint8_t ulNum = aptx_frame_queue_query(FRAME_QUEUE_REF(mac_slave_tx));
    uint8_t scheduleNext = 0;
        
    if(stSlaveCtrl.ulReq.status == 0)
    {
        if(ulNum > 0)
        {
            stSlaveCtrl.ulReq.status = APTERYX_MAC_SLAVE_UL_STS_BUSY; //set busy, clear retry
            aptx_frame_queue_pop(FRAME_QUEUE_REF(mac_slave_tx), stSlaveCtrl.ulReq.ulFrame, &meta);
            stSlaveCtrl.ulReq.ulFrameLen = meta.frameLen;
        }
        else
        {
            APTX_DEBUG("Nothing to UL\n");
            return;
        }
    }

    //APTX_DEBUG("t\n");
    if(APTX_NO_ERR == aptx_mac_start_transaction(stSlaveCtrl.ulReq.ulFrame, stSlaveCtrl.ulReq.ulFrameLen, E_MAC_CSMA_OFF))
    {
        //stSlaveCtrl.checkTransID = aptx_scheduler_add_polling(macSlaveCheckTransaction, 0);
        stSlaveCtrl.checkTransID = platform_task_create(macSlaveCheckTransaction, 0, NULL, E_PLATFORM_TASK_PRI_HIGH);
        platform_pm_sleep_lock();
        //aptx_scheduler_set_polling(stSlaveCtrl.checkTransID, 1);
        platform_task_set_active(stSlaveCtrl.checkTransID);
    }
    else
    {
        macSlaveScheduleNextUL();
    }
}
#else //ENABLE_NONBLOCKING_TRANSACTION
static void macSlaveStartUplinkProc(void* pData)
{
    if(stSlaveCtrl.state != E_APTX_MAC_SLAVE_STATE_CAMP)
        return;

    ST_FRAME_META_T meta;
    uint8_t ulNum = aptx_frame_queue_query(FRAME_QUEUE_REF(mac_slave_tx));
    uint8_t scheduleNext = 0;
    
    if(stSlaveCtrl.ulReq.status == 0)
    {
        if(ulNum > 0)
        {
            stSlaveCtrl.ulReq.status = APTERYX_MAC_SLAVE_UL_STS_BUSY; //set busy, clear retry
            aptx_frame_queue_pop(FRAME_QUEUE_REF(mac_slave_tx), stSlaveCtrl.ulReq.ulFrame, &meta);
            stSlaveCtrl.ulReq.ulFrameLen = meta.frameLen;
        }
        else
        {
            APTX_DEBUG("Nothing to UL\n");
            return;
        }
    }

    //for ED, always perform CSMA while doing uplink
    if(APTX_NO_ERR != aptx_mac_do_transaction(stSlaveCtrl.ulReq.ulFrame, stSlaveCtrl.ulReq.ulFrameLen, E_MAC_CSMA_ON))
    {
        stSlaveCtrl.ulReq.status++;
        if((stSlaveCtrl.ulReq.status & APTERYX_MAC_SLAVE_UL_RETRY_MASK) < APTERYX_MAC_SLAVE_UL_RETRY_MAX)
        {                
            scheduleNext = 1;
        }
        else
        {
            APTX_INFO("drop UL req\n");
            macSlaveClearULReq();
            aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_UL_DROPPED, aptx_frame_queue_query(FRAME_QUEUE_REF(mac_slave_tx)));
        }
    }
    else
    {
        macSlaveClearULReq();
        aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_UL_DONE, aptx_frame_queue_query(FRAME_QUEUE_REF(mac_slave_tx)));
    }

    ulNum = aptx_frame_queue_query(FRAME_QUEUE_REF(mac_slave_tx));
    if((stSlaveCtrl.ulReq.status == 0) && (ulNum > 0))
    {
        scheduleNext = 1;
    }
    
    if(scheduleNext)
    {
        macSlaveScheduleNextUL();
    }
}
#endif //ENABLE_NONBLOCKING_TRANSACTION

static void macSlaveScheduleUplink()
{
    uint32_t next = 0;
    uint8_t ulNum = MAC_UL_SLOT_NUM(stSlaveCtrl.dlSlotNum);
    uint8_t maxTransNum = MAC_UL_TRANSACTION_NUM;
    uint8_t transUnit = MAC_SLOT_TRANSACTION_UNIT;
    uint8_t transStartOffset = MAC_SLOT_TRANS_START_OFFSET;
    uint8_t selectTrans = 0;
    uint32_t now;
    
#if 0
    if(aptx_mac_get_csma_mode() == E_MAC_CSMA_OFF)
    {
        maxTransNum = MAC_UL_TRANSACTION_NUM;
        transUnit = MAC_SLOT_TRANSACTION_UNIT;
        transStartOffset = MAC_SLOT_TRANS_START_OFFSET;
    }
    else
#endif
    { //ED always perform CSMA while doing uplink
        maxTransNum = MAC_UL_CSMA_TRANSACTION_NUM;
        transUnit = MAC_SLOT_CSMA_TRANSACTION_UNIT;
        transStartOffset = MAC_SLOT_CSMA_TRANS_START_OFFSET;
    }

    selectTrans = platform_rand() % maxTransNum;
    //selectTrans = 1;
    
    //
    //  |                                UL slot                          |
    //  |--|-------|-------|-------|-------|...   |-------|-------|-------|
    //  |  |trans 0|trans 1|trans 2|trans 3|...   |  n-1  |trans n| guard |
    //  I  ^                                                               I
    //     MAC_SLOT_TRANS_START_OFFSET
    
    if(stSlaveCtrl.ulReq.ulSlotIndex == 0)
    {
        uint8_t firstUL = MAC_UL_FIRST_SLOT(stSlaveCtrl.dlSlotNum);
        uint8_t selectUL = firstUL + rand() % ulNum; //random select a UL slot

        // boundary condition test
        //selectUL = 30;
        //selectTrans = (MAC_UL_TRANSACTION_NUM - 1);

        stSlaveCtrl.ulReq.ulSlotIndex = selectUL;
    }
    else
    {
        stSlaveCtrl.ulReq.ulSlotIndex++;
        if(stSlaveCtrl.ulReq.ulSlotIndex >= MAC_DATA_SLOT_NUM_PER_ROUND)
        { 
            APTX_DEBUG("EOS2\n");
            
            stSlaveCtrl.ulReq.ulSlotIndex = 0;
            stSlaveCtrl.ulReq.status |= APTERYX_MAC_SLAVE_UL_STS_UNFINISHED;
            return;
        }
    }
    
    stSlaveCtrl.ulReq.ulStartTime = stSlaveCtrl.master.lastBcnTU +
                                    PLATFORM_MS_TO_TU(transStartOffset) +
                                    macSlaveSlotOffsetTu(stSlaveCtrl.ulReq.ulSlotIndex);
    stSlaveCtrl.ulReq.ulStartTime += (selectTrans * PLATFORM_MS_TO_TU(transUnit));
    stSlaveCtrl.ulReq.ulStartTime += (rand() % 50);

    // Retries (macSlaveScheduleNextUL) must stay inside this slot: the AP only
    // acknowledges uplink in UL slots, and from slot 30 the next one is the NA
    // slot. The end is the slot boundary, not the end of the position grid.
    stSlaveCtrl.ulReq.ulSlotEndTime = stSlaveCtrl.master.lastBcnTU +
                                      macSlaveSlotOffsetTu(stSlaveCtrl.ulReq.ulSlotIndex + 1);
    
    next = platform_time_diff(platform_get_tu(), stSlaveCtrl.ulReq.ulStartTime);
    platform_schlr_add_single(next, macSlaveStartUplinkProc, NULL);
    
    APTX_DEBUG("UL: %d-%d\n", stSlaveCtrl.ulReq.ulSlotIndex, selectTrans);
}

static void macSlaveFinishDownlinkProc(void* pData)
{
    stSlaveCtrl.dlFinishSchID = PLATFORM_INVALID_INDEX;
    platform_rf_stop_rx();
    platform_pm_sleep_unlock();
}

static void macSlaveStartDownlinkProc(void* pData)
{
    uint8_t transStartOffset = (aptx_mac_get_csma_mode() == E_MAC_CSMA_OFF)? MAC_SLOT_TRANS_START_OFFSET: MAC_SLOT_CSMA_TRANS_START_OFFSET;
    int8_t clearCurrent = 0, nextSlotIndex = -1;
    int i;

    if(stSlaveCtrl.state != E_APTX_MAC_SLAVE_STATE_CAMP)
        return;                                 // stopped (or lost sync) after this slot was scheduled

    if(stSlaveCtrl.dlFinishSchID != PLATFORM_INVALID_INDEX)     // previous window still open: this one replaces it
    {
        platform_schlr_remove(stSlaveCtrl.dlFinishSchID);
        platform_pm_sleep_unlock();
    }

    platform_pm_sleep_lock();
    platform_rf_start_rx(aptx_mac_get_channel());

    stSlaveCtrl.dlFinishSchID = platform_schlr_add_single(PLATFORM_MS_TO_TU(MAC_DL_MAX_RX_TIME),
                                                          macSlaveFinishDownlinkProc,
                                                          NULL);

    for(i = 0; i < 32; i++)
    {
        if((stSlaveCtrl.myDLMap >> i) & 0x1)
        {
            if(!clearCurrent)
            {
                stSlaveCtrl.myDLMap &= ~(1 << i);
                clearCurrent = 1;
            }
            else if(nextSlotIndex == -1)
            {
                nextSlotIndex = i;
            }
        }

        if(stSlaveCtrl.myDLMap == 0)
            break;
    }

    stSlaveCtrl.myFirstDL++;
    stSlaveCtrl.myDLNum--;
    
    if(stSlaveCtrl.myDLMap)
    {
        uint32_t nextDLTime = stSlaveCtrl.master.lastBcnTU;

        // Same lead as the first DL slot of the round (macSlaveScheduleDownlink):
        // the AP's first transaction starts right at the transaction offset.
        nextDLTime += macSlaveSlotOffsetTu(nextSlotIndex + 1) + PLATFORM_MS_TO_TU(transStartOffset) - PLATFORM_MS_TO_TU(MAC_DL_PRE_OPEN_RX_TIME);
        nextDLTime = platform_time_diff(platform_get_tu(), nextDLTime);

        platform_schlr_add_single(nextDLTime, macSlaveStartDownlinkProc, NULL);
    }

    //printf("myFirstDL=%d nextSlotIndex=%d\n", stSlaveCtrl.myFirstDL, nextSlotIndex);
    //printf("myDLNum=%d myDLMap=%08X\n", stSlaveCtrl.myDLNum, stSlaveCtrl.myDLMap);
}

static void macSlaveScheduleDownlink()
{
    uint32_t dlStartTime = stSlaveCtrl.master.lastBcnTU + macSlaveSlotOffsetTu(stSlaveCtrl.myFirstDL)
                           + PLATFORM_MS_TO_TU(MAC_SLOT_TRANS_START_OFFSET) - PLATFORM_MS_TO_TU(MAC_DL_PRE_OPEN_RX_TIME);
    uint32_t now = platform_get_tu();
    uint32_t diff;
    
    diff = platform_time_diff(now, dlStartTime);
    platform_schlr_add_single(diff, macSlaveStartDownlinkProc, NULL);
    
    APTX_DEBUG("DL %d-%08X\n", stSlaveCtrl.myFirstDL, stSlaveCtrl.myDLMap);
}

static uint8_t macSlaveCheckDownlink()
{
    uint8_t myDlSlot = 0, first = 0, num = 0;
    int i;

    stSlaveCtrl.myDLMap = 0;

    for(i = 0; i < stSlaveCtrl.dlSlotNum; i++)
    {
        if((stSlaveCtrl.lastSlotMap[i] == aptx_mac_get_my_addr()) || (stSlaveCtrl.lastSlotMap[i] == MAC_BCST_ADDR))
        {
            if(myDlSlot == 0)
            {
                myDlSlot = 1;
                first = i;
            }

            num++;

            stSlaveCtrl.myDLMap |= (1 << i);
        }
    }

    if(myDlSlot)
    {
        stSlaveCtrl.myFirstDL = first + 1;
        stSlaveCtrl.myDLNum = num;

#if 0
        {
            int i;
            uint8_t *pSlotPtr = stSlaveCtrl.lastSlotMap;
            
            printf("        Slot:\n");
            for(i = 0; i < stSlaveCtrl.dlSlotNum; i++)
            {
                if((i % 6) == 0)
                    printf("        | ");
                printf("%08x | ", LOAD_BE_32(pSlotPtr));
                if((i % 6) == 5)
                    printf("\n");
    
                pSlotPtr += 4;
            }
    
            printf("\n");

            APTX_DEBUG("dlmap = %08X\n", stSlaveCtrl.myDLMap);
        }
#endif
        
    }
    else
    {
        stSlaveCtrl.myFirstDL = 0;
        stSlaveCtrl.myDLNum = 0;
    }
    
    return myDlSlot;
}


#endif
