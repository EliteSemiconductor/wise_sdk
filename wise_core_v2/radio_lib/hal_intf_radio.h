/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

#ifndef __HAL_INTF_RADIO_H__
#define __HAL_INTF_RADIO_H__

#include "esmt_chip_specific.h"
#include "types.h"
#include <stdbool.h>
#include <stdint.h>

/**
 * @enum WISE_PHY_MODE_T
 * @brief PHY operating modes; the one definition used by the wise_radio API, hal_intf and hal_drv.
 */
typedef enum 
{
    E_PHY_TRANSPARENT = 0x0, /**< Transparent (raw) PHY mode. */
    E_PHY_802154      = 0x1, /**< IEEE 802.15.4-compliant PHY mode. */
    E_PHY_CCA         = 0x2, /**< CCA PHY mode. */
    E_PHY_BLE         = 0x3, /**< BLE PHY mode. */
    E_PHY_BLE_LR      = 0x4, /**< BLE long-range PHY mode. */
    E_PHY_WMBUS       = 0x5, /**< Wireless M-Bus PHY mode. */
    E_PHY_NONE        = 0xff, /**< No PHY mode configured. */
} WISE_PHY_MODE_T;

/*
 * True when phy_mode is WMBUS and WMBUS is built in. Always false with
 * CHIP_RADIO_HAS_W_MBUS 0, so the compiler drops every WMBUS branch that
 * tests it; callers need no #if.
 */
static inline bool hal_intf_radio_is_wmbus(uint8_t phy_mode)
{
#if CHIP_RADIO_HAS_W_MBUS
    return (phy_mode == E_PHY_WMBUS);
#else
    (void)phy_mode;
    return false;
#endif
}

/* ==== define ============================================================== */
#ifndef ES_DEVICE_RADIO
#define ES_DEVICE_RADIO                                 1
#endif

#if ES_DEVICE_RADIO
#define RADIO_PHY_0_SUPPORT                             1
#else
#define RADIO_PHY_0_SUPPORT                             0
#endif

#ifdef ES_DEVICE_TRX_RADIO
#define RADIO_PHY_1_SUPPORT                             1
#else
#define RADIO_PHY_1_SUPPORT                             0
#endif

#define RADIO_PHY_NUM                                   (RADIO_PHY_0_SUPPORT + RADIO_PHY_1_SUPPORT)

// radio interrupt flags
#define HAL_RADIO_INT_TX_FIN                            0x00000001
#define HAL_RADIO_INT_TX_ERR                            0x00000002
#define HAL_RADIO_INT_RX_FIN                            0x00000004
#define HAL_RADIO_INT_RX_ERR                            0x00000008
#define HAL_RADIO_INT_CAL                               0x00000010
#define HAL_RADIO_INT_RX_SYNCWORD                       0x00000020
#define HAL_RADIO_INT_MBUS_C_FA                         0x00000040
#define HAL_RADIO_INT_MBUS_C_FB                         0x00000080

// bits of hal_intf_radio_get_tx_status()
#define HAL_RADIO_TX_STS_OK                             0x00000001
#define HAL_RADIO_TX_STS_ERR                            0x00000002
#define HAL_RADIO_TX_STS_CH_BUSY                        0x00000004
#define HAL_RADIO_TX_STS_NO_ACK                         0x00000008
#define HAL_RADIO_TX_STS_CRC_STANDALONE_ERR             0x00000010

#define INT_RX_FIN(event_info)                          (event_info->event_b.rx_ok)
#define INT_RX_ERR(event_info)                          (event_info->event_b.rx_err)
#define INT_TX_FIN(event_info)                          (event_info->event_b.tx_ok)
#define INT_TX_ERR(event_info)                          (event_info->event_b.tx_err)
#define INT_RX_SYNCWORD(evnet_info)                     (evnet_info->event_b.syncw)

// radio rx timeout
#define MAX_RX_TIMOUT                                   1280 // units: ms
// radio rx invalid ed threshold
#define RX_INVALID_SIG_THRES                            0x7FFF

/* -----HW Frame option------------------------------------------------------- */
#define FRAME_HW_PREAMBLE                               BIT0
#define FRAME_HW_SYNC_WORD                              BIT1
#define FRAME_HW_PHR                                    BIT2
#define FRAME_HW_CRC                                    BIT3
#define FRAME_HW_WHITENING                              BIT4
#define FRAME_HW_DMA_REVERSE                            BIT5
#define FRAME_HW_FEC                                    BIT6
#define FRAME_HW_MANCH                                  BIT7


/* ==== enum ============================================================== */
#ifdef CHIP_RADIO_HAS_W_MBUS_FAKE
typedef enum {
    E_HAL_DR_12P5K = 0,
    E_HAL_DR_50K,
    E_HAL_DR_100K,
    E_HAL_DR_125K,
    E_HAL_DR_200K,
    E_HAL_DR_250K,
    E_HAL_DR_500K,
    E_HAL_DR_1M,
    E_HAL_DR_2M,
    E_HAL_DR_MAX, // put it at end
} HAL_DATA_RATE_T;
#else
typedef enum {
    E_HAL_DR_4P8K = 0,
    E_HAL_DR_12P5K,
    E_HAL_DR_32P768K,
    E_HAL_DR_50K,
    E_HAL_DR_100K,
    E_HAL_DR_125K,
    E_HAL_DR_200K,
    E_HAL_DR_250K,
    E_HAL_DR_500K,
    E_HAL_DR_1M,
    E_HAL_DR_2M,
    E_HAL_DR_MAX, // put it at end
} HAL_DATA_RATE_T;
#endif

enum {
    BOARD_MATCHING_915MHZ = 0,
    BOARD_MATCHING_868MHZ = 1,
    BOARD_MATCHING_490MHZ = 2,
    BOARD_MATCHING_MAX    = 3,
};
    
enum hal_wmbus_mode {
    HAL_WMBUS_MODE_S = 0,
    HAL_WMBUS_MODE_T = 1,
    HAL_WMBUS_MODE_C = 2, 
    HAL_WMBUS_MODE_R = 3,
    HAL_WMBUS_MODE_F = 4,
};


/* ==== CRC Config ============================================================== */
typedef enum {
    E_HAL_CRC_TYPE_8 = 0,
    E_HAL_CRC_TYPE_16,
    E_HAL_CRC_TYPE_24,
    E_HAL_CRC_TYPE_32,
} HAL_CRC_TYPE_T;

#define PHR_CFG_BYTE_ENDIAN_MSB_FIRST                   (1 << 0)
#define PHR_CFG_BIT_ENDIAN_MSB_FIRST                    (1 << 1)
#define PHR_CFG_LENGTH_INCLUDE_CRC                      (1 << 2)

#define CRC_CFG_INPUT_MSB_FIRST                         (1 << 0)
#define CRC_CFG_OUTPUT_MSB_FIRST                        (1 << 1)
#define CRC_CFG_OUTPUT_BYTE_MSB_FIRST                   (1 << 3)
#define CRC_CFG_INCLUDE_HEADER                          (1 << 4)
#define CRC_CFG_INVERT                                  (1 << 5)

/* ==== Struct ============================================================== */

typedef struct radio_cfg_t {
    /*=====sys=====*/
    uint32_t mod_type;
    uint32_t ch_freq;
    uint32_t freq_devia; // uint:Hz
    uint32_t data_rate;  // uint:bps
    uint32_t sync_word[2];
    uint32_t sync_word_len; // max=8byte unit:byte
    uint8_t phy_mode;
    uint8_t pwr_mode;
    uint8_t frame_hw_opt;
    uint8_t wmbus_mode;

    /*=====whitening=====*/
    uint16_t whitening_seed;

    /*=====PHR=====*/
    uint8_t hdr_bytes;
    uint8_t hdr_config;
    uint8_t length_bit_size;
    uint8_t length_bit_offset;

    /*=====CRC=====*/
    uint8_t crc_config; //[0:1]HAL_CRC_TYPE_T
    uint32_t crc_polynomial;
    uint32_t crc_seed;
    uint8_t crc_width;
    
    /*=====tx=====*/
    uint8_t tx_pwr_lv;
    uint8_t pream_len;
    uint32_t pream;

    /*=====rx=====*/
    uint32_t rx_max_len;
} RADIO_CFG_T;

typedef struct {
    uint32_t tpm_din_hb;
    uint8_t kvc;
} TPM_CAL_PARA;

typedef struct
{
    int8_t pwr_dbm;
    int8_t gain_val;
} TX_PWR_MAPPING;

typedef enum {
    FPGA_ROLE_RF_FRONT_END = 0,
    FPGA_ROLE_DIGITAL_HOST = 1,
} FPGA_ROLE_E;

typedef struct {
    FPGA_ROLE_E role;
    uint32_t chip_id;
    uint32_t data_rate;
    uint8_t phy_mode;
    uint8_t la_en;
} FPGA_INFO_T;

// TX CSMA config, raw register values
typedef struct {
    uint16_t rssi_thd;   // CCA1[27:16], raw RSSI threshold
    uint8_t csma_mode;   // CSMA[0], 1 = TSCH mode
    uint8_t min_be;      // CSMA[11:8], minimum backoff exponent
    uint8_t max_be;      // CSMA[15:12], maximum backoff exponent
    uint8_t seed;        // CSMA[19:16], backoff random seed
    uint8_t cca_times;   // CSMA[21:20], CCA count, 128 us each
    uint8_t retry_num;   // CSMA[26:24], CSMA retry number
    uint16_t csma_time3; // CSMAT3[11:0]
} CSMA_CFG_T;

// RX status of the last frame, decoded by the MAC according to the PHY mode
typedef struct {
    uint8_t rx_ok;   // frame received OK
    uint8_t crc_err; // CRC error
    uint8_t fmt_err; // 802.15.4 only: frame format error
    uint8_t fmt_rej; // 802.15.4 only: frame rejected by filtering
    uint16_t rx_len; // received length
} HAL_RX_STATS_T;

/* ==== Function ============================================================ */

void hal_intf_radio_set_adapt(int8_t phy_idx);
void *hal_intf_radio_get_adapt(int8_t phy_idx);
void hal_intf_radio_set_isr_callback(int8_t phy_idx, HAL_ISR_CALLBACK cb_proc, void *cb_data);
void hal_intf_radio_set_int_en(int8_t phy_idx, uint32_t enMask);
uint32_t hal_intf_radio_get_int_en(int8_t phy_idx);
uint32_t hal_intf_radio_get_int_status(int8_t phy_idx);
uint32_t hal_intf_radio_get_int_mask_status(int8_t phy_idx, uint32_t intMask);
void hal_intf_radio_get_rx_info(int8_t phy_idx, void *rx_meta);
void hal_intf_radio_deinit(void);
void hal_intf_radio_set_pwr_mode(int8_t phy_idx, uint8_t mode);
void hal_intf_radio_set_tx_pwr(int8_t phy_idx, uint8_t lv);
int8_t hal_intf_radio_tx_pwr_dbm_to_raw(int8_t pwr_dbm);
int8_t hal_intf_radio_tx_pwr_raw_to_dbm(int8_t pwr_level);
uint16_t hal_intf_radio_get_cca_rssi(int8_t phy_idx);
void hal_intf_radio_enable_singletone(int8_t phy_idx, uint32_t pwr_lv, uint8_t enable);
void hal_intf_radio_print_rx_info(int8_t phy_idx);
void hal_intf_radio_set_ch(int8_t phy_idx, uint32_t ch);
void hal_intf_radio_tx_start(int8_t phy_idx, uint8_t *tx_buf, uint32_t tx_len);
void hal_intf_radio_tx_stop(int8_t phy_idx);
void hal_intf_radio_rx_start(int8_t phy_idx, uint8_t *rx_buf, uint32_t rx_len);
uint8_t hal_intf_radio_rx_stop(int8_t phy_idx);
void hal_intf_radio_set_rx_restart(int8_t phy_idx, uint8_t enable);
uint8_t hal_intf_radio_get_rx_busy(int8_t phy_idx);
HAL_STATUS hal_intf_radio_init(int8_t phy_idx, RADIO_CFG_T *radio_cfg);
void hal_intf_radio_set_panid(int8_t phy_idx, uint16_t panid);
void hal_intf_radio_set_short_addr(int8_t phy_idx, uint16_t short_addr);
void hal_intf_radio_set_long_addr(int8_t phy_idx, const uint8_t *long_addr);
HAL_STATUS hal_intf_radio_set_synthesizer(int8_t phy_idx, uint32_t ch);
HAL_STATUS hal_intf_radio_wor_start(int8_t phy_idx, uint32_t fsh_time_ms, uint32_t rx_to_ms);
uint16_t hal_intf_radio_rx_calib(int8_t phy_idx, uint8_t phy_mode, uint8_t mod_type, uint16_t rx_sig_thres);
HAL_STATUS hal_intf_radio_trig_tpm_calib(int8_t phy_idx, RADIO_CFG_T * radio_cfg);
void hal_intf_radio_get_tpm_cal_val(TPM_CAL_PARA *tpm_cal_val);
void hal_intf_radio_set_tpm_cal_val(TPM_CAL_PARA *tpm_cal_val);
void hal_intf_radio_set_dcdc_default_val(void);
HAL_STATUS hal_intf_radio_rx_config(int8_t phy_idx, RADIO_CFG_T *radio_cfg);
HAL_STATUS hal_intf_radio_tx_config(int8_t phy_idx, RADIO_CFG_T *radio_cfg);
HAL_STATUS hal_intf_radio_iq_calib(int8_t phy_idx, uint32_t ch_freq);
void hal_intf_radio_enable_bod(uint8_t enable, uint8_t bod_lv);
void hal_intf_radio_enable_prbs9(uint8_t enable);
void hal_intf_radio_enable_repeat_mode(uint32_t rpt_len, bool enable);
void hal_intf_radio_set_csma_cfg(CSMA_CFG_T *csma_cfg);
void hal_intf_radio_get_csma_cfg(CSMA_CFG_T *csma_cfg);
void hal_intf_radio_tx_csma_en(uint8_t enable);
void hal_intf_radio_get_rx_status(int8_t phy_idx, HAL_RX_STATS_T *rx_sts);
void hal_intf_radio_clear_rx_status(int8_t phy_idx);
void hal_intf_radio_set_tx_wait_for_ack(uint8_t enable);
uint32_t hal_intf_radio_get_tx_status(void);

#ifdef CHIP_RADIO_HAS_BLE
HAL_STATUS hal_intf_radio_ble_init(int8_t phy_idx, RADIO_CFG_T *radio_cfg);
#endif

#ifdef ES_DEVICE_TRX_RADIO
void hal_intf_radio_get_rx_fifo(uint8_t *rx_buf, uint32_t rx_len);
void hal_intf_radio_reset_rx_fifo(void);
#endif

void hal_intf_radio_test(uint32_t val);
void hal_intf_radio_set_ulpldo(uint8_t enable);
void hal_intf_radio_set_ulpldo_enmode(uint8_t enable);
uint8_t hal_intf_radio_is_state_idle(void);
void hal_intf_radio_trig_4fsk_tpm_cal(void);
void hal_intf_radio_modem_init(uint32_t data_rate);
#ifdef WORKAROUND_B402_INIT_CONFIG
void hal_intf_radio_init_config(void);
#endif
void hal_intf_radio_fpga_init(FPGA_INFO_T *fpga_info);
void hal_intf_radio_fpga_init_step2(FPGA_INFO_T *fpga_info);
void hal_intf_radio_set_la_init(uint8_t la_output_fmt);
void hal_intf_radio_chsd_set_zero_if(void);
uint8_t hal_intf_radio_get_tx_test_pattern(void);
void hal_intf_radio_set_tx_test_pattern(uint8_t pat_id);


#endif
