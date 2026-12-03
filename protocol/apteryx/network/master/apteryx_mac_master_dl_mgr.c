#include <stdint.h>
#include <stdlib.h>

#include "apteryx.h"

/* NCP only: an RCP AP takes its DL frames from the PC tool (apteryx_mac_master_dl_rcp.c) */
#if defined(APTERYX_MODE_MASTER) && defined(APTX_AP_MODE_NCP)
#if 0
#include "apteryx_mac_format.h"
#include "apteryx_mac.h"
#include "apteryx_mac_master_dl_mgr.h"
#include "apteryx_network.h"
#endif
//#include "common_util.h"

#define DL_BUFFER_DEBUG

#define DL_REQ_TYPE_NONE            0
#define DL_REQ_TYPE_SINGLE          1
#define DL_REQ_TYPE_STREAM          2

typedef struct
{
    uint8_t frameLen;
    uint8_t* frame;
} ST_REQ_SINGLE_T;

typedef struct
{
    uint8_t frameLen;
    uint8_t* frame;
    uint32_t totalSegNum;
    uint32_t curSegIndex;
    MAC_FILL_DATA_CALLBACK fillData;
    void* cbParam;
} ST_REQ_STREAM_T;

typedef struct
{
    uint8_t type;
    union
    {
        ST_REQ_SINGLE_T singleReq;
        ST_REQ_STREAM_T streamReq;
    };
    void* next;
} ST_DL_REQ_T;

#define DL_DEVICE_STATE_IDLE        0
#define DL_DEVICE_STATE_ACKING      1
#define DL_DEVICE_STATE_ACKED       2

typedef struct
{
    uint32_t addr;
    uint32_t lastAckTime;
    uint8_t reqNum;
    uint8_t nackCount;
    uint8_t state;
    ST_DL_REQ_T* reqList;
    void* next;
} ST_DL_DEVICE_T;


static ST_DL_DEVICE_T* deviceList = NULL;

static ST_DL_REQ_T* dlNewSingleRequest(uint8_t *pFrame, uint8_t frameLen);
static ST_DL_REQ_T* dlNewStreamRequest(uint32_t totalSegNum, MAC_FILL_DATA_CALLBACK fillDataCB, void* pData);
static void dlReleaseRequest(ST_DL_REQ_T *req);

static ST_DL_DEVICE_T* dlNewDevice(uint32_t addr);
static ST_DL_DEVICE_T* dlSearchDevice(uint32_t addr);
static void dlAddDevice(ST_DL_DEVICE_T* dev);
static void dlRemoveDevice(uint32_t addr);
static void dlDeviceAddRequest(ST_DL_DEVICE_T* dev, ST_DL_REQ_T* dlReq);
static void dlDeviceRemoveFirstRequest(ST_DL_DEVICE_T* dev);
static uint8_t dlCalcReqSlotNum(ST_DL_DEVICE_T* dev);
static uint8_t* dlDevicePeekReq(ST_DL_DEVICE_T* dlDevice, uint8_t* len);
static void dlDeviceFinishOneReq(ST_DL_DEVICE_T* dlDevice);
static void dlDeviceAbort(ST_DL_DEVICE_T* dlDevice);
static void dlDeviceAcked(ST_DL_DEVICE_T* dlDevice);
static void dlDebugDeviceList();

static uint8_t dlCalcFrameNum(ST_DL_DEVICE_T* dev);
static uint8_t* dlDevicePeekFrame(uint8_t index, ST_DL_DEVICE_T* dlDevice, uint8_t* len);
static void dlGroupAcked(ST_DL_DEVICE_T* dlDevice, uint8_t ackFrameNum);
static void dlGroupAckFinishFrames(ST_DL_DEVICE_T* dlDevice, uint8_t ackFrameNum);

static void* dlAllocBuffer(int size);
static void dlFreeBuffer(void * buffer);

#ifdef DL_BUFFER_DEBUG
/* A single request takes 2 buffers (req + frame); a 64-chunk image job queues ~130. */
#define BUFFER_ALLOC_LOG_COUNT      256
static uint32_t dlBufferAllocCount = 0;
static uint32_t dlBufferAllocRec[BUFFER_ALLOC_LOG_COUNT][2];
static uint8_t dlBufferLogFullReported = 0;      /* each warning is printed once: console output is blocking */
static uint8_t dlBufferUnloggedReported = 0;
#endif

void dlDebugDumpRequest()
{
    if(deviceList)
    {
        ST_DL_DEVICE_T* dev = deviceList;

        while(dev)
        {
            int i = 0;
            ST_DL_REQ_T* req = dev->reqList;
            
            APTX_DEBUG("[DL] dev %08X req=%d\n", dev->addr, dev->reqNum);
            while(req)
            {
                if(req->type == DL_REQ_TYPE_SINGLE)
                    APTX_DEBUG("    req %d type=SINGLE len=%d\n", i, req->singleReq.frameLen);
                else if(req->type == DL_REQ_TYPE_STREAM)
                    APTX_DEBUG("    req %d type=STREAM\n", i);
                else
                    APTX_DEBUG("unknown type\n");
                

                req = (ST_DL_REQ_T*)req->next;
                i++;
            }

            dev = (ST_DL_DEVICE_T*)dev->next;
        }
    }
    else
        APTX_DEBUG("[DL] empty");
}

static uint8_t dlCalcFrameNum(ST_DL_DEVICE_T* dev)
{
    uint8_t frameNum = 0;
    int i;
    ST_DL_REQ_T* req = dev->reqList;

    for(i = 0; i < dev->reqNum; i++)
    {
        if(req->type == DL_REQ_TYPE_SINGLE)
            frameNum++;
        else if(req->type == DL_REQ_TYPE_STREAM)
        {
            uint32_t segNum = req->streamReq.totalSegNum - req->streamReq.curSegIndex;
            frameNum += segNum;
        }

        req = (ST_DL_REQ_T*)req->next;
        if(req == NULL)
            break;
    }

    return frameNum;
}


uint8_t dlCalcReqSlotNum(ST_DL_DEVICE_T* dev)
{
    int i;
    uint8_t slotNum = 0;
    int reqNum = 0;
    uint8_t transNum = (aptx_mac_get_csma_mode() == E_MAC_CSMA_OFF)? MAC_DL_MAX_TRANSACTION_NUM : MAC_DL_MAX_CSMA_TRANSACTION_NUM;
    ST_DL_REQ_T* req = dev->reqList;
    uint8_t rxLatency = 0;

    if(dev->addr != MAC_BCST_ADDR)
    {
        aptx_dev_table_get_rx_latency(dev->addr, &rxLatency);
        if(rxLatency != 0)
        {
            // Transactions that fit the slot budget when each one waits the ED's
            // RX latency after the previous ACK (see MAC_DL_MAX_TRANSACTION_NUM).
            uint32_t transTime = (rxLatency << 2) + MAC_DL_TRANSACTION_AIR_TIME;
            uint32_t fit = MAC_DL_MAX_TRANSACTION_TIME / transTime;

            if(fit < transNum)
                transNum = (uint8_t)fit;
        }
    }
        
    for(i = 0; i < dev->reqNum; i++)
    {
        if(req->type == DL_REQ_TYPE_SINGLE)
            reqNum++;
        else if(req->type == DL_REQ_TYPE_STREAM)
        {
            uint32_t segNum = req->streamReq.totalSegNum - req->streamReq.curSegIndex;
            reqNum += segNum;
        }

        req = (ST_DL_REQ_T*)req->next;
        if(req == NULL)
            break;
    }
    
    slotNum = ROUND_UP(reqNum, transNum);

    //if(req->type == DL_REQ_TYPE_STREAM) //allocate one more slot for stream type
    //    slotNum++;
    
    //APTX_DEBUG("dev %08X req=%d trans=%d slot=%d\n", dev->addr, reqNum, transNum, slotNum);

    return slotNum;
}

/* Devices considered in one planning pass; more than this wait for the rotation. */
#define DL_PLAN_MAX_DEVICES         64

/* Round skip (spec 4.9): with an active mode > 0 an idle ED wakes only for key
 * beacons. After it receives a data frame (or queues an uplink) it stays awake
 * for MAC_SLAVE_IDLE_ROUND beacons; the AP sees that as the last frame from the
 * ED (DL ACK or uplink, aptx_dev_table_get_last_seen_tu). So the next round may
 * carry DL to an ED only when its beacon is a key beacon, or when the ED was
 * heard within MAC_SLAVE_IDLE_ROUND - 1 rounds (one round of margin); a
 * broadcast only at key beacons. The other devices keep their requests for a
 * later round, without NACK counting. */
#define DL_AWAKE_WINDOW_TU          PLATFORM_MS_TO_TU((uint32_t)(MAC_SLAVE_IDLE_ROUND - 1) * MAC_BEACON_INTERVAL)

static uint8_t dlDeviceAwake(const ST_DL_DEVICE_T* dev, uint8_t keyBeacon, uint32_t now)
{
    uint32_t seen;

    if(keyBeacon)
        return 1;
    if(dev->addr == MAC_BCST_ADDR)
        return 0;
    seen = aptx_dev_table_get_last_seen_tu(dev->addr);
    return (seen != 0) && (platform_time_diff(seen, now) <= DL_AWAKE_WINDOW_TU);
}

static uint32_t dlPlanRotateAddr = 0;   /* last device served in the previous plan: the next plan starts after it */

/* Plan the next round's DL slots. Every device with pending requests asks for
 * ceil(pending / transactions per slot) slots. When the requests fit in
 * MAC_MAX_DL_SLOT_PER_ROUND each device gets what it asked for. Otherwise the
 * slots are dealt one at a time round-robin (water-filling): a device that
 * needs less keeps its small share and the rest is spread over the others, so
 * no device gets more than it needs while another gets nothing. The device the
 * dealing starts from rotates every round, so the remainder slots and, with
 * more devices than slots, the slots themselves move across the devices.
 * bcnCounter / rsMode: counter and active round-skip mode of the beacon that
 * announces the plan; devices that sleep through that round are left out. */
uint8_t aptx_mac_dl_allocate_slots(uint32_t* slotMap, uint32_t bcnCounter, uint8_t rsMode)
{
    ST_DL_DEVICE_T* devs[DL_PLAN_MAX_DEVICES];
    uint8_t need[DL_PLAN_MAX_DEVICES];
    uint8_t given[DL_PLAN_MAX_DEVICES];
    uint8_t n = 0, start = 0, remaining = MAC_MAX_DL_SLOT_PER_ROUND, dlSlotNum = 0;
    uint8_t i, k, pending;
    uint8_t keyBeacon = (rsMode == BCN_ROUND_SKIP_NoSkipping) || aptx_mac_is_key_bcn(bcnCounter, rsMode);
    uint32_t now = platform_get_tu();
    ST_DL_DEVICE_T* dev = deviceList;

    while(dev && (n < DL_PLAN_MAX_DEVICES))
    {
        uint8_t reqSlotNum = dlCalcReqSlotNum(dev);

        if(reqSlotNum == 0)
            APTX_DEBUG("[DL] BUG: no req for device %08lX\n", (unsigned long)dev->addr);
        else if(!dlDeviceAwake(dev, keyBeacon, now))
            ;                                       /* asleep this round: its requests wait */
        else
        {
            devs[n] = dev;
            need[n] = reqSlotNum;
            given[n] = 0;
            n++;
        }
        dev = (ST_DL_DEVICE_T*)dev->next;
    }

    if(n == 0)
        return 0;

    /* rotation: begin with the device after the one served last in the previous plan */
    if(dlPlanRotateAddr)
    {
        for(i = 0; i < n; i++)
        {
            if(devs[i]->addr == dlPlanRotateAddr)
            {
                start = (uint8_t)((i + 1) % n);
                break;
            }
        }
    }

    /* water-filling: one slot per device per pass, skipping devices already satisfied */
    do
    {
        pending = 0;
        for(k = 0; (k < n) && remaining; k++)
        {
            i = (uint8_t)((start + k) % n);
            if(given[i] < need[i])
            {
                given[i]++;
                remaining--;
                if(given[i] < need[i])
                    pending = 1;
            }
        }
    } while(pending && remaining);

    /* next round's starting point: when some device got nothing, continue
     * after the last one served (so the slots walk through all devices);
     * otherwise move on by one device, so the remainder slots rotate. */
    for(i = 0, pending = 0; i < n; i++)
        if(given[i] == 0)
            pending = 1;
    dlPlanRotateAddr = devs[start]->addr;

    /* emit: each device's slots are consecutive, devices in rotation order */
    for(k = 0; k < n; k++)
    {
        i = (uint8_t)((start + k) % n);
        if(given[i] && pending)
            dlPlanRotateAddr = devs[i]->addr;       /* last device that received a slot */
        while(given[i]--)
            slotMap[dlSlotNum++] = devs[i]->addr;
    }

    return dlSlotNum;
}

int aptx_mac_dl_get_device_num(void)
{
    int n = 0;
    ST_DL_DEVICE_T* dev = deviceList;

    while(dev)
    {
        if(dev->reqNum)
            n++;
        dev = (ST_DL_DEVICE_T*)dev->next;
    }

    return n;
}

int aptx_mac_dl_get_total_req_num(void)
{
    int n = 0;
    ST_DL_DEVICE_T* dev;

    for(dev = deviceList; dev; dev = (ST_DL_DEVICE_T*)dev->next)
        n += dev->reqNum;

    return n;
}

int aptx_mac_dl_init()
{
    deviceList = NULL;

#ifdef DL_BUFFER_DEBUG
    dlBufferAllocCount = 0;
    memset(dlBufferAllocRec, 0, sizeof(dlBufferAllocRec));
    dlBufferLogFullReported = 0;
    dlBufferUnloggedReported = 0;
#endif

    return APTX_NO_ERR;
}

int aptx_mac_dl_add_stream(uint32_t addr, uint32_t totalSegNum, MAC_FILL_DATA_CALLBACK fillData, void* pData)
{
    ST_DL_DEVICE_T* dlDevice = NULL;
    ST_DL_REQ_T* req = NULL;
    
    if(deviceList != NULL)
    {
        dlDevice = dlSearchDevice(addr);
    }

    if(!dlDevice)
    {
        dlDevice = dlNewDevice(addr);
        if(!dlDevice)
            return APTX_ERR;
        
        dlAddDevice(dlDevice);
    }
    
    req = dlNewStreamRequest(totalSegNum, fillData, pData);
    if(!req)
    {
        if(dlDevice->reqNum == 0)
            dlRemoveDevice(addr);   /* no empty device for the slot planner */
        return APTX_ERR;            /* out of heap */
    }

    dlDeviceAddRequest(dlDevice, req);

    return APTX_NO_ERR;
}


int aptx_mac_dl_add_req(uint32_t addr, uint8_t *pFrame, uint8_t len)
{
    ST_DL_DEVICE_T* dlDevice = NULL;
    ST_DL_REQ_T* req = NULL;
    
    if(deviceList != NULL)
    {
        dlDevice = dlSearchDevice(addr);
    }

    if(!dlDevice)
    {
        dlDevice = dlNewDevice(addr);
        if(!dlDevice)
            return APTX_ERR;
        
        dlAddDevice(dlDevice);
    }
    
    req = dlNewSingleRequest(pFrame, len);
    if(!req)
    {
        if(dlDevice->reqNum == 0)
            dlRemoveDevice(addr);   /* no empty device for the slot planner */
        return APTX_ERR;            /* out of heap: the caller must retry later */
    }

    dlDeviceAddRequest(dlDevice, req);

    //dlDebugDumpRequest();

    return APTX_NO_ERR;
}

int aptx_mac_dl_get_req_num(uint32_t addr)
{
    ST_DL_DEVICE_T* dlDevice = NULL;

    dlDevice = dlSearchDevice(addr);
    if(dlDevice)
        return dlDevice->reqNum;
    else
        return 0;
}

uint8_t* dlDevicePeekReq(ST_DL_DEVICE_T* dlDevice, uint8_t* len)
{
    ST_DL_REQ_T* firstReq = NULL;
    uint8_t* pDataHdr;
    
    if(!dlDevice)
        return NULL;

    if((!dlDevice->reqNum) || (!dlDevice->reqList))
        return NULL;

    firstReq = dlDevice->reqList;
    if(firstReq->type == DL_REQ_TYPE_SINGLE)
    {
        *len = firstReq->singleReq.frameLen;
        return firstReq->singleReq.frame;
    }
    else
    {
        uint8_t frameLen = 0;
        int result = -1;
        uint8_t* pFrame = firstReq->streamReq.frame;

        if(firstReq->streamReq.frameLen != 0)
        {
            //PLATFORM_PRINTF("r %d\n", firstReq->streamReq.curSegIndex);
            *len = firstReq->streamReq.frameLen;            
            return firstReq->streamReq.frame;
        }
        
        memset(pFrame, 0, APTERYX_MAX_FRAME_LEN);

        //PLATFORM_PRINTF("s %d\n", firstReq->streamReq.curSegIndex);
        result = (firstReq->streamReq.fillData)(dlDevice->addr, firstReq->streamReq.curSegIndex, &pFrame[DATA_FRMAE_PAYLOAD_OFFSET], &frameLen, firstReq->streamReq.cbParam);

        if(result >= 0)
        {
            if(frameLen > 0)
            {                
                firstReq->streamReq.frameLen = frameLen + MAC_FRAME_HDR_LEN + DATA_FRAME_HDR_LEN;

                aptx_mac_fill_frame_header(pFrame, MAC_FRAME_TYPE_DATA, dlDevice->addr);

                pDataHdr = &pFrame[MAC_FRAME_OFFSET_PAYLOAD];
                if(dlDevice->addr != MAC_BCST_ADDR)
                    pDataHdr[DATA_FRAME_HDR_OFFSET_FLAG] |= DATA_FLAG_ACK_REQUEST;
                DATA_FRAME_SET_GROUP_FN(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO], 1);
                DATA_FRAME_SET_GROUP_IDX(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO], 0);
    
                
                *len = firstReq->streamReq.frameLen;
                return firstReq->singleReq.frame;
            }
        }
        else
        {
            // The feeder failed (its stream no longer exists, wrong address ...):
            // drop the request now, otherwise DL slots would be allocated to it
            // and wasted every round. The owner is told like for an abort.
            APTX_INFO("DL stream to %08X dropped: feeder error\n", dlDevice->addr);
            (firstReq->streamReq.fillData)(dlDevice->addr, MAC_DL_SEG_IDX_DROPPED, NULL, 0, firstReq->streamReq.cbParam);
            dlDevice->reqList = firstReq->next;
            dlDevice->reqNum--;
            dlReleaseRequest(firstReq);
        }

        return NULL;
    }

    return NULL;
}

uint8_t* aptx_mac_dl_peek_req(uint32_t addr, uint8_t* len)
{
    ST_DL_DEVICE_T* dlDevice = dlSearchDevice(addr);

    if(!dlDevice)
        return NULL;
    else
        return dlDevicePeekReq(dlDevice, len);
}

void dlDeviceFinishOneReq(ST_DL_DEVICE_T* dlDevice)
{
    ST_DL_REQ_T* firstReq = NULL;
    
    if((!dlDevice->reqNum) || (!dlDevice->reqList))
        return;

    dlDeviceRemoveFirstRequest(dlDevice);
    if(dlDevice->reqNum == 0)
    {
        uint32_t addr = dlDevice->addr;

        dlRemoveDevice(addr);
        aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_DL_QUEUE_EMPTY, addr);   /* all requests to this ED delivered */
    }
}

void aptx_mac_dl_set_slot_start(uint32_t addr, uint8_t start)
{
    ST_DL_DEVICE_T* dlDevice = dlSearchDevice(addr);

    if(!dlDevice)
        return;
    
    if(start)
    {
        dlDevice->nackCount += 0x10;
        //APTX_DEBUG("s %02x\n", dlDevice->nackCount);
    }
    else
    {
    }
}


/* The NCP AP keeps every frame until it is delivered: nothing to do per slot. */
void aptx_mac_dl_slot_begin(uint8_t slotIndex, uint32_t addr)
{
}

void aptx_mac_dl_slot_end(uint8_t slotIndex, uint32_t addr, E_MAC_DL_EXIT_T exitCode)
{
}

void aptx_mac_dl_finish_one_req(uint32_t addr)
{
    ST_DL_DEVICE_T* dlDevice = dlSearchDevice(addr);

    if(!dlDevice)
        return;

    dlDeviceFinishOneReq(dlDevice);
}

static void dlDeviceAbort(ST_DL_DEVICE_T* dlDevice)
{
    ST_DL_REQ_T* req = dlDevice->reqList;
    uint32_t devAddr = dlDevice->addr;
    
    while(req)
    {
        ST_DL_REQ_T* tempReq = req;
        req = req->next;

        if(tempReq->type == DL_REQ_TYPE_STREAM)
            (tempReq->streamReq.fillData)(devAddr, MAC_DL_SEG_IDX_ABORTED, NULL, 0, tempReq->streamReq.cbParam);
        dlReleaseRequest(tempReq);
    }

    dlDevice->reqList = NULL;
    dlDevice->reqNum = 0;
    
    dlRemoveDevice(devAddr);
}

static int dlDeviceNACK(ST_DL_DEVICE_T* dlDevice)
{
    dlDevice->nackCount++;
    if((dlDevice->nackCount & 0xf) > 4)
    {
        if(((dlDevice->nackCount >> 4) & 0xf) > 4)
        {
            uint32_t lostAddr = dlDevice->addr;

            APTX_DEBUG("Device lost %08X\n", lostAddr);
            dlDeviceAbort(dlDevice);    /* stream requests get the ABORTED callback here */

            /* Single-packet requests have no callback, so the network layer learns
             * about the loss from this event (it marks the ED inactive once). */
            aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_DL_DEVICE_LOST, lostAddr);
        }
        else
        {
            APTX_DEBUG("NA %08X\n", dlDevice->addr);
            dlDevice->nackCount = dlDevice->nackCount & 0xf0;
        }
        return APTX_ERR;
    }

    return APTX_NO_ERR;
}

static void dlDeviceAcked(ST_DL_DEVICE_T* dlDevice)
{
    dlDevice->lastAckTime = platform_get_tu();
    aptx_dev_table_heard(dlDevice->addr);       /* the ED got data: it stays awake for MAC_SLAVE_IDLE_ROUND beacons */
    dlDevice->nackCount = 0;
    dlDeviceFinishOneReq(dlDevice);
    dlDevice->state = DL_DEVICE_STATE_IDLE;
}

static void dlGroupAcked(ST_DL_DEVICE_T* dlDevice, uint8_t ackFrameNum)
{
    dlDevice->lastAckTime = platform_get_tu();
    aptx_dev_table_heard(dlDevice->addr);
    dlDevice->nackCount = 0;
    dlGroupAckFinishFrames(dlDevice, ackFrameNum);
    dlDevice->state = DL_DEVICE_STATE_IDLE;
}

static void dlGroupAckFinishFrames(ST_DL_DEVICE_T* dlDevice, uint8_t ackFrameNum)
{
    while(ackFrameNum)
    {
        dlDeviceAcked(dlDevice);
        ackFrameNum--;
    }
}


void aptx_mac_dl_abort_transfer(uint32_t devAddr)
{
    ST_DL_DEVICE_T* dlDevice = dlSearchDevice(devAddr);

    if(dlDevice->state == DL_DEVICE_STATE_ACKING)
    {
        dlDevice->nackCount = 0;
        dlDevice->state = DL_DEVICE_STATE_IDLE;
    }
}

E_MAC_TRANS_STS_T aptx_mac_dl_transfer_one_req(uint32_t devAddr)
{
    uint8_t* pFrame = NULL;
    uint8_t frameLen = 0;
    ST_DL_DEVICE_T* dlDevice = dlSearchDevice(devAddr);
    E_MAC_TRANS_STS_T result = E_MAC_TRANS_STS_ERROR;
    
    if(!dlDevice)
        return E_MAC_TRANS_STS_ERROR;

    if(dlDevice->state == DL_DEVICE_STATE_ACKING)
    {
        result = aptx_mac_check_transaction_finish(NULL);

        if(result == E_MAC_TRANS_STS_FINISHED)
            dlDeviceAcked(dlDevice);
        else if(result == E_MAC_TRANS_STS_TIMEOUT)
        {
            dlDevice->state = DL_DEVICE_STATE_IDLE;

            if(APTX_NO_ERR == dlDeviceNACK(dlDevice))
                result = E_MAC_TRANS_STS_FINISHED;
            else
                result = E_MAC_TRANS_STS_TIMEOUT;
        }
        else if(result == E_MAC_TRANS_STS_WIATING_ACK)
        {
        }

        return result;
    }
    
    pFrame = dlDevicePeekReq(dlDevice, &frameLen);
    if(!pFrame)
    {
        if(dlDevice->reqNum == 0)
            dlRemoveDevice(devAddr);        // its last request was just dropped
        else
            APTX_DEBUG("DL %08X: no data from the feeder this slot\n", devAddr);

        return E_MAC_TRANS_STS_ERROR;
    }

    if(devAddr == MAC_BCST_ADDR)
    {
        if(APTX_NO_ERR == aptx_mac_send_frame(pFrame, frameLen, aptx_mac_get_csma_mode()))
        {
            dlDeviceAcked(dlDevice);
            
            result = E_MAC_TRANS_STS_FINISHED;
        }
        else
        {
            //return dlDeviceNACK(dlDevice);
            if(APTX_NO_ERR == dlDeviceNACK(dlDevice))
                result = E_MAC_TRANS_STS_FINISHED;
            else
                result = E_MAC_TRANS_STS_TIMEOUT;
        }

        return result;
    }
    else
    {
        uint8_t rxLatency = 0;

        if(-1 != aptx_dev_table_get_rx_latency(devAddr, &rxLatency))
        {
            //APTX_DEBUG("L=%d\n", rxLatency);
            uint32_t now = platform_get_tu();

            if(platform_time_diff(dlDevice->lastAckTime, platform_get_tu()) < PLATFORM_MS_TO_TU(rxLatency << 2))
                return E_MAC_TRANS_STS_WIATING_ACK;
        }
        
        aptx_mac_start_transaction(pFrame, frameLen, aptx_mac_get_csma_mode());
        dlDevice->state = DL_DEVICE_STATE_ACKING;

        return E_MAC_TRANS_STS_WIATING_ACK;

        //    status = aptx_mac_do_transaction(pFrame, frameLen, aptx_mac_get_csma_mode());
    }
}


static void dlDeviceRemoveFirstRequest(ST_DL_DEVICE_T* dev)
{
    ST_DL_REQ_T* req = dev->reqList;

    if(req->type == DL_REQ_TYPE_STREAM)
    {
        req->streamReq.frameLen = 0; //transmitted, clear it
        req->streamReq.curSegIndex++;
        if(req->streamReq.curSegIndex < req->streamReq.totalSegNum)
            return;

        (req->streamReq.fillData)(dev->addr, 0, 0, 0, req->streamReq.cbParam); //finish call
    }
    
    dev->reqList = req->next;
    dev->reqNum--;
    dlReleaseRequest(req);
}

static void dlDeviceAddRequest(ST_DL_DEVICE_T* dev, ST_DL_REQ_T* dlReq)
{
    ST_DL_REQ_T* req = dev->reqList;

    if(!dev->reqList)
        dev->reqList = dlReq;
    else
    {
        while(req->next)
            req = (ST_DL_REQ_T*)req->next;

        req->next = dlReq;
    }

    dev->reqNum++;
}

static ST_DL_DEVICE_T* dlNewDevice(uint32_t addr)
{
    ST_DL_DEVICE_T* dev = dlAllocBuffer(sizeof(ST_DL_DEVICE_T));

    if(!dev)
        return NULL;

    memset(dev, 0, sizeof(ST_DL_DEVICE_T));
    dev->addr = addr;
    dev->state = DL_DEVICE_STATE_IDLE;
    
    return dev;
}

static void dlDebugDeviceList()
{
    ST_DL_DEVICE_T* dev = deviceList;

    printf("devlist: ");
    while(dev)
    {
        printf("%08X->", dev->addr);

        dev = dev->next;
    }

    printf("NULL\n");
}

static void dlRemoveDevice(uint32_t addr)
{
    ST_DL_DEVICE_T* dev = deviceList;
    ST_DL_DEVICE_T* remDev = NULL;
    ST_DL_DEVICE_T* prevDev = NULL;
    
    if(dev->addr == addr) 
    {
        //cut the head
        remDev = dev;
        deviceList = dev->next;
    }
    else
    {
        prevDev = dev;
        dev = dev->next;
        
        while(dev)
        {
            if(dev->addr == addr)
            {
                remDev = dev;
                prevDev->next = dev->next;
            }

            prevDev = dev;
            dev = dev->next;
        }
    }

    //printf("rem %08X\n", addr);
    //dlDebugDeviceList();

    if(remDev)
    {
        dlFreeBuffer(remDev);
    }
}


static ST_DL_DEVICE_T* dlSearchDevice(uint32_t addr)
{
    ST_DL_DEVICE_T* dev = deviceList;

    while(dev)
    {
        if(dev->addr == addr)
        {
            return dev;
        }
        
        dev = (ST_DL_DEVICE_T*)dev->next;
    }

    return NULL;
}

static void dlAddDevice(ST_DL_DEVICE_T* newDev)
{
    ST_DL_DEVICE_T* dev = deviceList;

    if(!deviceList)
    {
        deviceList = newDev;
        return;
    }

    while(dev->next != NULL)
        dev = (ST_DL_DEVICE_T*)dev->next;

    dev->next = newDev;
}

static ST_DL_REQ_T* dlNewStreamRequest(uint32_t totalSegNum, MAC_FILL_DATA_CALLBACK fillDataCB, void* pData)
{
    ST_DL_REQ_T* req = dlAllocBuffer(sizeof(ST_DL_REQ_T));
    uint8_t* frameBuf = dlAllocBuffer(APTERYX_MAX_FRAME_LEN);

    //APTX_DEBUG("stream %d\n", totalSegNum);
    
    if(req && frameBuf)
    {
        memset(req, 0, sizeof(ST_DL_REQ_T));
        
        req->type = DL_REQ_TYPE_STREAM;
        req->streamReq.totalSegNum = totalSegNum;
        req->streamReq.curSegIndex = 0;
        req->streamReq.frameLen = 0;
        req->streamReq.frame = frameBuf;
        req->streamReq.fillData = fillDataCB;
        req->streamReq.cbParam = pData;
    }
    else
    {
        if(req)
            dlFreeBuffer(req);
        if(frameBuf)
            dlFreeBuffer(frameBuf);

        req = NULL;
    }

    return req;
}


static ST_DL_REQ_T* dlNewSingleRequest(uint8_t *pFrame, uint8_t frameLen)
{
    ST_DL_REQ_T* req = dlAllocBuffer(sizeof(ST_DL_REQ_T));
    uint8_t* frameBuf = dlAllocBuffer(frameLen);

    //APTX_DEBUG("single %d\n", frameLen);
    
    if(req && frameBuf)
    {
        memset(req, 0, sizeof(ST_DL_REQ_T));
        memset(frameBuf, 0, frameLen);

        req->type = DL_REQ_TYPE_SINGLE;
        req->singleReq.frame = frameBuf;
        req->singleReq.frameLen = frameLen;

        if(pFrame)
            memcpy(req->singleReq.frame, pFrame, frameLen);
    }
    else
    {
        if(req)
            dlFreeBuffer(req);
        if(frameBuf)
            dlFreeBuffer(frameBuf);

        req = NULL;
    }

    return req;
}

static void dlReleaseRequest(ST_DL_REQ_T *req)
{
    if(req)
    {
        if(req->type == DL_REQ_TYPE_SINGLE)
        {
            if(req->singleReq.frame)
                dlFreeBuffer(req->singleReq.frame);
        }
        else if(req->type == DL_REQ_TYPE_STREAM)
        {
            if(req->streamReq.frame)
                dlFreeBuffer(req->streamReq.frame);
        }

        dlFreeBuffer(req);
    }
}

static void* dlAllocBuffer(int size)
{
    uint8_t* buffer = malloc(size);

    if(!buffer)
    {
        /* how much the DL queue holds when the heap runs out: tells the heap size an AP needs */
        uint32_t queued = (uint32_t)aptx_mac_dl_get_total_req_num();

        APTX_INFO("DL malloc fail: %d bytes, %lu frames queued\n", size, (unsigned long)queued);
        return NULL;
    }

#ifdef DL_BUFFER_DEBUG
    int i;
    uint8_t logged = 0;
    
    for(i = 0; i < BUFFER_ALLOC_LOG_COUNT; i++)
    {
        if(dlBufferAllocRec[i][0] == 0)
        {
            dlBufferAllocRec[i][0] = buffer;
            dlBufferAllocRec[i][1] = size;
            dlBufferAllocCount++;
            logged = 1;
            break;
        }
    }

    if(!logged && !dlBufferLogFullReported)
    {
        dlBufferLogFullReported = 1;
        APTX_DEBUG("DL buffer log full (%d entries)\n", BUFFER_ALLOC_LOG_COUNT);
    }
#endif

    return buffer;
}

static void dlFreeBuffer(void * buffer)
{
#ifdef DL_BUFFER_DEBUG
        int i;
        uint8_t logged = 0;
        
        for(i = 0; i < BUFFER_ALLOC_LOG_COUNT; i++)
        {
            if(dlBufferAllocRec[i][0] == (uint32_t)buffer)
            {
                dlBufferAllocRec[i][0] = 0;
                dlBufferAllocRec[i][1] = 0;
                logged = 1;
                break;
            }
        }
    
        if(!logged && !dlBufferUnloggedReported)
        {
            dlBufferUnloggedReported = 1;
            APTX_DEBUG("Free unlogged buffer\n");
        }
#endif

    free(buffer);
}


// Group ACK implementation
typedef enum
{
    E_GACK_STATE_IDLE = 0,
    E_GACK_STATE_TRANSMITTING,
    E_GACK_STATE_WAITING_ACK,
} E_GACK_STATE;

typedef struct
{
    E_GACK_STATE state;
    uint32_t devAddr;
    ST_DL_DEVICE_T* dlDevice;
    uint8_t groupFrameNum;
    uint8_t currFrameIndex;
    uint8_t reqIndex;
} ST_GACK_CTRL_T;

#define GRPOUP_TRAS_MAX_FRAME_NUM       8
static ST_GACK_CTRL_T groupAckCtrl = {0};

E_MAC_TRANS_STS_T aptx_mac_dl_process_group_req(uint32_t addr)
{
    E_MAC_TRANS_STS_T result = E_MAC_TRANS_STS_ERROR;

    switch(groupAckCtrl.state)
    {
        case E_GACK_STATE_IDLE:
        {
            int totalFrameNum = 0;
            ST_DL_DEVICE_T* dlDevice = dlSearchDevice(addr);

            if(!dlDevice)
            {
                goto err_reset_state;
            }

            totalFrameNum = dlCalcFrameNum(dlDevice);
            
            groupAckCtrl.devAddr = addr;
            groupAckCtrl.dlDevice = dlDevice;
            groupAckCtrl.groupFrameNum = totalFrameNum > GRPOUP_TRAS_MAX_FRAME_NUM ? GRPOUP_TRAS_MAX_FRAME_NUM : totalFrameNum;
            groupAckCtrl.currFrameIndex = 0;
            groupAckCtrl.state = E_GACK_STATE_TRANSMITTING;
            result = E_MAC_TRANS_STS_GROUP_XFERING;
        }
        break;

        case E_GACK_STATE_TRANSMITTING:
        {
            uint8_t frameLen = 0;
            uint8_t* pFrame = dlDevicePeekFrame(groupAckCtrl.currFrameIndex, groupAckCtrl.dlDevice, &frameLen);
            uint8_t* pDataHdr;
            uint8_t reqAck = (groupAckCtrl.currFrameIndex == (groupAckCtrl.groupFrameNum - 1)) ? 1 : 0;
            
            if(!pFrame)
            {
                APTX_DEBUG("BUG!! nothing to UL\n");
                goto err_reset_state;
            }

            aptx_mac_fill_frame_header(pFrame, MAC_FRAME_TYPE_DATA, groupAckCtrl.devAddr);

            pDataHdr = &pFrame[MAC_FRAME_OFFSET_PAYLOAD];
            if(reqAck)
                pDataHdr[DATA_FRAME_HDR_OFFSET_FLAG] |= DATA_FLAG_ACK_REQUEST;
            else
                pDataHdr[DATA_FRAME_HDR_OFFSET_FLAG] &= ~DATA_FLAG_ACK_REQUEST;
            DATA_FRAME_SET_GROUP_FN(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO], groupAckCtrl.groupFrameNum);
            DATA_FRAME_SET_GROUP_IDX(pDataHdr[DATA_FRAME_HDR_OFFSET_GROUP_INFO], groupAckCtrl.currFrameIndex);


            if(APTX_NO_ERR != aptx_mac_group_ack_send_frame(pFrame, frameLen, aptx_mac_get_csma_mode(), reqAck))
            {
                goto err_reset_state;
            }

            APTX_DEBUG("G %d/%d\n", groupAckCtrl.currFrameIndex, groupAckCtrl.groupFrameNum);
            
            groupAckCtrl.currFrameIndex++;
            if(groupAckCtrl.currFrameIndex == groupAckCtrl.groupFrameNum)
            {
                groupAckCtrl.state = E_GACK_STATE_WAITING_ACK;
            }
        }
        break;

        case E_GACK_STATE_WAITING_ACK:
            result = aptx_mac_check_group_ack();
            
            if(result == E_MAC_TRANS_STS_FINISHED)
            {
                //APTX_DEBUG("FG %x %x\n", groupAckCtrl.dlDevice->addr, )
                dlGroupAcked(groupAckCtrl.dlDevice, groupAckCtrl.groupFrameNum);

                memset(&groupAckCtrl, 0, sizeof(groupAckCtrl));
                groupAckCtrl.state = E_GACK_STATE_IDLE;
            }
            else if(result == E_MAC_TRANS_STS_TIMEOUT)
            {
                APTX_DEBUG("G TO\n");
                if(APTX_NO_ERR == dlDeviceNACK(groupAckCtrl.dlDevice))
                    result = E_MAC_TRANS_STS_GROUP_XFERING;
                else
                    result = E_MAC_TRANS_STS_TIMEOUT;

                memset(&groupAckCtrl, 0, sizeof(groupAckCtrl));
                groupAckCtrl.state = E_GACK_STATE_IDLE;
            }
            else if(result == E_MAC_TRANS_STS_WIATING_ACK)
            {
            }
        break;
    }
    
    return result;

err_reset_state:
    memset(&groupAckCtrl, 0, sizeof(groupAckCtrl));
    return E_MAC_TRANS_STS_ERROR;
}

void aptx_mac_dl_abort_group(uint32_t addr)
{
    APTX_DEBUG("AG %x\n", addr);
}

static uint8_t* dlDevicePeekFrame(uint8_t peekIndex, ST_DL_DEVICE_T* dlDevice, uint8_t* len)
{
    ST_DL_REQ_T* req = NULL;
    uint8_t* pDataHdr;
    int i;
    uint8_t totalFrameNum = dlCalcFrameNum(dlDevice);
    uint8_t frameIndex = 0;
    
    if(!dlDevice)
        return NULL;

    if((!dlDevice->reqNum) || (!dlDevice->reqList) || (totalFrameNum == 0))
        return NULL;

    if(peekIndex >= totalFrameNum)
        return NULL;

    //APTX_DEBUG("peek %d\n", peekIndex);
   
    req = dlDevice->reqList;
    while(1)
    {
        if(req->type == DL_REQ_TYPE_SINGLE)
        {
            if(frameIndex == peekIndex)
            {
                *len = req->singleReq.frameLen;
                return req->singleReq.frame;
            }

            frameIndex++;
        }
        else
        {
            uint32_t residue = req->streamReq.totalSegNum - req->streamReq.curSegIndex;
            
            if((frameIndex + residue) >= peekIndex)
            {
                uint8_t* pFrame = req->streamReq.frame;
                int result = -1;
                uint8_t frameLen = 0;
                uint16_t segIndex = peekIndex - frameIndex + req->streamReq.curSegIndex;
                
                memset(pFrame, 0, APTERYX_MAX_FRAME_LEN);
                result = (req->streamReq.fillData)(dlDevice->addr, segIndex, &pFrame[DATA_FRMAE_PAYLOAD_OFFSET], &frameLen, req->streamReq.cbParam);
                APTX_DEBUG("SI %d\n", segIndex);
                
                if((result >= 0) && (frameLen > 0))
                {     
                    req->streamReq.frameLen = frameLen + MAC_FRAME_HDR_LEN + DATA_FRAME_HDR_LEN;
                    *len = req->streamReq.frameLen;

                    return req->singleReq.frame;
                }
                else
                {
                    APTX_DEBUG("oh\n");
                    return NULL;
                }
            }

            frameIndex += residue;
        }

        req = req->next;
        if(!req)
            return NULL;
    }


#if 0

    req = dlDevice->reqList;
    for(i = 0; i < index; i++)
    {
       req = (ST_DL_REQ_T*)req->next;
       if(!req)
       {
           APTX_DEBUG("BUG!! null req\n");
           return NULL;
       }
    }


    if(req->type == DL_REQ_TYPE_SINGLE)
    {
        *len = req->singleReq.frameLen;
        return req->singleReq.frame;
    }
    else
    {
        uint8_t frameLen = 0;
        int result = -1;
        uint8_t* pFrame = req->streamReq.frame;

        if(req->streamReq.frameLen != 0)
        {
            *len = req->streamReq.frameLen;            
            return req->streamReq.frame;
        }
        
        memset(pFrame, 0, APTERYX_MAX_FRAME_LEN);

        result = (req->streamReq.fillData)(dlDevice->addr, req->streamReq.curSegIndex, &pFrame[DATA_FRMAE_PAYLOAD_OFFSET], &frameLen, req->streamReq.cbParam);
        if(result >= 0)
        {
            if(frameLen > 0)
            {                
                req->streamReq.frameLen = frameLen + MAC_FRAME_HDR_LEN + DATA_FRAME_HDR_LEN;
                *len = req->streamReq.frameLen;
                return req->singleReq.frame;
            }
        }
        
        return NULL;
    }
#endif

    return NULL;

}


#endif //APTERYX_MODE_MASTER
