#include <stdint.h>
#include <string.h>

#include "apteryx.h"

/*
 * Device table API of an RCP AP (spec 6.13). There is no table: the PC tool
 * keeps the device state. The AP remembers the last APTX_RCP_DUP_CACHE uplink
 * senders (MAC sequence number for the duplicate check, RX latency, time heard)
 * and answers RX latency and last-seen from the DL demand table first. Every
 * join is accepted with NID 0.
 */
#if defined(APTERYX_MODE_MASTER) && defined(APTX_AP_MODE_RCP)

typedef struct
{
    uint32_t addr;              /* 0 = free */
    uint32_t seq;               /* MAC sequence number of the data frame accepted last */
    uint32_t seenTu;            /* when the ED was heard last */
    uint8_t rxLatency;
    uint8_t seqValid;
} ST_RCP_RECENT_T;

static ST_RCP_RECENT_T recent[APTX_RCP_DUP_CACHE];

static ST_RCP_RECENT_T* recentFind(uint32_t addr)
{
    int i;

    for(i = 0; i < APTX_RCP_DUP_CACHE; i++)
        if(recent[i].addr == addr)
            return &recent[i];

    return NULL;
}

/* The ED's entry; a new one replaces a free entry or the one heard longest ago. */
static ST_RCP_RECENT_T* recentGet(uint32_t addr, uint32_t now)
{
    ST_RCP_RECENT_T* e = recentFind(addr);
    uint32_t oldest = 0;
    int i;

    if(e)
        return e;

    for(i = 0; i < APTX_RCP_DUP_CACHE; i++)
    {
        uint32_t age;

        if(recent[i].addr == 0)
        {
            e = &recent[i];
            break;
        }

        age = platform_time_diff(recent[i].seenTu, now);
        if(!e || (age > oldest))
        {
            e = &recent[i];
            oldest = age;
        }
    }

    memset(e, 0, sizeof(*e));
    e->addr = addr;
    e->seenTu = now;
    return e;
}

int32_t aptx_device_table_init()
{
    memset(recent, 0, sizeof(recent));
    return APTX_NO_ERR;
}

int32_t aptx_dev_table_search_by_addr(uint32_t addr)
{
    return -1;
}

/* An uplink or a join request from the ED: NID 0 for the join response. */
int32_t aptx_dev_table_update(uint32_t addr, uint8_t status, uint8_t rxLatency)
{
    uint32_t now = platform_get_tu();
    ST_RCP_RECENT_T* e = recentGet(addr, now);

    e->rxLatency = rxLatency;
    e->seenTu = now;
    aptx_mac_dl_rcp_heard(addr, rxLatency, now);

    return 0;
}

void aptx_dev_table_set_device_status(uint32_t addr, uint8_t status)
{
}

uint8_t aptx_dev_table_get_device_status(uint16_t nid)
{
    return E_NWK_SLAVE_DEVICE_INACTIVE;
}

uint32_t aptx_dev_table_get_device_num()
{
    return 0;
}

uint32_t aptx_dev_table_get_device_addr(uint16_t nid)
{
    return 0;
}

int32_t aptx_dev_table_get_rx_latency(uint32_t addr, uint8_t* outLatency)
{
    ST_RCP_RECENT_T* e;

    if(APTX_NO_ERR == aptx_mac_dl_rcp_get_ed(addr, outLatency, NULL))
        return 0;

    e = recentFind(addr);
    if(!e)
        return -1;

    *outLatency = e->rxLatency;
    return 0;
}

void aptx_dev_table_heard(uint32_t addr)
{
    ST_RCP_RECENT_T* e = recentFind(addr);

    if(e)
        e->seenTu = platform_get_tu();
}

uint32_t aptx_dev_table_get_last_seen_tu(uint32_t addr)
{
    uint32_t seen = 0;
    ST_RCP_RECENT_T* e;

    if(APTX_NO_ERR == aptx_mac_dl_rcp_get_ed(addr, NULL, &seen))
        return seen;

    e = recentFind(addr);
    return e ? e->seenTu : 0;
}

int32_t aptx_dev_table_rx_seq_check(uint32_t addr, uint32_t seq)
{
    uint32_t now = platform_get_tu();
    ST_RCP_RECENT_T* e = recentGet(addr, now);

    e->seenTu = now;
    if(e->seqValid && (e->seq == seq))
        return 1;

    e->seq = seq;
    e->seqValid = 1;
    return 0;
}

int32_t aptx_dev_table_rcp_recent(uint32_t addr, uint8_t* rxLatency, uint32_t* lastSeenTu)
{
    ST_RCP_RECENT_T* e = recentFind(addr);

    if(!e)
        return APTX_ERR;

    *rxLatency = e->rxLatency;
    *lastSeenTu = e->seenTu;
    return APTX_NO_ERR;
}

uint8_t aptx_dev_table_export(uint16_t startNid, uint8_t maxEntries, uint8_t* buf, uint16_t* outNext)
{
    *outNext = 0xFFFF;
    return 0;
}

void aptx_dev_table_debug_list()
{
    int i;

    PLATFORM_PRINTF("RCP AP: no device table, the PC tool keeps it. Recent uplink senders:\n");
    for(i = 0; i < APTX_RCP_DUP_CACHE; i++)
    {
        uint32_t addr = recent[i].addr;
        uint32_t ageSec = PLATFORM_TU_TO_MS(platform_time_diff(recent[i].seenTu, platform_get_tu())) / 1000;
        uint8_t rxLatency = recent[i].rxLatency;

        if(addr)
            PLATFORM_PRINTF("  %08lx  rx latency %u, heard %lu s ago\n", (unsigned long)addr, rxLatency, (unsigned long)ageSec);
    }

    aptx_mac_dl_rcp_debug_list();
}

#endif //APTERYX_MODE_MASTER && APTX_AP_MODE_RCP
