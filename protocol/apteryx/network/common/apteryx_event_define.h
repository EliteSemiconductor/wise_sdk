#ifndef __APTERYX_EVENT_DEFINE_H 
#define __APTERYX_EVENT_DEFINE_H

// Event catagory
#define APTX_EVT_MODULE_MAC             ((uint8_t)0x01)
#define APTX_EVT_MODULE_NWK             ((uint8_t)0x02)
#define APTX_EVT_MODULE_EPD             ((uint8_t)0x03)
#define APTX_EVT_MODULE_BTN             ((uint8_t)0x04)
#define APTX_EVT_MODULE_APP_ED          ((uint8_t)0x05)


// MAC events
#define APTX_EVT_MAC_START_SYNCING      0x00000001
#define APTX_EVT_MAC_SYNCED             0x00000002
#define APTX_EVT_MAC_LOST_SYNC          0x00000004
#define APTX_EVT_MAC_BCN_RECEIVED       0x00000008
#define APTX_EVT_MAC_BCN_TIME           0x00000010
#define APTX_EVT_MAC_RS_MODE_CHANGED    0x00000020
#define APTX_EVT_MAC_UL_DONE            0x00000040  // slave: an UL frame was acknowledged; param = frames still queued
#define APTX_EVT_MAC_UL_DROPPED         0x00000080  // slave: an UL frame was dropped after all retries; param = frames still queued
#define APTX_EVT_MAC_DL_DEVICE_LOST     0x00000100  // master: DL to an ED gave up after the NACK limit, its requests were dropped; param = ED address
#define APTX_EVT_MAC_DL_QUEUE_EMPTY     0x00000200  // master: the last queued DL request to an ED was acknowledged; param = ED address

// SLAVE NWK events (posted on the ED only; the master events below reuse the low bits)
#define APTX_EVT_NWK_CONNECTED          0x00000001
#define APTX_EVT_NWK_LOST_CONN          0x00000002

// MASTER NWK events (posted on the AP only); bits must not repeat within this list
#define APTX_EVT_NWK_NEW_DEVICE         0x00000001  // join request accepted, or an inactive ED heard again; param = ED address
#define APTX_EVT_NWK_DEVICE_LOST        0x00000002  // ED marked inactive: a DL stream to it was aborted after the ACK retries; param = ED address
#define APTX_EVT_NWK_DL_IDLE            0x00000004  // nothing left to send to this ED: every queued downlink was acknowledged; param = ED address
#define APTX_EVT_NWK_IDLE_MODE_CHANGED  0x00000008  // the beacon's active round-skip mode (idle level) changed; param = 0

// ED APP event
#define APTX_EVT_APP_ED_IMG_RECV        0x00000001

#endif
