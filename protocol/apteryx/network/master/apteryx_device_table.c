#include "apteryx.h"    /* APTERYX_MODE_MASTER, and APTX_AP_MODE_* (apteryx_ap_mode.h) */

/* NCP only: an RCP AP answers this API from apteryx_device_table_rcp.c */
#if defined(APTERYX_MODE_MASTER) && defined(APTX_AP_MODE_NCP)

#include <stdint.h>
#include <stdlib.h>
#include "apteryx_device_table.h"

#define PROPERTY_STATUS_BIT_MASK        0x07
#define PROPERTY_STATUS_BIT_OFFSET      0
#define PROPERTY_RX_LATENCY_BIT_MASK    0x07
#define PROPERTY_RX_LATENCY_BIT_OFFSET  3
#define PROPERTY_RX_SEQ_VALID_BIT       0x40    //lastRxSeq[] holds a value


typedef struct
{
    uint32_t deviceCount;
    uint8_t deviceProperty[MAX_SLAVE_COUNT];
    uint32_t deviceAddr[MAX_SLAVE_COUNT];
    uint32_t lastSeenTu[MAX_SLAVE_COUNT];   //platform tu of the last frame received from the device (0 = never)
    uint32_t lastRxSeq[MAX_SLAVE_COUNT];    //MAC sequence number of the data frame accepted last (see aptx_dev_table_rx_seq_check)
} ST_DEVICE_TABLE_T;

static ST_DEVICE_TABLE_T deviceTable;

static int32_t devTableSearchEmptySlot();
static void devTableUpdateStatus(int32_t index, uint8_t status);
static void devTableUpdateRxLatency(int32_t index, uint8_t rxLatency);


static int32_t devTableSearchEmptySlot()
{
    int32_t i;
    int32_t index = -1;

    if(deviceTable.deviceCount >= MAX_SLAVE_COUNT)
        return -1;

    for(i = 0; i < MAX_SLAVE_COUNT; i++)
    {
        if(deviceTable.deviceAddr[i] == 0)
        {
            index = i;
            break;
        }
    }

    return index;
}

static void devTableUpdateStatus(int32_t index, uint8_t status)
{
    //APTX_INFO("[NWK] new device %d-%08X\n", index, addr);

    if(deviceTable.deviceAddr[index] == 0)
        return;

    deviceTable.deviceProperty[index] &= ~(PROPERTY_STATUS_BIT_MASK << PROPERTY_STATUS_BIT_OFFSET);
    deviceTable.deviceProperty[index] |= ((status & PROPERTY_STATUS_BIT_MASK) << PROPERTY_STATUS_BIT_OFFSET);
}

static void devTableUpdateRxLatency(int32_t index, uint8_t rxLatency)
{
    //deviceTable.deviceProperty[index] = (status & PROPERTY_STATUS_BIT_MASK) << PROPERTY_STATUS_BIT_OFFSET;
    if(deviceTable.deviceAddr[index] == 0)
        return;
    
    deviceTable.deviceProperty[index] &= ~(PROPERTY_RX_LATENCY_BIT_MASK << PROPERTY_RX_LATENCY_BIT_OFFSET);
    deviceTable.deviceProperty[index] |= ((rxLatency & PROPERTY_RX_LATENCY_BIT_MASK) << PROPERTY_RX_LATENCY_BIT_OFFSET);
}

int32_t aptx_device_table_init()
{
    memset(&deviceTable, 0, sizeof(deviceTable));

#if 0
    //for test only
    deviceTable.deviceCount = 1;
    deviceTable.deviceAddr[0] = 0xabcd1234;
    devTableUpdateStatus(0, 1);
    devTableUpdateRxLatency(0, 4);
    //=====================//
#endif

    return APTX_NO_ERR;
}

int32_t aptx_dev_table_update(uint32_t addr, uint8_t status, uint8_t rxLatency)
{
    int32_t devIndex = -1;
    uint8_t newDev = 0;
    
    devIndex = aptx_dev_table_search_by_addr(addr);
    if(devIndex == -1)
    {
        devIndex = devTableSearchEmptySlot();
        if(devIndex == -1)
        {
            APTX_DEBUG("DevTable full\n");
            return -1;
        }
        
        deviceTable.deviceAddr[devIndex] = addr;
        newDev = 1;
    }

    if(devIndex != -1)
    {
        devTableUpdateStatus(devIndex, status);
        devTableUpdateRxLatency(devIndex, rxLatency);
        deviceTable.lastSeenTu[devIndex] = platform_get_tu();

        if(newDev)
        {
            deviceTable.deviceCount++;
        }
    }
    else
    {
        APTX_INFO("dev table full\n");

        return -1;
    }

    return devIndex;
}

int32_t aptx_dev_table_search_by_addr(uint32_t addr)
{
    int32_t index = -1;
    int i;
    
    for(i = 0; i < MAX_SLAVE_COUNT; i++)
    {
        if(deviceTable.deviceAddr[i] == addr)
        {
            index = i;
            break;
        }
    }

    return index;
}

void aptx_dev_table_set_device_status(uint32_t addr, uint8_t status)
{
    int32_t devIndex = -1;

    devIndex = aptx_dev_table_search_by_addr(addr);
    if(devIndex != -1)
    {
        devTableUpdateStatus(devIndex, status);     /* keeps RX latency and the dedupe state */
    }
}

uint8_t aptx_dev_table_get_device_status(uint16_t nid)
{
    return ((deviceTable.deviceProperty[nid] >> PROPERTY_STATUS_BIT_OFFSET) & PROPERTY_STATUS_BIT_MASK);
}


uint32_t aptx_dev_table_get_device_num()
{
    return deviceTable.deviceCount;
}

uint32_t aptx_dev_table_get_device_addr(uint16_t nid)
{
    return deviceTable.deviceAddr[nid];
}

/* A frame from the ED arrived that does not go through aptx_dev_table_update (a DL ACK). */
void aptx_dev_table_heard(uint32_t addr)
{
    int32_t devIndex = aptx_dev_table_search_by_addr(addr);

    if(devIndex != -1)
        deviceTable.lastSeenTu[devIndex] = platform_get_tu();
}

/* platform tu of the last frame received from the ED; 0 = never, or not in the table */
uint32_t aptx_dev_table_get_last_seen_tu(uint32_t addr)
{
    int32_t devIndex = aptx_dev_table_search_by_addr(addr);

    return (devIndex != -1) ? deviceTable.lastSeenTu[devIndex] : 0;
}

int32_t aptx_dev_table_get_rx_latency(uint32_t addr, uint8_t* outLatency)
{
    int32_t devIndex = aptx_dev_table_search_by_addr(addr);

    if(devIndex != -1)
    {
        *outLatency = ((deviceTable.deviceProperty[devIndex] >> PROPERTY_RX_LATENCY_BIT_OFFSET) & PROPERTY_RX_LATENCY_BIT_MASK);
    }

    return devIndex;
}


int32_t aptx_dev_table_rx_seq_check(uint32_t addr, uint32_t seq)
{
    int32_t devIndex = aptx_dev_table_search_by_addr(addr);

    if(devIndex == -1)
        return 0;

    if((deviceTable.deviceProperty[devIndex] & PROPERTY_RX_SEQ_VALID_BIT) && (deviceTable.lastRxSeq[devIndex] == seq))
        return 1;

    deviceTable.lastRxSeq[devIndex] = seq;
    deviceTable.deviceProperty[devIndex] |= PROPERTY_RX_SEQ_VALID_BIT;

    return 0;
}

uint8_t aptx_dev_table_export(uint16_t startNid, uint8_t maxEntries, uint8_t* buf, uint16_t* outNext)
{
    uint32_t now = platform_get_tu();
    uint8_t count = 0;
    uint32_t i;

    *outNext = 0xFFFF;

    for(i = startNid; i < MAX_SLAVE_COUNT; i++)
    {
        if(deviceTable.deviceAddr[i] == 0)
            continue;

        if(count == maxEntries)
        {
            *outNext = (uint16_t)i;     /* more to come */
            break;
        }

        {
            uint8_t status = ((deviceTable.deviceProperty[i] >> PROPERTY_STATUS_BIT_OFFSET) & PROPERTY_STATUS_BIT_MASK);
            uint8_t rxLatency = ((deviceTable.deviceProperty[i] >> PROPERTY_RX_LATENCY_BIT_OFFSET) & PROPERTY_RX_LATENCY_BIT_MASK);
            uint32_t seenSec = 0xFFFF;

            if(deviceTable.lastSeenTu[i] != 0)
            {
                seenSec = PLATFORM_TU_TO_MS(now - deviceTable.lastSeenTu[i]) / 1000;
                if(seenSec > 0xFFFF)
                    seenSec = 0xFFFF;
            }

            PUT_BE_16(&buf[0], (uint16_t)i);
            PUT_BE_32(&buf[2], deviceTable.deviceAddr[i]);
            buf[6] = status;
            buf[7] = (uint8_t)(rxLatency << 2);
            PUT_BE_16(&buf[8], (uint16_t)seenSec);
            buf += APTX_DEV_TABLE_ENTRY_LEN;
            count++;
        }
    }

    return count;
}

static const char* devStatusName(uint8_t status)
{
    switch(status)
    {
        case E_NWK_SLAVE_DEVICE_ACTIVE:   return "active";
        case E_NWK_SLAVE_DEVICE_INACTIVE: return "inactive";
        case E_NWK_SLAVE_DEVICE_NONE:     return "none";
        default:                          return "?";
    }
}

static void _separate_line(int n)
{
    while(n-- > 0)
    {
        PLATFORM_PRINTF("=");
    }
    PLATFORM_PRINTF("\n");
}

/* "list" on the AP CLI: every ED in the table with what the AP knows about it. */
void aptx_dev_table_debug_list()
{
    uint32_t now = platform_get_tu();
    uint32_t listed = 0;
    int i;

    PLATFORM_PRINTF("Joined EDs: %lu of %u table entries, AP idle level %d (round skip)\n",
                    (unsigned long)deviceTable.deviceCount, (unsigned)MAX_SLAVE_COUNT, (int)nwk_master_get_idle_level());

    if(deviceTable.deviceCount)
    {
        _separate_line(80);
        PLATFORM_PRINTF("  NID   Address   Status    RxLat   DLQueue  LastSeen\n");

        for(i = 0; i < MAX_SLAVE_COUNT; i++)
        {
            if(deviceTable.deviceAddr[i] != 0)
            {
                uint8_t status = ((deviceTable.deviceProperty[i] >> PROPERTY_STATUS_BIT_OFFSET) & PROPERTY_STATUS_BIT_MASK);
                uint8_t rxLatency = ((deviceTable.deviceProperty[i] >> PROPERTY_RX_LATENCY_BIT_OFFSET) & PROPERTY_RX_LATENCY_BIT_MASK);
                int pending = aptx_mac_dl_get_req_num(deviceTable.deviceAddr[i]);
                char seen[16];

                if(deviceTable.lastSeenTu[i] == 0)
                    snprintf(seen, sizeof(seen), "never");
                else
                    snprintf(seen, sizeof(seen), "%lu s ago", (unsigned long)(PLATFORM_TU_TO_MS(now - deviceTable.lastSeenTu[i]) / 1000));

                PLATFORM_PRINTF("  %04X  %08lX  %-8s  %2u ms   %5d    %s\n",
                                (unsigned)i, (unsigned long)deviceTable.deviceAddr[i], devStatusName(status),
                                (unsigned)(rxLatency << 2), pending, seen);
                listed++;
            }
        }

        if(listed != deviceTable.deviceCount)
            PLATFORM_PRINTF("  (count %lu but %lu entries listed)\n", (unsigned long)deviceTable.deviceCount, (unsigned long)listed);
    }

    PLATFORM_PRINTF("\n");
    _separate_line(80);
    PLATFORM_PRINTF("Columns:\n");
    PLATFORM_PRINTF("  NID        network id = table index, assigned at join\n");
    PLATFORM_PRINTF("  Address    4-byte device address\n");
    PLATFORM_PRINTF("  Status     active = heard from; inactive = DL stream aborted after NACKs\n");
    PLATFORM_PRINTF("  RxLat      ED TX->RX switch time (RF_ATTR); AP delays its ACK by this\n");
    PLATFORM_PRINTF("  DLQueue    downlink requests waiting for its DL slots\n");
    PLATFORM_PRINTF("  LastSeen   time since its last frame reached the AP\n");
    _separate_line(80);
    PLATFORM_PRINTF("  Command: list update [sec] - broadcast a DEVICE_REPORT request to every ED (once, or every sec seconds).\n");
}

#endif //APTERYX_MODE_MASTER
