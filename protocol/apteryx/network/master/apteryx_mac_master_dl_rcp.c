#include <stdint.h>
#include <string.h>

#include "apteryx.h"

/*
 * DL manager of an RCP AP (spec 6.13). The PC tool keeps every DL frame of a
 * job; the AP keeps a demand table (frames each ED still needs), plans the
 * round from it like the NCP manager does from its queue, and asks the tool
 * for the frames of one DL slot at a time, APTX_RCP_BUF_SLOTS slots ahead. The
 * frames go into a fixed pool, one list per ED that runs across the ED's
 * consecutive slots of the round; whatever is left after the ED's last slot is
 * dropped and the tool supplies it again. The AP's own downlink (join
 * responses, console commands) has a separate quota in the same pool and is
 * kept until delivered.
 *
 * Same interface as apteryx_mac_master_dl_mgr.c for apteryx_mac_master.c;
 * aptx_mac_dl_peek_req / finish_one_req and the group ACK functions are not
 * used by it and not provided.
 */
#if defined(APTERYX_MODE_MASTER) && defined(APTX_AP_MODE_RCP)

#define RCP_NONE                    0xFF        /* end of a frame list, no slot count yet */
#define RCP_POOL_TOOL_FRAMES        (APTX_RCP_BUF_SLOTS * MAC_DL_MAX_TRANSACTION_NUM)
#define RCP_POOL_FRAMES             (RCP_POOL_TOOL_FRAMES + APTX_RCP_LOCAL_FRAMES)
#define RCP_FRAME_MAX_LEN           (MAC_FRAME_HDR_LEN + DATA_FRAME_HDR_LEN + NWK_PKT_MAX_LEN)     /* 235 */

#if RCP_POOL_FRAMES >= RCP_NONE
#error "RCP frame pool too large for 8-bit indexes"
#endif

typedef struct
{
    uint8_t len;                /* 0 = free */
    uint8_t next;               /* next frame of the same list, RCP_NONE = last */
    uint8_t sent;               /* transmitted at least once without an ACK */
    uint8_t frame[RCP_FRAME_MAX_LEN];
} ST_RCP_FRAME_T;

#define RCP_DEV_IDLE                0
#define RCP_DEV_ACKING              1

typedef struct
{
    uint32_t addr;              /* 0 = free entry */
    uint32_t lastSeen;          /* tu of the last uplink or DL ACK, 0 = unknown */
    uint32_t lastAckTime;
    uint16_t demand;            /* tool frames not acknowledged yet (spec 6.13 DL_DEMAND) */
    uint8_t rxLatency;
    uint8_t nackCount;          /* b[3:0] NACKs in the slot, b[7:4] slots: as the NCP manager */
    uint8_t state;              /* RCP_DEV_* */
    uint8_t inFlightLocal;      /* the frame waiting for its ACK is a local one */
    uint8_t slotsLeft;          /* DL slots of the planned round still to end */
    uint8_t localHead, localTail, localNum;
    uint8_t toolHead, toolTail, toolNum;
} ST_RCP_DEV_T;

#define RCP_SLOT_NONE               0           /* no fetch for this slot */
#define RCP_SLOT_OPEN               1           /* fetch sent: frames may come until the slot ends */
#define RCP_SLOT_CLOSED             2

typedef struct
{
    uint32_t addr;              /* slot owner */
    uint8_t fetchId;
    uint8_t state;              /* RCP_SLOT_* */
    uint8_t max;                /* frames asked for */
    uint8_t count;              /* frames the tool announced, RCP_NONE = none arrived yet */
    uint8_t received;           /* frames stored, = the next index expected */
    uint8_t ended;              /* the slot has run */
} ST_RCP_SLOT_T;

/* Frames a DL slot really carries, learned from slots that used their whole
 * budget (ended on time, abort or the transaction limit): exponential average
 * in 1/16 frames, 1/8 weight per slot. The theoretical transactions per slot
 * (rxLatency and air time only) are about 19, but a slot of 200 ms carries
 * 10-13 on ER8130; planning and fetching with 19 had the AP return a quarter
 * of the frames it fetched at the ED's last slot of the round. */
#define RCP_CAP_SHIFT               4
#define RCP_CAP_WEIGHT_SHIFT        3

static uint16_t rcpSlotCap = MAC_DL_MAX_TRANSACTION_NUM << RCP_CAP_SHIFT;
static uint8_t rcpSlotTrans;                    /* transactions completed in the running slot */

static ST_RCP_FRAME_T rcpPool[RCP_POOL_FRAMES];
static ST_RCP_DEV_T rcpDev[APTX_RCP_MAX_DEVICES];
static ST_RCP_SLOT_T rcpSlot[MAC_MAX_DL_SLOT_PER_ROUND];
static uint8_t rcpSlotNum;                      /* DL slots of the planned round */
static uint32_t rcpBcnCounter;                  /* beacon counter of the planned round */
static uint8_t rcpCurSlot;                      /* running DL slot, 0 = none */
static uint8_t rcpSlotAcked;                    /* tool frames acknowledged in the running slot */
static uint8_t rcpFetchId;                      /* last fetch id issued, 1..255 */
static uint8_t rcpToolNum;                      /* tool frames in the pool */
static uint8_t rcpLocalNum;                     /* local frames in the pool */
static uint32_t rcpLostAddr;                    /* ED declared lost in the running slot */
static uint8_t rcpAbortWhileAcking;             /* the running slot was cut while a frame waited for its ACK */
static uint32_t dlPlanRotateAddr;               /* last device served in the previous plan */
static MAC_DL_RCP_FETCH_CB rcpFetchCb;
static MAC_DL_RCP_RESULT_CB rcpResultCb;

/* The frame aptx_nwk_send_data() hands to aptx_mac_dl_add_req() between
 * aptx_mac_dl_rcp_data_begin() and _end() belongs to this fetch. */
static struct
{
    uint8_t active;
    uint8_t stored;
    uint32_t seq;
    ST_RCP_SLOT_T* slot;
    ST_RCP_DEV_T* dev;
} rcpData;

static ST_RCP_DEV_T* rcpFindDev(uint32_t addr)
{
    int i;

    if(addr == 0)
        return NULL;

    for(i = 0; i < APTX_RCP_MAX_DEVICES; i++)
        if(rcpDev[i].addr == addr)
            return &rcpDev[i];

    return NULL;
}

/* A new entry starts from what the AP heard from the ED lately, if anything. */
static ST_RCP_DEV_T* rcpNewDev(uint32_t addr)
{
    ST_RCP_DEV_T* dev = NULL;
    int i;

    for(i = 0; i < APTX_RCP_MAX_DEVICES; i++)
    {
        if(rcpDev[i].addr == 0)
        {
            dev = &rcpDev[i];
            break;
        }
    }

    if(!dev)
        return NULL;

    memset(dev, 0, sizeof(*dev));
    dev->addr = addr;
    dev->localHead = dev->localTail = RCP_NONE;
    dev->toolHead = dev->toolTail = RCP_NONE;
    if(addr != MAC_BCST_ADDR)
        aptx_dev_table_rcp_recent(addr, &dev->rxLatency, &dev->lastSeen);

    return dev;
}

static uint8_t rcpDevEmpty(const ST_RCP_DEV_T* dev)
{
    return (dev->demand == 0) && (dev->localNum == 0) && (dev->toolNum == 0);
}

/* Free an entry with nothing to send, unless a frame is still waiting for its
 * ACK or the ED owns DL slots still to come in this round. */
static void rcpFreeDevIfIdle(ST_RCP_DEV_T* dev)
{
    if(rcpDevEmpty(dev) && (dev->state == RCP_DEV_IDLE) && (dev->slotsLeft == 0))
        dev->addr = 0;
}

static uint8_t rcpAllocFrame(void)
{
    uint8_t i;

    for(i = 0; i < RCP_POOL_FRAMES; i++)
        if(rcpPool[i].len == 0)
            return i;

    return RCP_NONE;
}

static void rcpListAppend(uint8_t* head, uint8_t* tail, uint8_t idx)
{
    rcpPool[idx].next = RCP_NONE;
    if(*tail == RCP_NONE)
        *head = idx;
    else
        rcpPool[*tail].next = idx;
    *tail = idx;
}

static void rcpListPop(uint8_t* head, uint8_t* tail)
{
    uint8_t idx = *head;

    if(idx == RCP_NONE)
        return;

    *head = rcpPool[idx].next;
    if(*head == RCP_NONE)
        *tail = RCP_NONE;
    rcpPool[idx].len = 0;
}

/* Drop the ED's tool frames, except one still waiting for its ACK. */
static void rcpDropTool(ST_RCP_DEV_T* dev)
{
    uint8_t keep = (dev->state == RCP_DEV_ACKING) && !dev->inFlightLocal;

    while(dev->toolNum > (keep ? 1 : 0))
    {
        if(keep)
        {
            /* the head is in flight: drop from the second frame on */
            uint8_t second = rcpPool[dev->toolHead].next;

            rcpPool[dev->toolHead].next = rcpPool[second].next;
            if(dev->toolTail == second)
                dev->toolTail = dev->toolHead;
            rcpPool[second].len = 0;
        }
        else
            rcpListPop(&dev->toolHead, &dev->toolTail);

        dev->toolNum--;
        rcpToolNum--;
    }
}

static void rcpDropLocal(ST_RCP_DEV_T* dev)
{
    while(dev->localNum)
    {
        rcpListPop(&dev->localHead, &dev->localTail);
        dev->localNum--;
        rcpLocalNum--;
    }
}

/* Transactions one DL slot may hold for this ED (as dlCalcReqSlotNum of the NCP manager) */
static uint8_t rcpTransLimit(const ST_RCP_DEV_T* dev)
{
    uint8_t transNum = (aptx_mac_get_csma_mode() == E_MAC_CSMA_OFF) ? MAC_DL_MAX_TRANSACTION_NUM : MAC_DL_MAX_CSMA_TRANSACTION_NUM;

    if((dev->addr != MAC_BCST_ADDR) && (dev->rxLatency != 0))
    {
        uint32_t fit = MAC_DL_MAX_TRANSACTION_TIME / (((uint32_t)dev->rxLatency << 2) + MAC_DL_TRANSACTION_AIR_TIME);

        if(fit < transNum)
            transNum = (uint8_t)fit;
    }

    return transNum;
}

/* Frames a slot of this ED is expected to carry: the measured average, at most the limit */
static uint8_t rcpTransPerSlot(const ST_RCP_DEV_T* dev)
{
    uint8_t limit = rcpTransLimit(dev);
    uint8_t cap = (uint8_t)((rcpSlotCap + (1 << (RCP_CAP_SHIFT - 1))) >> RCP_CAP_SHIFT);

    if(cap == 0)
        cap = 1;
    return (cap < limit) ? cap : limit;
}

static void rcpLearnSlotCap(uint8_t trans)
{
    int32_t target = (int32_t)trans << RCP_CAP_SHIFT;

    rcpSlotCap = (uint16_t)((int32_t)rcpSlotCap + ((target - (int32_t)rcpSlotCap) >> RCP_CAP_WEIGHT_SHIFT));
}

/* Round skip (spec 4.9), as dlDeviceAwake of the NCP manager */
#define DL_AWAKE_WINDOW_TU          PLATFORM_MS_TO_TU((uint32_t)(MAC_SLAVE_IDLE_ROUND - 1) * MAC_BEACON_INTERVAL)

static uint8_t rcpDevAwake(const ST_RCP_DEV_T* dev, uint8_t keyBeacon, uint32_t now)
{
    if(keyBeacon)
        return 1;
    if(dev->addr == MAC_BCST_ADDR)
        return 0;
    return (dev->lastSeen != 0) && (platform_time_diff(dev->lastSeen, now) <= DL_AWAKE_WINDOW_TU);
}

/* Pool entries promised to open fetches whose frames have not arrived */
static uint8_t rcpReserved(uint32_t addr)
{
    uint8_t i, n = 0;

    for(i = 0; i < rcpSlotNum; i++)
    {
        ST_RCP_SLOT_T* s = &rcpSlot[i];
        uint8_t expect;

        if((s->state != RCP_SLOT_OPEN) || (addr && (s->addr != addr)))
            continue;
        expect = (s->count == RCP_NONE) ? s->max : s->count;
        if(expect > s->received)
            n += expect - s->received;
    }

    return n;
}

static void rcpFetch(uint8_t slotIndex)
{
    ST_RCP_SLOT_T* s = &rcpSlot[slotIndex - 1];
    ST_RCP_DEV_T* dev = rcpFindDev(s->addr);
    int32_t unasked, freeEntries, held, ahead = 0;
    uint8_t max, perSlot, i;

    if(!dev)
        return;

    /* frames of this ED in the AP or on their way that its slots before this one will not
     * carry (a slot that carried less than expected leaves them for the next) */
    perSlot = rcpTransPerSlot(dev);
    held = (int32_t)dev->toolNum + rcpReserved(dev->addr);
    for(i = 0; i + 1 < slotIndex; i++)
        if((rcpSlot[i].addr == dev->addr) && !rcpSlot[i].ended)
            ahead += perSlot;
    held -= ahead;

    unasked = (int32_t)dev->demand - dev->toolNum - rcpReserved(dev->addr);
    freeEntries = (int32_t)RCP_POOL_TOOL_FRAMES - rcpToolNum - rcpReserved(0);
    max = perSlot;
    if(max < rcpTransLimit(dev))
        max++;                      /* one frame of headroom: a slot that carries it raises the estimate */
    if(held > 0)
        max = (held < max) ? (uint8_t)(max - held) : 0;
    if(unasked < max)
        max = (unasked > 0) ? (uint8_t)unasked : 0;
    if(freeEntries < max)
        max = (freeEntries > 0) ? (uint8_t)freeEntries : 0;
    if(max == 0)
        return;                     /* the slot sends what the ED already has */

    rcpFetchId = (uint8_t)((rcpFetchId % 255) + 1);
    s->fetchId = rcpFetchId;
    s->state = RCP_SLOT_OPEN;
    s->max = max;
    s->count = RCP_NONE;
    s->received = 0;

    if(rcpFetchCb)
        (rcpFetchCb)(s->fetchId, rcpBcnCounter, slotIndex, s->addr, max);
}

/* The running slot of this ED still expects frames from the tool. */
static uint8_t rcpWaitingData(const ST_RCP_DEV_T* dev)
{
    ST_RCP_SLOT_T* s;

    if((rcpCurSlot == 0) || (rcpCurSlot > rcpSlotNum))
        return 0;

    s = &rcpSlot[rcpCurSlot - 1];
    return (s->state == RCP_SLOT_OPEN) && (s->addr == dev->addr) &&
           ((s->count == RCP_NONE) || (s->received < s->count));
}

/* Local frames go first, then the tool's */
static uint8_t rcpHead(const ST_RCP_DEV_T* dev, uint8_t* isLocal)
{
    *isLocal = (dev->localHead != RCP_NONE);
    return *isLocal ? dev->localHead : dev->toolHead;
}

static void rcpAcked(ST_RCP_DEV_T* dev)
{
    uint32_t now = platform_get_tu();

    dev->lastAckTime = now;
    dev->lastSeen = now;            /* the ED got data: it stays awake for MAC_SLAVE_IDLE_ROUND beacons */
    dev->nackCount = 0;
    dev->state = RCP_DEV_IDLE;

    if(dev->inFlightLocal)
    {
        if(dev->localNum)
        {
            rcpListPop(&dev->localHead, &dev->localTail);
            dev->localNum--;
            rcpLocalNum--;
        }
    }
    else if(dev->toolNum)
    {
        rcpListPop(&dev->toolHead, &dev->toolTail);
        dev->toolNum--;
        rcpToolNum--;
        rcpSlotAcked++;
        if(dev->demand)
            dev->demand--;
    }

    if(rcpDevEmpty(dev))
        aptx_event_post(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_DL_QUEUE_EMPTY, dev->addr);   /* nothing more for this ED */
}

static void rcpMarkSent(ST_RCP_DEV_T* dev)
{
    uint8_t idx = dev->inFlightLocal ? dev->localHead : dev->toolHead;

    if(idx != RCP_NONE)
        rcpPool[idx].sent = 1;
}

/* NACK counting of the NCP manager: more than 4 NACKs end the slot, and that
 * in more than 4 slots in a row gives the ED up. The tool learns it from
 * ESL_APRPT_DL_RESULT (spec 6.13); no ESL_APRPT_ED_LOST_CONN is sent. */
static int rcpNack(ST_RCP_DEV_T* dev)
{
    dev->nackCount++;
    if((dev->nackCount & 0xf) <= 4)
        return APTX_NO_ERR;

    if(((dev->nackCount >> 4) & 0xf) > 4)
    {
        APTX_DEBUG("Device lost %08lX\n", (unsigned long)dev->addr);
        rcpLostAddr = dev->addr;
        rcpDropTool(dev);
        rcpDropLocal(dev);
        dev->demand = 0;
        dev->slotsLeft = 0;
        dev->addr = 0;
    }
    else
    {
        APTX_DEBUG("NA %08lX\n", (unsigned long)dev->addr);
        dev->nackCount &= 0xf0;
    }

    return APTX_ERR;
}

int aptx_mac_dl_init()
{
    memset(rcpPool, 0, sizeof(rcpPool));
    memset(rcpDev, 0, sizeof(rcpDev));
    memset(rcpSlot, 0, sizeof(rcpSlot));
    memset(&rcpData, 0, sizeof(rcpData));
    rcpSlotNum = 0;
    rcpCurSlot = 0;
    rcpToolNum = 0;
    rcpLocalNum = 0;
    rcpLostAddr = 0;
    dlPlanRotateAddr = 0;

    return APTX_NO_ERR;
}

void aptx_mac_dl_rcp_register(MAC_DL_RCP_FETCH_CB fetchCb, MAC_DL_RCP_RESULT_CB resultCb)
{
    rcpFetchCb = fetchCb;
    rcpResultCb = resultCb;
}

void aptx_mac_dl_rcp_reset(void)
{
    int i;

    for(i = 0; i < APTX_RCP_MAX_DEVICES; i++)
    {
        ST_RCP_DEV_T* dev = &rcpDev[i];

        if(dev->addr == 0)
            continue;
        rcpDropTool(dev);
        dev->demand = 0;
        dev->slotsLeft = 0;
        rcpFreeDevIfIdle(dev);
    }

    memset(rcpSlot, 0, sizeof(rcpSlot));
    memset(&rcpData, 0, sizeof(rcpData));
    rcpSlotNum = 0;                 /* the slots left in this round run with local frames only */
    rcpCurSlot = 0;
    rcpLostAddr = 0;
}

int aptx_mac_dl_rcp_set_demand(uint32_t addr, uint16_t frames, uint8_t rxLatency, uint32_t lastSeenTu)
{
    ST_RCP_DEV_T* dev = rcpFindDev(addr);

    if(addr == 0)
        return APTX_ERR;

    if(!dev)
    {
        if(frames == 0)
            return APTX_NO_ERR;

        dev = rcpNewDev(addr);
        if(!dev)
            return APTX_ERR;

        /* the tool's view of the ED, unless the AP heard it more recently */
        if((dev->lastSeen == 0) || ((lastSeenTu != 0) && ((int32_t)(lastSeenTu - dev->lastSeen) > 0)))
        {
            dev->lastSeen = lastSeenTu;
            dev->rxLatency = rxLatency;
        }
    }

    dev->demand = frames;
    if(frames == 0)
    {
        rcpDropTool(dev);           /* cancelled: the tool keeps nothing for this ED */
        rcpFreeDevIfIdle(dev);
    }

    return APTX_NO_ERR;
}

E_MAC_DL_RCP_DATA_T aptx_mac_dl_rcp_data_begin(uint8_t fetchId, uint8_t index, uint8_t count, uint32_t seq, uint32_t* outAddr)
{
    ST_RCP_SLOT_T* s = NULL;
    ST_RCP_DEV_T* dev;
    uint8_t i;

    memset(&rcpData, 0, sizeof(rcpData));

    if(fetchId == 0)
        return E_MAC_DL_RCP_DATA_REFUSED;

    for(i = 0; i < rcpSlotNum; i++)
    {
        if((rcpSlot[i].state == RCP_SLOT_OPEN) && (rcpSlot[i].fetchId == fetchId))
        {
            s = &rcpSlot[i];
            break;
        }
    }

    if(!s)
        return E_MAC_DL_RCP_DATA_REFUSED;       /* unknown, or its slot is over */

    dev = rcpFindDev(s->addr);
    if(!dev)
        return E_MAC_DL_RCP_DATA_REFUSED;       /* the ED was given up */

    if(count == 0)
    {
        /* the tool has nothing more for this ED than what it handed over already */
        s->count = 0;
        dev->demand = dev->toolNum;
        return E_MAC_DL_RCP_DATA_DONE;
    }

    if(s->count == RCP_NONE)
        s->count = (count < s->max) ? count : s->max;

    if(index < s->received)
        return E_MAC_DL_RCP_DATA_DONE;          /* stored already: the tool missed the ack */

    if((index != s->received) || (index >= s->count) || (rcpToolNum >= RCP_POOL_TOOL_FRAMES))
        return E_MAC_DL_RCP_DATA_REFUSED;

    rcpData.active = 1;
    rcpData.seq = seq;
    rcpData.slot = s;
    rcpData.dev = dev;
    *outAddr = dev->addr;

    return E_MAC_DL_RCP_DATA_STORE;
}

int aptx_mac_dl_rcp_data_end(void)
{
    int result = rcpData.stored ? APTX_NO_ERR : APTX_ERR;

    memset(&rcpData, 0, sizeof(rcpData));
    return result;
}

/* A built MAC frame: a tool frame between data_begin and data_end, otherwise
 * the AP's own (join response, console command) for its local quota. */
int aptx_mac_dl_add_req(uint32_t addr, uint8_t *pFrame, uint8_t len)
{
    ST_RCP_DEV_T* dev;
    uint8_t idx;

    if((len == 0) || (len > RCP_FRAME_MAX_LEN))
        return APTX_ERR;

    if(rcpData.active)
    {
        dev = rcpData.dev;
        if(dev->addr != addr)
            return APTX_ERR;

        idx = rcpAllocFrame();
        if(idx == RCP_NONE)
            return APTX_ERR;

        memcpy(rcpPool[idx].frame, pFrame, len);
        if(rcpData.seq != 0)
            PUT_BE_32(&rcpPool[idx].frame[MAC_FRAME_HDR_OFFSET_SeqNo], rcpData.seq);    /* resent: the ED knows this number */
        rcpPool[idx].len = len;
        rcpPool[idx].sent = 0;
        rcpListAppend(&dev->toolHead, &dev->toolTail, idx);
        dev->toolNum++;
        rcpToolNum++;
        rcpData.slot->received++;
        rcpData.stored = 1;

        return APTX_NO_ERR;
    }

    if(rcpLocalNum >= APTX_RCP_LOCAL_FRAMES)
        return APTX_ERR;

    dev = rcpFindDev(addr);
    if(!dev)
    {
        dev = rcpNewDev(addr);
        if(!dev)
            return APTX_ERR;
    }

    idx = rcpAllocFrame();
    if(idx == RCP_NONE)
    {
        rcpFreeDevIfIdle(dev);
        return APTX_ERR;
    }

    memcpy(rcpPool[idx].frame, pFrame, len);
    rcpPool[idx].len = len;
    rcpPool[idx].sent = 0;
    rcpListAppend(&dev->localHead, &dev->localTail, idx);
    dev->localNum++;
    rcpLocalNum++;

    return APTX_NO_ERR;
}

int aptx_mac_dl_add_stream(uint32_t addr, uint32_t totalLen, MAC_FILL_DATA_CALLBACK fillData, void* pData)
{
    return APTX_ERR;                /* no data stream on an RCP AP (spec 6.13) */
}

/* Plan the next round: the NCP planner's water-filling and rotation, with the
 * frames each ED needs taken from the demand table plus its local frames. The
 * pool holds no tool frames now (they never outlive the ED's last slot), so
 * the demand counts are exactly what is still to send. Then fetch the first
 * APTX_RCP_BUF_SLOTS slots. */
uint8_t aptx_mac_dl_allocate_slots(uint32_t* slotMap, uint32_t bcnCounter, uint8_t rsMode)
{
    ST_RCP_DEV_T* devs[APTX_RCP_MAX_DEVICES];
    uint8_t need[APTX_RCP_MAX_DEVICES];
    uint8_t given[APTX_RCP_MAX_DEVICES];
    uint8_t n = 0, start = 0, remaining = MAC_MAX_DL_SLOT_PER_ROUND, dlSlotNum = 0;
    uint8_t i, k, pending;
    uint8_t keyBeacon = (rsMode == BCN_ROUND_SKIP_NoSkipping) || aptx_mac_is_key_bcn(bcnCounter, rsMode);
    uint32_t now = platform_get_tu();
    int d;

    memset(rcpSlot, 0, sizeof(rcpSlot));
    rcpSlotNum = 0;
    rcpCurSlot = 0;
    rcpBcnCounter = bcnCounter;

    for(d = 0; d < APTX_RCP_MAX_DEVICES; d++)
    {
        ST_RCP_DEV_T* dev = &rcpDev[d];
        uint16_t frames;

        if(dev->addr == 0)
            continue;

        dev->slotsLeft = 0;
        rcpDropTool(dev);           /* none expected: a slot that never ran */
        if(rcpDevEmpty(dev))
        {
            rcpFreeDevIfIdle(dev);
            continue;
        }

        if(!rcpDevAwake(dev, keyBeacon, now))
            continue;               /* asleep this round: its demand waits */

        frames = dev->demand + dev->localNum;
        devs[n] = dev;
        need[n] = (uint8_t)ROUND_UP(frames, rcpTransPerSlot(dev));
        if(need[n] > MAC_MAX_DL_SLOT_PER_ROUND)
            need[n] = MAC_MAX_DL_SLOT_PER_ROUND;
        given[n] = 0;
        n++;
    }

    if(n == 0)
        return 0;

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

    for(i = 0, pending = 0; i < n; i++)
        if(given[i] == 0)
            pending = 1;
    dlPlanRotateAddr = devs[start]->addr;

    for(k = 0; k < n; k++)
    {
        i = (uint8_t)((start + k) % n);
        if(given[i] && pending)
            dlPlanRotateAddr = devs[i]->addr;
        devs[i]->slotsLeft = given[i];
        while(given[i]--)
        {
            rcpSlot[dlSlotNum].addr = devs[i]->addr;
            slotMap[dlSlotNum++] = devs[i]->addr;
        }
    }

    rcpSlotNum = dlSlotNum;
    for(i = 1; (i <= dlSlotNum) && (i <= APTX_RCP_BUF_SLOTS); i++)
        rcpFetch(i);

    return dlSlotNum;
}

void aptx_mac_dl_slot_begin(uint8_t slotIndex, uint32_t addr)
{
    rcpCurSlot = slotIndex;
    rcpSlotAcked = 0;
    rcpSlotTrans = 0;
    rcpLostAddr = 0;
    rcpAbortWhileAcking = 0;
}

void aptx_mac_dl_slot_end(uint8_t slotIndex, uint32_t addr, E_MAC_DL_EXIT_T exitCode)
{
    ST_MAC_DL_RCP_RESULT_T r;
    ST_RCP_SLOT_T* s;
    ST_RCP_DEV_T* dev = rcpFindDev(addr);

    rcpCurSlot = 0;
    if((slotIndex == 0) || (slotIndex > rcpSlotNum))
        return;                     /* planned before a reset: the tool has forgotten it */

    s = &rcpSlot[slotIndex - 1];
    memset(&r, 0, sizeof(r));
    r.fetchId = (s->state != RCP_SLOT_NONE) ? s->fetchId : 0;
    r.addr = addr;
    r.received = s->received;
    r.acked = rcpSlotAcked;

    switch(exitCode)
    {
        case E_MAC_DL_EXIT_COUNT:   r.reason = ESL_DL_END_COUNT; break;
        case E_MAC_DL_EXIT_TIME:    r.reason = ESL_DL_END_TIME; break;
        case E_MAC_DL_EXIT_ABORT:   r.reason = rcpAbortWhileAcking ? ESL_DL_END_ABORT : ESL_DL_END_EMPTY; break;
        case E_MAC_DL_EXIT_TIMEOUT: r.reason = (rcpLostAddr == addr) ? ESL_DL_END_LOST : ESL_DL_END_NACK; break;
        case E_MAC_DL_EXIT_EMPTY:   r.reason = ESL_DL_END_EMPTY; break;
        default:                    r.reason = ESL_DL_END_ERROR; break;
    }

    if(dev)
    {
        if(dev->slotsLeft)
            dev->slotsLeft--;
        r.final = (dev->slotsLeft == 0);
        r.left = dev->toolNum;
        if((dev->toolHead != RCP_NONE) && rcpPool[dev->toolHead].sent)
            r.unconfirmedSeq = LOAD_BE_32(&rcpPool[dev->toolHead].frame[MAC_FRAME_HDR_OFFSET_SeqNo]);
        if(r.final)
            rcpDropTool(dev);       /* nothing is kept to the next round */
    }
    else
        r.final = 1;                /* given up (or never had an entry) */

    if(s->state == RCP_SLOT_OPEN)
        s->state = RCP_SLOT_CLOSED;
    s->ended = 1;
    rcpLostAddr = 0;

    /* A slot that used its whole budget tells what a slot carries; one that ran out of
     * frames only that it carries at least as many, which counts when that is more. */
    if((r.reason == ESL_DL_END_TIME) || (r.reason == ESL_DL_END_ABORT) || (r.reason == ESL_DL_END_COUNT) ||
       ((r.reason == ESL_DL_END_EMPTY) && (((uint16_t)rcpSlotTrans << RCP_CAP_SHIFT) > rcpSlotCap)))
        rcpLearnSlotCap(rcpSlotTrans);

    if(rcpResultCb)
        (rcpResultCb)(&r);

    if(dev)
        rcpFreeDevIfIdle(dev);

    if(slotIndex + APTX_RCP_BUF_SLOTS <= rcpSlotNum)
        rcpFetch(slotIndex + APTX_RCP_BUF_SLOTS);
}

void aptx_mac_dl_set_slot_start(uint32_t addr, uint8_t start)
{
    ST_RCP_DEV_T* dev = rcpFindDev(addr);

    if(dev && start)
        dev->nackCount += 0x10;
}

int aptx_mac_dl_get_req_num(uint32_t addr)
{
    ST_RCP_DEV_T* dev = rcpFindDev(addr);

    if(!dev)
        return 0;

    /* frames on their way from the tool count, so the slot waits for them */
    return dev->localNum + dev->toolNum + (rcpWaitingData(dev) ? 1 : 0);
}

int aptx_mac_dl_get_device_num(void)
{
    int i, n = 0;

    for(i = 0; i < APTX_RCP_MAX_DEVICES; i++)
        if(rcpDev[i].addr && !rcpDevEmpty(&rcpDev[i]))
            n++;

    return n;
}

int aptx_mac_dl_get_total_req_num(void)
{
    int i, n = 0;

    for(i = 0; i < APTX_RCP_MAX_DEVICES; i++)
        if(rcpDev[i].addr)
            n += rcpDev[i].demand + rcpDev[i].localNum;

    return n;
}

void aptx_mac_dl_abort_transfer(uint32_t addr)
{
    ST_RCP_DEV_T* dev = rcpFindDev(addr);

    if(dev && (dev->state == RCP_DEV_ACKING))
    {
        rcpAbortWhileAcking = 1;
        rcpMarkSent(dev);           /* the ED may have it: resent with the same sequence number */
        dev->nackCount = 0;
        dev->state = RCP_DEV_IDLE;
    }
}

E_MAC_TRANS_STS_T aptx_mac_dl_transfer_one_req(uint32_t addr)
{
    ST_RCP_DEV_T* dev = rcpFindDev(addr);
    E_MAC_TRANS_STS_T result;
    uint8_t idx, isLocal;

    if(!dev)
        return E_MAC_TRANS_STS_ERROR;

    if(dev->state == RCP_DEV_ACKING)
    {
        result = aptx_mac_check_transaction_finish(NULL);

        if(result == E_MAC_TRANS_STS_FINISHED)
            rcpAcked(dev);
        else if(result == E_MAC_TRANS_STS_TIMEOUT)
        {
            dev->state = RCP_DEV_IDLE;
            rcpMarkSent(dev);
            result = (APTX_NO_ERR == rcpNack(dev)) ? E_MAC_TRANS_STS_FINISHED : E_MAC_TRANS_STS_TIMEOUT;
        }

        if(result == E_MAC_TRANS_STS_FINISHED)
            rcpSlotTrans++;
        return result;
    }

    idx = rcpHead(dev, &isLocal);
    if(idx == RCP_NONE)
        return rcpWaitingData(dev) ? E_MAC_TRANS_STS_WIATING_ACK : E_MAC_TRANS_STS_ERROR;

    dev->inFlightLocal = isLocal;

    if(addr == MAC_BCST_ADDR)
    {
        rcpSlotTrans++;
        if(APTX_NO_ERR == aptx_mac_send_frame(rcpPool[idx].frame, rcpPool[idx].len, aptx_mac_get_csma_mode()))
        {
            rcpAcked(dev);          /* no ACK on a broadcast: sent counts as delivered */
            return E_MAC_TRANS_STS_FINISHED;
        }

        return (APTX_NO_ERR == rcpNack(dev)) ? E_MAC_TRANS_STS_FINISHED : E_MAC_TRANS_STS_TIMEOUT;
    }

    if((dev->rxLatency != 0) &&
       (platform_time_diff(dev->lastAckTime, platform_get_tu()) < PLATFORM_MS_TO_TU((uint32_t)dev->rxLatency << 2)))
        return E_MAC_TRANS_STS_WIATING_ACK;

    aptx_mac_start_transaction(rcpPool[idx].frame, rcpPool[idx].len, aptx_mac_get_csma_mode());
    dev->state = RCP_DEV_ACKING;

    return E_MAC_TRANS_STS_WIATING_ACK;
}

void aptx_mac_dl_rcp_heard(uint32_t addr, uint8_t rxLatency, uint32_t nowTu)
{
    ST_RCP_DEV_T* dev = rcpFindDev(addr);

    if(dev)
    {
        dev->rxLatency = rxLatency;
        dev->lastSeen = nowTu;
    }
}

int aptx_mac_dl_rcp_get_ed(uint32_t addr, uint8_t* rxLatency, uint32_t* lastSeenTu)
{
    ST_RCP_DEV_T* dev = rcpFindDev(addr);

    if(!dev)
        return APTX_ERR;

    if(rxLatency)
        *rxLatency = dev->rxLatency;
    if(lastSeenTu)
        *lastSeenTu = dev->lastSeen;

    return APTX_NO_ERR;
}

void aptx_mac_dl_rcp_debug_list(void)
{
    int i;
    uint8_t toolFrames = rcpToolNum;
    uint8_t localFrames = rcpLocalNum;
    uint8_t slots = rcpSlotNum;
    uint16_t cap = rcpSlotCap;
    unsigned capWhole = cap >> RCP_CAP_SHIFT;
    unsigned capTenths = ((cap & ((1 << RCP_CAP_SHIFT) - 1)) * 10) >> RCP_CAP_SHIFT;

    PLATFORM_PRINTF("RCP DL: pool %u tool + %u local of %u, %u DL slots planned, a slot carries %u.%u frames\n",
                    toolFrames, localFrames, (unsigned)RCP_POOL_FRAMES, slots, capWhole, capTenths);

    for(i = 0; i < APTX_RCP_MAX_DEVICES; i++)
    {
        ST_RCP_DEV_T* dev = &rcpDev[i];

        if(dev->addr == 0)
            continue;
        PLATFORM_PRINTF("  %08lx demand %u, local %u, tool %u, rx latency %u, slots left %u\n",
                        (unsigned long)dev->addr, dev->demand, dev->localNum, dev->toolNum,
                        dev->rxLatency, dev->slotsLeft);
    }
}

#endif //APTERYX_MODE_MASTER && APTX_AP_MODE_RCP
