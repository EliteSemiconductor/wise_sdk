#ifndef __APTERYX_MAC_FORMAT_H 
#define __APTERYX_MAC_FORMAT_H

#include "apteryx.h"

#define APTERYX_MAX_FRAME_LEN                   256
#define APTERYX_MAX_PAYLOAD_LEN                 240     //MAC frame incl. MAC header; the PHR belongs to platform_rf

// Frame header field offset. The frame length is carried by the PHR, which
// platform_rf adds on tx and strips on rx; the MAC frame starts at FrameType.
#define MAC_FRAME_HDR_LEN                       13
#define MAC_FRAME_HDR_OFFSET_FrameType          0       //b[2:0] frame type, b[5:3] tx->rx switch time, b[7:6] reserved
#define MAC_FRAME_HDR_OFFSET_DstAddr            1
#define MAC_FRAME_HDR_OFFSET_SrcAddr            5
#define MAC_FRAME_HDR_OFFSET_SeqNo              9

// Frame type
#define MAC_FRAME_TYPE_BIT_MASK                 0x7     //b[2:0] frame type
#define MAC_FRAME_TYPE_BIT_SHIFT                0
#define MAC_FRAME_RF_ATTR_BIT_MASK              0x7     //b[5:3] RF tx->rx switch time, t=(v<<2) ms
#define MAC_FRAME_RF_ATTR_BIT_SHIFT             3

#define MAC_FRAME_GET_TYPE(v)                   ((v >> MAC_FRAME_TYPE_BIT_SHIFT) & MAC_FRAME_TYPE_BIT_MASK)
#define MAC_FRAME_SET_TYPE(v, t)                do                                                                              \
                                                {                                                                               \
                                                    v &= ~(MAC_FRAME_TYPE_BIT_MASK << MAC_FRAME_TYPE_BIT_SHIFT);                \
                                                    v |= (t & MAC_FRAME_TYPE_BIT_MASK) << MAC_FRAME_TYPE_BIT_SHIFT;             \
                                                } while(0)


#define MAC_FRAME_GET_RF_ATTR(v)                ((v >> MAC_FRAME_RF_ATTR_BIT_SHIFT) & MAC_FRAME_RF_ATTR_BIT_MASK)
#define MAC_FRAME_SET_RF_ATTR(v, t)             do                                                                              \
                                                {                                                                               \
                                                    v &= ~(MAC_FRAME_RF_ATTR_BIT_MASK << MAC_FRAME_RF_ATTR_BIT_SHIFT);          \
                                                    v |= (t & MAC_FRAME_RF_ATTR_BIT_MASK) << MAC_FRAME_RF_ATTR_BIT_SHIFT;       \
                                                } while(0)



#define MAC_FRAME_TYPE_BEACON                   0
#define MAC_FRAME_TYPE_DATA                     1
#define MAC_FRAME_TYPE_ACK                      2
#define MAC_FRAME_TYPE_INDICATOR                3

// Frame payload
#define MAC_FRAME_OFFSET_PAYLOAD                MAC_FRAME_HDR_LEN


// Beacon Frame
#define BCN_FRAME_LENGTH                        (APTERYX_MAX_PAYLOAD_LEN - MAC_FRAME_HDR_LEN)

#define BCN_FRAME_OFFSET_COUNTER                0
#define BCN_FRAME_OFFSET_BCN_INFO               3       //b[2:0] bcn index, b[3] slot map entry type
#define BCN_FRAME_OFFSET_SLOT_INFO              4       //b[4:0] DL slot number, b[7:5] round skip
#define BCN_FRAME_OFFSET_UTC                    5
#define BCN_FRAME_OFFSET_SLOT_MAP               9

//      beacon info
#define BCN_INFO_BCN_IDX_BIT_SHIFT              0
#define BCN_INFO_BCN_IDX_BIT_MASK               0x7

//      beacon slot info
#define BCN_DL_SLOT_NUM_BIT_SHIFT               0
#define BCN_DL_SLOT_NUM_BIT_MASK                0x1f
#define BCN_RUOND_SKIP_BIT_SHIFT                5
#define BCN_RUOND_SKIP_BIT_MASK                 0x7
#define BCN_ROUND_SKIP_NoSkipping               0
#define BCN_ROUND_SKIP_Align2                   1
#define BCN_ROUND_SKIP_Align4                   2
#define BCN_ROUND_SKIP_Align8                   3

#define BCN_LOAD_COUNTER(p)                     ((((unsigned char*)p)[0] << 16) | (((unsigned char*)p)[1] << 8) |              \
                                                (((unsigned char*)p)[2]))

// Indicator Frame
#define IND_FRAME_LENGTH                        1
#define IND_FRAME_OFFSET_SLOT_INDEX             0

// Data Frame
#define DATA_FRAME_HDR_LEN                      4
#define DATA_FRAME_MAX_LEN                      (APTERYX_MAX_PAYLOAD_LEN - MAC_FRAME_HDR_LEN - DATA_FRAME_HDR_LEN)
#define DATA_FRMAE_PAYLOAD_OFFSET               (MAC_FRAME_HDR_LEN + DATA_FRAME_HDR_LEN)

#define DATA_FRAME_HDR_OFFSET_FLAG              0
#define DATA_FRAME_HDR_OFFSET_GROUP_INFO        1

#define DATA_FLAG_ACK_REQUEST                   0x01

#define DATA_GROUP_FN_BIT_SHIFT                 4       //frame number of group
#define DATA_GROUP_FN_BIT_MASK                  0xf
#define DATA_GROUP_IDX_BIT_SHIFT                0       //frame index in group
#define DATA_GROUP_IDX_BIT_MASK                 0xf

#define DATA_FRAME_GET_GROUP_FN(v)              ((v >> DATA_GROUP_FN_BIT_SHIFT) & DATA_GROUP_FN_BIT_MASK)
#define DATA_FRAME_SET_GROUP_FN(v, n)           do                                                                              \
                                                {                                                                               \
                                                    v &= ~(DATA_GROUP_FN_BIT_MASK << DATA_GROUP_FN_BIT_SHIFT);                  \
                                                    v |= (n & DATA_GROUP_FN_BIT_MASK) << DATA_GROUP_FN_BIT_SHIFT;               \
                                                } while(0)


#define DATA_FRAME_GET_GROUP_IDX(v)             ((v >> DATA_GROUP_IDX_BIT_SHIFT) & DATA_GROUP_IDX_BIT_MASK)
#define DATA_FRAME_SET_GROUP_IDX(v, n)          do                                                                              \
                                                {                                                                               \
                                                    v &= ~(DATA_GROUP_IDX_BIT_MASK << DATA_GROUP_IDX_BIT_SHIFT);                \
                                                    v |= (n & DATA_GROUP_IDX_BIT_MASK) << DATA_GROUP_IDX_BIT_SHIFT;             \
                                                } while(0)



// Ack frame
#define ACK_FRAME_LEN                           (MAC_FRAME_HDR_LEN+4)
#define ACK_FRAME_OFFSET_ACK_NO                 0

//
#define MAC_BCST_ADDR                           (0xFFFFFFFF)
#define MAC_INVALID_ADDR                        (0)

#define MAC_PACK_FRAME_LENGTH(dLen)             (dLen + MAC_FRAME_HDR_LEN)


// TDMA parameters
#define MAC_BEACON_INTERVAL                     (8000)  //ms
#define MAC_SUB_BEACON_INTERVAL                 (50)    //ms
#define MAC_SLOT_INTERVAL                       (250)   //ms
#define MAC_SLOT_NUM_PER_ROUND                  (32)
#define MAC_DATA_SLOT_NUM_PER_ROUND             (MAC_SLOT_NUM_PER_ROUND - 2)
#define MAC_MAX_DL_SLOT_PER_ROUND               (MAC_DATA_SLOT_NUM_PER_ROUND - 2)
#define MAC_SLOT_BCN_NUMBER                     (4)
#define MAC_BCN_WINDOW                          (100) //(200)   //ms
#define MAC_CSMA_TIME                           (5000)  //us

// TDMA parameters for MAC slave
#define MAC_SEARCH_WINDOW                       (260)   //ms
#define MAC_SEARCH_MASTER_INTERVAL              (10000)  //ms
#define MAC_SEARCH_MASTER_RETRY                 (5)
// The slave searches in bursts of MAC_SEARCH_MASTER_RETRY windows spaced
// MAC_SEARCH_MASTER_INTERVAL apart. When a whole burst finds no AP it sleeps
// MAC_SEARCH_IDLE_INTERVAL_SEC (plus a random 0 ... 10 s) and runs the next
// burst; LOST_SYNC is posted once per outage. Overridable per application.
#ifndef MAC_SEARCH_IDLE_INTERVAL_SEC
#define MAC_SEARCH_IDLE_INTERVAL_SEC            (300)   //s, 5 minutes
#endif
// Lead time of the RX windows the slave schedules from a beacon timestamp:
// PLATFORM_RF_RX_PREOPEN_TIME covers the radio's RX-ready latency (also added
// to the ACK timeouts), PLATFORM_RF_RX_DRIFT_MARGIN the sleep-clock drift and
// scheduler jitter. Both are optional per platform (platform_rf_param.h).
#ifdef PLATFORM_RF_RX_DRIFT_MARGIN
#define MAC_RX_DRIFT_MARGIN_MS                  (PLATFORM_RF_RX_DRIFT_MARGIN)
#else
#define MAC_RX_DRIFT_MARGIN_MS                  (0)
#endif
#ifdef PLATFORM_RF_RX_PREOPEN_TIME
#define MAC_RX_PRE_OPEN_MS                      (5 + PLATFORM_RF_RX_PREOPEN_TIME + MAC_RX_DRIFT_MARGIN_MS) //ms
#else
#define MAC_RX_PRE_OPEN_MS                      (5 + MAC_RX_DRIFT_MARGIN_MS)     //ms
#endif
// Extra lead per round the slave sleeps through without hearing a beacon
// (round skip, or a missed beacon): the clock error between AP and ED
// accumulates over those rounds, so the beacon window opens that much earlier
// and lasts that much longer. Default 3 ms/round (~375 ppm).
#ifdef PLATFORM_RF_RX_DRIFT_PER_ROUND
#define MAC_RX_DRIFT_PER_ROUND_MS               (PLATFORM_RF_RX_DRIFT_PER_ROUND)
#else
#define MAC_RX_DRIFT_PER_ROUND_MS               (3)
#endif
#define MAC_SLAVE_LOST_CONN_THRESHOLD           (3)     //3 beacons
#define MAC_SLAVE_IDLE_ROUND                    (5)

#define MAC_UL_SLOT_NUM(dlNum)                  (MAC_DATA_SLOT_NUM_PER_ROUND - dlNum)
#define MAC_UL_FIRST_SLOT(dlNum)                (1 + dlNum)

//
//  |                                UL slot                           |
//  |--|-------|-------|-------|-------|---------------|-------|-------|
//  |  |trans 0|trans 1|trans 2|trans 3|      ....     |trans n| guard |
//  I  ^                                                               I
//     MAC_SLOT_TRANS_START_OFFSET

#define MAC_UL_TRANSACTION_NUM                  (11)
#define MAC_SLOT_TRANS_START_OFFSET             (4)     //ms
#define MAC_SLOT_TRANSACTION_UNIT               (12)    //ms
#define MAC_SLOT_TRANSACTION_TIMEOUT            (20000) //(12000)    //us

// UL positions per slot on the CSMA grid (what the ED always uses for uplink):
// the last one starts at 4 + 7 * 30 + 4.9 ms = 219 ms, so a 30 ms transaction
// still ends inside the 250 ms slot. 11 positions (330 ms) spilled into the
// next slot; from slot 30 that is the NA slot and the AP refuses the ACK.
#define MAC_UL_CSMA_TRANSACTION_NUM             (8)
#define MAC_SLOT_CSMA_TRANS_START_OFFSET        (4)     //ms
#define MAC_SLOT_CSMA_TRANSACTION_UNIT          (30)    //ms
#define MAC_SLOT_CSMA_TRANSACTION_TIMEOUT       (15000) //us


// DL transactions per slot. Measured with 210-byte segments at 500 kbps and an
// ED RX latency of 4 ms (RF_ATTR = 1): 10 ms per transaction, the first one
// starting at the slot's transaction offset, so 19 end at about 190 ms of the
// MAC_DL_MAX_TRANSACTION_TIME budget. The slot planner estimates a transaction
// as the ED's RX latency plus MAC_DL_TRANSACTION_AIR_TIME (frame + ACK on air).
#define MAC_DL_MAX_TRANSACTION_NUM              (19)
#define MAC_DL_MAX_CSMA_TRANSACTION_NUM         (12)
#define MAC_DL_TRANSACTION_AIR_TIME             (6)     //ms, 210-byte frame (3.9 ms) + ACK (1.6 ms) at 500 kbps
#define MAC_DL_MAX_TRANSACTION_TIME             (200)   //ms
#define MAC_DL_MAX_RX_TIME                      (220)   //ms
#ifdef PLATFORM_RF_RX_PREOPEN_TIME
#define MAC_DL_PRE_OPEN_RX_TIME                 (4 + PLATFORM_RF_RX_PREOPEN_TIME + MAC_RX_DRIFT_MARGIN_MS)     //ms
#else
#define MAC_DL_PRE_OPEN_RX_TIME                 (4 + MAC_RX_DRIFT_MARGIN_MS)
#endif

#endif

