#ifndef __INTERNAL_RADIO_CTRL_H 
#define __INTERNAL_RADIO_CTRL_H

//only internal used in radio function, do not include in public headers
#include "esmt_chip_specific.h"
#include <stdio.h>
#include "wise_radio_api.h"

#ifndef CHIP_RADIO_FLEXIBLE_FMT_VERSION
#define CHIP_RADIO_FLEXIBLE_FMT_VERSION         2 //currently baseline is version 2
#endif

#ifndef ENABLE_RADIO_TRACE_LOG
#define ENABLE_RADIO_TRACE_LOG                  0
#endif

#if ENABLE_RADIO_TRACE_LOG
#define _RADIO_TRACE_LOG(...)          do { debug_print(__VA_ARGS__); } while (0)
#define _RADIO_TRACE_DUMP(buf, len)    do { dump_buffer((buf), (len)); } while (0)
#define _RADIO_TRACE_FMT(...)          do { fmt_radio_debug(__VA_ARGS__); } while (0)
#else
#define _RADIO_TRACE_LOG(...)          do { } while (0)
#define _RADIO_TRACE_DUMP(buf, len)    do { } while (0)
#define _RADIO_TRACE_FMT(...)          do { } while (0)
#endif

#define RADIO_MAX_RX_BUF_NUM                    8

//this is an internal used struct, do not move to header file
typedef struct {
    int8_t phy_idx;
    uint8_t data_rate; // WISE_DATA_RATE_T of the active config
    WISE_RADIO_PKT_FMT_T pkt_fmt;
    uint32_t phr_len_mask;
    uint8_t real802154;
    uint8_t phy_init_mode;
    uint8_t phy_mode; //moved from WISE_RADIO_CFG_T
    uint8_t wmbus_mode; //moved from WISE_RADIO_CFG_T
    
    int8_t ch_num;
    union
    {
        uint32_t *ch_map;
        uint32_t ch_freq;
    };
    WISE_RADIO_EVT_CB evt_callback;

    uint8_t intf_cfg_sts;
    WISE_RADIO_BUFFER_T buffer_pool;
    uint8_t *tx_buffer;
    uint16_t tx_buf_len;

    uint8_t *rx_buf_bank[RADIO_MAX_RX_BUF_NUM];
    uint16_t rx_buf_len;
    uint16_t rx_buf_num;
    uint32_t rx_meta_offset;

    uint16_t tx_len;
    int16_t tx_channel;
    CORE_IO_MODE_T tx_io_mode;
    int8_t tx_pwr_dbm;
    WISE_TX_TRANSITION_T tx_state_trans;

    WISE_RADIO_RX_MODE_T rx_mode;
    int16_t rx_channel;
    uint8_t rx_frame_count;
    uint8_t rx_w_index;
    uint8_t rx_r_index;

    uint32_t rx_byte_time_us;

    uint8_t crcWidth; //Notice: in byte unit
    uint8_t rxCrcLen; //CRC bytes on air after the PHR and payload, 0 without CRC (_radio_config())
    uint8_t crcInReflect; //SW CRC: 1 when the input bit order is LSB first (see _sw_crc_bytes())
    uint16_t crcTab[16];  //SW CRC: 4-bit table of the polynomial, CRC-8 in the high byte (see _resolve_crc())
    uint16_t crcXorout;   //SW CRC: final XOR
    uint8_t hwCrcErr; // why the HW cannot compute the CRC of pkt_fmt (RADIO_HW_CRC_*), 0: it can

    uint8_t radio_sts;
} RADIO_INTF_CFG_T;

// TX/RX statistics counters of every PHY
typedef struct {
    WISE_RADIO_RX_STATS_T rx_stats[RADIO_PHY_NUM];
    WISE_RADIO_TX_STATS_T tx_stats[RADIO_PHY_NUM];
} WISE_RADIO_STATS_T;

typedef void (*RX_VALIDATE_PROC_T)(RADIO_INTF_CFG_T *intf_cfg, uint8_t *pframe, WISE_RX_META_T *rx_meta, uint32_t status);
typedef uint16_t (*RX_SYNC_CALLBACK_T)(RADIO_INTF_CFG_T *intf_cfg, volatile uint8_t *pframe);

#endif
