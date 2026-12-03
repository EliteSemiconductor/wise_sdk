/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

#include "wise_core.h"
#include "api/wise_sys_api.h"
#include "api/wise_tick_api.h"
#include "hal_intf_dma.h"
#include "hal_intf_wutmr.h"
#include "hal_intf_radio.h"
#include "wise_radio_api.h"
#include "hal_intf_cache.h"

static uint8_t inited = 0;
static WISE_LFOSC_SRC_T lfoscConfig;
static uint8_t _gain_ctrl_40m   = 8;
static uint8_t _gain_ctrl_40m_s = 8;

extern void _systick_backup();
extern void _systick_restore();

static bool _wise_sys_board_property_is_valid(const WISE_SYS_BOARD_PROPERTY_T *property)
{
    if ((property->ulpldo_vref >= WISE_SYS_ULPLDO_VREF_MAX) || (property->ulpldo_enmode >= WISE_SYS_ULPLDO_ENMODE_MAX)) {
        return false;
    }

    return true;
}

static void _wise_sys_apply_board_sys_property(const WISE_SYS_BOARD_PROPERTY_T *property)
{
    hal_intf_sys_tcxo_cfg(property->tcxo_output_en);
    hal_intf_sys_set_pa_type(property->pa_type);
    hal_intf_sys_set_board_match_type(property->matching_type);

    hal_intf_sys_set_xtal_cfg(property->cap_xtal_i, property->cap_xtal_o, property->maincap_xtal_i, property->maincap_xtal_o);
    //cap values above only update SW state; apply writes them to ANA so the
    //board cap is in effect before the gain change below (low gain @ POR cap 64/64 is unstable)
    hal_intf_sys_apply_xtal_cfg();
    hal_intf_sys_set_40m_gain_ctrl(property->gain_ctrl_40m);

    hal_intf_sys_set_lpxtal_cfg(property->cap_lpxtal_i, property->cap_lpxtal_o, property->maincap_lpxtal_i, property->maincap_lpxtal_o,
                                property->gain_lpxtal);
    hal_intf_sys_set_sram_size(property->sram_retain);
    hal_intf_sys_set_ext32k_lp_workaround(property->ext32k_lp_workaround);
}

static void _wise_sys_apply_board_radio_power_property(const WISE_SYS_BOARD_PROPERTY_T *property)
{
    hal_intf_radio_set_ulpldo((uint8_t)property->ulpldo_vref);
    hal_intf_radio_set_ulpldo_enmode((uint8_t)property->ulpldo_enmode);
}

void _wise_sys_init(void)
{
    uint32_t resetModules = 0xffffffff;

    if (inited) {
        return;
    }

#ifdef CHIP_LFOSC_HAS_EXT32K_STATE
    if (hal_intf_sys_is_ext32k_active()) {
        /* ANCTL reset also powers down the inherited crystal. Preserve it,
           and keep the UART0/IO exclusions of the full-reset driver path. */
        resetModules &= ~(ANA_MODULE | UART0_MODULE | GPIO_MODULE);
    }
#endif

    // Reset PMU modules, retaining an inherited EXT32K when present.
    hal_intf_pmu_module_sw_reset(resetModules);

    //todo: sys init prcedure
#ifdef CHIP_HAS_LFOSC
    memset(&lfoscConfig, 0, sizeof(WISE_LFOSC_SRC_T));
    /* The bootloader's RAM state is gone, but its EXT32K can still be active. */
    if (!hal_intf_sys_is_ext32k_active()) {
        hal_intf_pmu_lfosc_clk_disable();
    }
#endif

    //set parameters for lower currents
    hal_intf_pmu_reset_module_clock();
    hal_intf_radio_set_dcdc_default_val();

    inited = 1;
}

void wise_sys_proc()
{
}

void wise_sys_reset(void)
{
    NVIC_SystemReset();
}

void wise_sys_chip_reset()
{
    hal_intf_pmu_set_sw_reset();
}

int32_t wise_sys_get_chip_unique(uint8_t uniqueID[8])
{
    hal_intf_efuse_get_chip_unique(uniqueID);

    return WISE_SUCCESS;
}

void wise_sys_lock(void)
{
    hal_intf_sys_lock();
}

void wise_sys_remap(uint32_t remap_addr)
{
    hal_intf_sys_set_remap(remap_addr);
}

void wise_sys_set_cpu_pd(void)
{
    _systick_backup();
    hal_intf_pmu_set_cpu_pd();
    _systick_restore();
}

int8_t wise_sys_enter_sleep_mode(void)
{
    int8_t status = WISE_SUCCESS;

    hal_intf_sys_set_40m_gain_ctrl(_gain_ctrl_40m_s);

    // for phy0 radio
    hal_intf_radio_rx_stop(0);
    hal_intf_radio_set_pwr_mode(0, PWR_MODE_SLEEP);

    _systick_backup();    
    if (hal_intf_pmu_set_pwr_mode(PWR_MODE_SLEEP) != HAL_NO_ERR) {
        status = WISE_FAIL;
    }
    _systick_restore();
    
    // --------Sleep--------
    // System in Sleep mode
    // --------Wakeup-------
    hal_intf_radio_set_pwr_mode(0, PWR_MODE_ACTIVITY);
    hal_intf_pmu_set_pwr_mode(PWR_MODE_ACTIVITY);

    hal_intf_sys_set_40m_gain_ctrl(_gain_ctrl_40m);

    return status;
}

void wise_sys_enter_shutdown_mode(SYS_SHUTDOWN_CFT_T shutdownCfg)
{
#ifdef CHIP_PMU_HAS_EXTERNAL
    hal_intf_extpmu_set_shutdown((uint8_t)shutdownCfg.wake_src, shutdownCfg.shutdown_ms, shutdownCfg.wake_io_idx);
#endif
}

uint32_t wise_sys_get_chip_id(void)
{
    return hal_intf_sys_get_chip_id();
}

int32_t wise_sys_lfosc_clk_src_config(WISE_LFOSC_SRC_T clk_cfg)
{
#ifdef CHIP_HAS_LFOSC
    uint32_t clockRate = 32768;

    if (clk_cfg.clk_src > SYS_LFOSC_CLK_SRC_EXTERNAL_32K) {
        return WISE_FAIL;
    }
    if ((clk_cfg.clk_src == SYS_LFOSC_CLK_SRC_INTERNAL_32K) && (clk_cfg.mode.mode_32k > LFOSC_32K_MODE_8K)) {
        return WISE_FAIL;
    }
    if ((clk_cfg.clk_src == SYS_LFOSC_CLK_SRC_INTERNAL_16K) && (clk_cfg.mode.mode_16k > LFOSC_16K_MODE_LP_VOLT_0P6)) {
        return WISE_FAIL;
    }

    if (clk_cfg.clk_src == SYS_LFOSC_CLK_DISABLE) {
        hal_intf_pmu_lfosc_clk_disable();
    } else if (clk_cfg.clk_src <= SYS_LFOSC_CLK_SRC_EXTERNAL_32K) {
        hal_intf_sys_switch_sclk_src(clk_cfg.clk_src);

        switch (clk_cfg.clk_src) {
        case SYS_LFOSC_CLK_SRC_INTERNAL_32K: {
            switch (clk_cfg.mode.mode_32k) {
            case LFOSC_32K_MODE_32K:
                clockRate = 32768;
                break;

            case LFOSC_32K_MODE_16K:
                clockRate = 16384;
                break;

            case LFOSC_32K_MODE_8K:
                clockRate = 8192;
                break;
            }
        } break;

        case SYS_LFOSC_CLK_SRC_INTERNAL_16K:
            clockRate = 16384;
            break;

        case SYS_LFOSC_CLK_SRC_EXTERNAL_32K:
            clockRate = 32768;
            break;
        }

        hal_intf_wutmr_set_clock_base(clockRate);
    }

    memcpy(&lfoscConfig, &clk_cfg, sizeof(WISE_LFOSC_SRC_T));
    lfoscConfig.calFinish = 0;

    return WISE_SUCCESS;
#else
    return WISE_FAIL;
#endif
}

void wise_sys_lfosc_clk_get_config(WISE_LFOSC_SRC_T *clk_cfg)
{
    if (clk_cfg) {
        memcpy(clk_cfg, &lfoscConfig, sizeof(WISE_LFOSC_SRC_T));
    }
}

int32_t wise_sys_lfosc_clk_calibration()
{
#ifdef CHIP_HAS_LFOSC
    const HAL_INTERNAL_SCLK_CFG_T *clkCfg = NULL;

    if (lfoscConfig.clk_src == SYS_LFOSC_CLK_DISABLE) {
        return WISE_FAIL;
    }

    /* Use hardware readback, not calFinish, across bootloader/app handoff. */
    if ((lfoscConfig.clk_src == SYS_LFOSC_CLK_SRC_EXTERNAL_32K) && hal_intf_sys_is_ext32k_active()) {
        lfoscConfig.calFinish = 1;
        return WISE_SUCCESS;
    }

    clkCfg = hal_intf_sys_get_sclk_cfg(lfoscConfig.clk_src, lfoscConfig.mode.mode_select);
    if (!clkCfg) {
        return WISE_FAIL;
    }

    if (hal_intf_sys_exec_internal_sclk_calibration(clkCfg) != HAL_NO_ERR) {
        WISE_LOG_ERR("internal sclk calibration fail!\n");
        return WISE_FAIL;
    }

    lfoscConfig.calFinish = 1;

    return WISE_SUCCESS;
#else
    return WISE_FAIL;
#endif
}

#if 0 //kevinyang, 20250709, replaced by wise_sys_swd_config and wise_sys_tcxo_config
void wise_sys_gpio_cfg(WISE_SYS_GPIO_CFG_T *gpio_cfg)
{
    if (!gpio_cfg) {
        return;
    }

    HAL_SYS_GPIO_CFG_T hal_cfg = {.swd_enable = gpio_cfg->swd_enable, .swd_pullup = gpio_cfg->swd_pullup, .tcxo_enable = gpio_cfg->tcxo_enable};

    hal_intf_sys_gpio_cfg(&hal_cfg);
}

void wise_sys_gpio_disable_swd_tcxo(void)
{
    WISE_SYS_GPIO_CFG_T cfg = {.swd_enable = false, .swd_pullup = false, .tcxo_enable = false};
    wise_sys_gpio_cfg(&cfg);
}
#endif

void wise_sys_swd_config(bool enable)
{
    hal_intf_sys_swd_cfg(enable);
}

void wise_sys_init_dma_channel(const uint8_t *dma_func_map)
{
#ifdef CHIP_DMA_SUPPORT_PERIPHERAL
    hal_intf_dma_init_channels(dma_func_map);
#else
    hal_intf_pmu_module_clk_enable(DMA_MODULE);
#endif
}
void wise_sys_dma_channel_export(void)
{
#ifdef CHIP_DMA_SUPPORT_PERIPHERAL
    hal_intf_dma_func_map_export_printf();
#endif
}
int32_t wise_dma_memcpy_bytes(void *dst, const void *src, uint32_t byte_count)
{
    if (hal_intf_dma_channel_setup(HAL_DMA_USER, src, dst, byte_count, 2, 0) == HAL_ERR) {
        return WISE_FAIL;
    }
    hal_intf_dma_channel_trigger(HAL_DMA_USER);
    return WISE_SUCCESS;
}

void wise_sys_set_board_property(const WISE_SYS_BOARD_PROPERTY_T *property)
{
    if (property) {
        if (!_wise_sys_board_property_is_valid(property)) {
            WISE_LOG_ERR("invalid ULPLDO board property: vref=%d enmode=%d\n", property->ulpldo_vref, property->ulpldo_enmode);
            return;
        }

        _wise_sys_apply_board_sys_property(property);
        _wise_sys_apply_board_radio_power_property(property);

        _gain_ctrl_40m   = property->gain_ctrl_40m;
        _gain_ctrl_40m_s = property->gain_ctrl_40m_s;

        WISE_LOG_DBG("gain_ctrl_40m=(%d,%d)\n", _gain_ctrl_40m, _gain_ctrl_40m_s);
        /* Propagate the EXT32K workaround flag before LFOSC calibration so the ext32k path can honor it. */
        hal_intf_sys_set_ext32k_lp_workaround(property->ext32k_lp_workaround);
    }
}

void wise_sys_tcxo_config(bool enable)
{
    hal_intf_sys_tcxo_cfg(enable);
}

void wise_sys_set_pa_type(uint8_t pa_type)
{
    hal_intf_sys_set_pa_type(pa_type);
}

uint8_t wise_sys_get_pa_type(void)
{
    return hal_intf_sys_get_pa_type();
}

void wise_sys_set_board_match_type(uint8_t mat_type)
{
    hal_intf_sys_set_board_match_type(mat_type);
}

uint8_t wise_sys_get_board_match_type(void)
{
    return hal_intf_sys_get_board_match_type();
}

void wise_sys_set_xtal_cap(uint8_t cap_i, uint8_t cap_o, uint8_t maincap_i, uint8_t maincap_o)
{
    /* Store the new trim/maincap settings, then push them to the analog block. */
    hal_intf_sys_set_xtal_cfg(cap_i, cap_o, maincap_i, maincap_o);
    hal_intf_sys_apply_xtal_cfg();
}

void wise_sys_get_xtal_cap(uint8_t *cap_i, uint8_t *cap_o, uint8_t *maincap_i, uint8_t *maincap_o)
{
    uint32_t cfg = hal_intf_sys_get_xtal_cfg();

    if (cap_i) {
        *cap_i = (uint8_t)(cfg & 0xFF);
    }
    if (cap_o) {
        *cap_o = (uint8_t)((cfg >> 16) & 0xFF);
    }
    if (maincap_i) {
        *maincap_i = (uint8_t)((cfg >> 24) & 0x1);
    }
    if (maincap_o) {
        *maincap_o = (uint8_t)((cfg >> 25) & 0x1);
    }
}

void wise_sys_set_40m_gain_ctrl(uint8_t gain)
{
    /* hal_intf_sys_set_40m_gain_ctrl both stores the value and applies it to the analog block. */
    hal_intf_sys_set_40m_gain_ctrl(gain);
    _gain_ctrl_40m = gain;
}

uint8_t wise_sys_get_40m_gain_ctrl(void)
{
    return hal_intf_sys_get_40m_gain_ctrl();
}

void wise_sys_config_bod_deglitch(uint8_t dg_en, uint8_t dg_period)
{
    hal_intf_pmu_set_bod_deglitch(dg_en, dg_period);
}

void wise_sys_enable_bod(uint8_t bod_lv, uint8_t enable)
{
    if (enable) {
        wise_radio_enable_modem_clk(ENABLE);
        hal_intf_radio_enable_bod(ENABLE, bod_lv);
        wise_tick_delay_ms(10); //it needs to wait 10ms after radio enable bod
        hal_intf_pmu_enable_bod_reset(ENABLE);
    } else {
        hal_intf_pmu_enable_bod_reset(DISABLE);
        hal_intf_radio_enable_bod(DISABLE, 0);
        wise_radio_enable_modem_clk(DISABLE);
    }
}

uint32_t wise_sys_get_warm_reset_info(void)
{
    return hal_intf_pmu_get_warm_reset_info();

    /*
    uint8_t i;
    const uint8_t table_num = ARRAY_SIZE(reset_flags);

    if (reg_val & WARM_RESET_RELEVANT_MASK) {
        WISE_LOG_DBG("WARM RESET : ");

        for (i = 0; i< table_num; i++) {
            if (reg_val & reset_flags[i].mask)
                WISE_LOG_DBG(" [%s]", reset_flags[i].name);
        }
        WISE_LOG_DBG("\r\n");
    }
    
    return reg_val;
    */
}

void wise_sys_clear_warm_reset_info(void)
{
    hal_intf_pmu_clear_warm_reset_info();
}

/* ================== CACHE API ================== */
WISE_STATUS wise_sys_cache_config(CACHE_SIZE_CFG_T cache_size)
{
    WISE_STATUS status;
    CACHE_CFG_T cache_cfg;

    switch (cache_size) {
    case CACHE_SIZE_4K_BYTE:
        cache_cfg.way_mask = CACHE_WAY0_MASK;
        break;
    case CACHE_SIZE_8K_BYTE:
        cache_cfg.way_mask = (CACHE_WAY0_MASK | CACHE_WAY1_MASK);
        break;
    default:
        WISE_LOG_ERR("%s: cache size is invalid: %d \n", __func__, cache_size);
        return WISE_FAIL;
    }

    cache_cfg.cache_en      = ENABLE;
    cache_cfg.cache_cnt_en  = ENABLE;

    if(hal_intf_cache_config(&cache_cfg) == HAL_NO_ERR)
        status = WISE_SUCCESS;
    else
        status = WISE_FAIL;

    return status;
}

WISE_STATUS wise_sys_cache_invalidate(void)
{
    return (hal_intf_cache_invalidate() == HAL_NO_ERR)? WISE_SUCCESS:WISE_FAIL;
}

/* ================== ASARADC =============== */
#define ASARADC_CFG_DEF_FETCH_MODE 0
#define ASARADC_CFG_DEF_TIMER_MODE1 3
#define ASARADC_CFG_DEF_TIMER_MODE2 3
#define ASARADC_CFG_DEF_DAF_ENABLE 0
#define ASARADC_CFG_DEF_DAF_SHIFT_N 0

/* Battery channel: fixed divider level and number of conversions discarded after re-applying it. */
#define ASARADC_BATT_SCALER_LV 7
#define ASARADC_BATT_DISCARD_CNT 2
/* Time allowed for one conversion. A conversion was measured at about 0.05 ms with the default configuration. */
#define ASARADC_CONV_TIMEOUT_MS 20
/* Other channels: divider disabled. */
#define ASARADC_USER_SCALER_LV 0
/* Battery channel without hardware averaging: conversions averaged in software by wise_asaradc_read_battery_raw(). */
#define ASARADC_BATT_AVG_CNT 16
/* Calibration measurement of wise_asaradc_measure_battery_cal_raw(): number of averaged reads and their spacing. */
#define ASARADC_BATT_CAL_READ_CNT 16u
#define ASARADC_BATT_CAL_READ_GAP_MS 10u
#define ASARADC_RAW_MAX 4095

#ifdef CHIP_ADC_HAS_DAF_CTRL
/*
 * Battery channel with hardware averaging (DAF): one conversion takes 2^N samples and HR_DATA holds their sum.
 * N can be overridden at build time, range 0..10. DAF_MODE 1 with DAF_AUTOEN_MODE 0 (CONFIG_12 = 0x1) is required
 * for the noise to drop with 1/sqrt(2^N); the reset value 0x5 averages poorly. The first conversions after enabling
 * DAF or switching the input are not reliable (2 to 3 measured) and are discarded.
 */
#ifndef ASARADC_BATT_DAF_SHIFT_N
#define ASARADC_BATT_DAF_SHIFT_N 8
#endif
#if (ASARADC_BATT_DAF_SHIFT_N < 0) || (ASARADC_BATT_DAF_SHIFT_N > 10)
#error "ASARADC_BATT_DAF_SHIFT_N must be 0..10"
#endif
#define ASARADC_BATT_DAF_MODE 1u
#define ASARADC_BATT_DAF_AUTOEN false
#define ASARADC_BATT_DAF_DISCARD_CNT 3
/* Measured conversion time: about 32.8 us + 1.0 us * 2^N (N = 8: about 289 us, N = 10: about 1.06 ms). */
#define ASARADC_BATT_DAF_CONV_US (33u + (1u << ASARADC_BATT_DAF_SHIFT_N))
#if ((ASARADC_BATT_DAF_CONV_US * 10u) > (ASARADC_CONV_TIMEOUT_MS * 1000u))
#error "ASARADC_CONV_TIMEOUT_MS must leave at least 10 times the DAF conversion time"
#endif
#endif /* CHIP_ADC_HAS_DAF_CTRL */

/*
 * wise_asaradc_calibrate_battery(): the measurement is rejected when the reads of
 * wise_asaradc_measure_battery_cal_raw() differ by more than ASARADC_BATT_CAL_SPREAD_MAX codes (supply not stable),
 * when raw is above ASARADC_BATT_CAL_RAW_MAX (close to the full scale), or when raw differs from the nominal value
 * for actual_mv by more than ASARADC_BATT_CAL_TOL_PCT percent (wrong meter value or wrong supply).
 */
#ifndef ASARADC_BATT_CAL_SPREAD_MAX
#define ASARADC_BATT_CAL_SPREAD_MAX 10u
#endif
#define ASARADC_BATT_CAL_RAW_MAX 4000u
#define ASARADC_BATT_CAL_TOL_PCT 10u

/*
 * Nominal conversion: mV = raw * VREF * DIV_DEN / (FULL_SCALE * DIV_NUM). The battery input is read with the 1.6 V
 * reference; the divider ratio is (8 + scaler level) / 33, i.e. 15/33 for level 7. The slope was measured to be
 * proportional to (8 + level); the factor 33 was fitted to measurements, it is not a design value.
 */
#define ASARADC_BATT_VREF_MV 1600u
#define ASARADC_FULL_SCALE 4096u
#define ASARADC_BATT_DIV_NUM (8u + ASARADC_BATT_SCALER_LV)
#define ASARADC_BATT_DIV_DEN 33u
#define ASARADC_BATT_NOM_MV_NUM (ASARADC_BATT_VREF_MV * ASARADC_BATT_DIV_DEN)
#define ASARADC_BATT_NOM_MV_DEN (ASARADC_FULL_SCALE * ASARADC_BATT_DIV_NUM)

/* BATT_PURE_BEGIN
 * Battery conversion and calibration logic: computation only, no register access and no other API calls.
 * A host-side unit test compiles the code between BATT_PURE_BEGIN and BATT_PURE_END as it is.
 */
typedef struct {
    WISE_ASARADC_BATT_CAL_T pt1;  /* single point; cal_raw == 0 means "not set" */
    WISE_ASARADC_BATT_CAL2_T pt2; /* two points; hi_raw == 0 means "not set" */
} ASARADC_BATT_CAL_STATE_T;

/* The stored block has a fixed layout without padding. */
typedef char ASARADC_BATT_CAL_DATA_SIZE_CHECK_T[(sizeof(WISE_ASARADC_BATT_CAL_DATA_T) == 16u) ? 1 : -1];

#define ASARADC_BATT_CAL_DATA_CRC_LEN 14u

static uint16_t _batt_sat_u16(int64_t val)
{
    if (val < 0) {
        return 0;
    }
    return (val > 0xFFFF) ? 0xFFFFu : (uint16_t)val;
}

/* num / den rounded half away from zero; den > 0. */
static int64_t _batt_div_round(int64_t num, int64_t den)
{
    return (num >= 0) ? ((num + (den / 2)) / den) : -(((-num) + (den / 2)) / den);
}

static uint16_t _batt_mv_uncal(uint16_t raw)
{
    /* at most 4095 * 52800, which fits in 32 bits */
    return _batt_sat_u16((((uint32_t)raw * ASARADC_BATT_NOM_MV_NUM) + (ASARADC_BATT_NOM_MV_DEN / 2u)) / ASARADC_BATT_NOM_MV_DEN);
}

static uint16_t _batt_mv_1pt(const WISE_ASARADC_BATT_CAL_T *cal, uint16_t raw)
{
    /* mv = raw * cal_mv / cal_raw, rounded; at most 4095 * 65535, which fits in 32 bits. */
    return _batt_sat_u16((((uint32_t)raw * cal->cal_mv) + (cal->cal_raw / 2u)) / cal->cal_raw);
}

static uint16_t _batt_mv_2pt(const WISE_ASARADC_BATT_CAL2_T *cal, uint16_t raw)
{
    int64_t num = ((int64_t)raw - cal->lo_raw) * ((int64_t)cal->hi_mv - cal->lo_mv);
    int64_t den = (int64_t)cal->hi_raw - cal->lo_raw;

    return _batt_sat_u16((int64_t)cal->lo_mv + _batt_div_round(num, den));
}

static bool _batt_cal_1pt_valid(const WISE_ASARADC_BATT_CAL_T *cal)
{
    return (cal->cal_mv != 0) && (cal->cal_raw != 0) && (cal->cal_raw <= ASARADC_RAW_MAX);
}

static bool _batt_cal_2pt_valid(const WISE_ASARADC_BATT_CAL2_T *cal)
{
    return (cal->lo_raw >= 1u) && (cal->hi_raw <= ASARADC_RAW_MAX) && (cal->hi_raw > cal->lo_raw) && (cal->hi_mv > cal->lo_mv) &&
           ((uint32_t)(cal->hi_mv - cal->lo_mv) >= ASARADC_BATT_CAL_2PT_GAP_MIN_MV) && (cal->lo_mv >= ASARADC_BATT_MV_MIN) &&
           (cal->hi_mv <= ASARADC_BATT_MV_MAX);
}

static WISE_ASARADC_BATT_CAL_MODE_T _batt_cal_mode(const ASARADC_BATT_CAL_STATE_T *st)
{
    if (st->pt2.hi_raw != 0) {
        return ASARADC_BATT_CAL_2PT;
    }
    if (st->pt1.cal_raw != 0) {
        return ASARADC_BATT_CAL_1PT;
    }
    return ASARADC_BATT_CAL_NONE;
}

/* Conversion used by wise_asaradc_read_battery_mv(): two points, else single point, else nominal. */
static uint16_t _batt_mv_from_raw(const ASARADC_BATT_CAL_STATE_T *st, uint16_t raw)
{
    switch (_batt_cal_mode(st)) {
    case ASARADC_BATT_CAL_2PT:
        return _batt_mv_2pt(&st->pt2, raw);
    case ASARADC_BATT_CAL_1PT:
        return _batt_mv_1pt(&st->pt1, raw);
    default:
        return _batt_mv_uncal(raw);
    }
}

static uint16_t _batt_accuracy_mv(WISE_ASARADC_BATT_CAL_MODE_T mode)
{
    switch (mode) {
    case ASARADC_BATT_CAL_2PT:
        return ASARADC_BATT_ACCURACY_2PT_MV;
    case ASARADC_BATT_CAL_1PT:
        return ASARADC_BATT_ACCURACY_1PT_MV;
    default:
        return ASARADC_BATT_ACCURACY_UNCAL_MV;
    }
}

/* Checks of one calibration measurement taken at actual_mv. */
static WISE_STATUS _batt_cal_check_point(uint16_t actual_mv, uint16_t raw, uint16_t spread)
{
    uint32_t nominal;
    uint32_t diff;

    if ((actual_mv < ASARADC_BATT_CAL_MV_MIN) || (actual_mv > ASARADC_BATT_MV_MAX)) {
        return WISE_FAIL;
    }
    if ((raw == 0) || (raw > ASARADC_BATT_CAL_RAW_MAX) || (spread > ASARADC_BATT_CAL_SPREAD_MAX)) {
        return WISE_FAIL;
    }

    nominal = (((uint32_t)actual_mv * ASARADC_BATT_NOM_MV_DEN) + (ASARADC_BATT_NOM_MV_NUM / 2u)) / ASARADC_BATT_NOM_MV_NUM;
    diff    = (raw > nominal) ? (raw - nominal) : (nominal - raw);
    if ((diff * 100u) > (nominal * ASARADC_BATT_CAL_TOL_PCT)) {
        return WISE_FAIL;
    }

    return WISE_SUCCESS;
}

/* Two points sorted by voltage, the single point becomes the higher one. */
static bool _batt_cal_make_2pt(ASARADC_BATT_CAL_STATE_T *st, const WISE_ASARADC_BATT_CAL_T *a, const WISE_ASARADC_BATT_CAL_T *b)
{
    const WISE_ASARADC_BATT_CAL_T *lo = (a->cal_mv < b->cal_mv) ? a : b;
    const WISE_ASARADC_BATT_CAL_T *hi = (a->cal_mv < b->cal_mv) ? b : a;
    WISE_ASARADC_BATT_CAL2_T two;

    two.lo_mv  = lo->cal_mv;
    two.lo_raw = lo->cal_raw;
    two.hi_mv  = hi->cal_mv;
    two.hi_raw = hi->cal_raw;
    if (!_batt_cal_2pt_valid(&two)) {
        return false;
    }

    st->pt2 = two;
    st->pt1 = *hi;

    return true;
}

/*
 * State machine of wise_asaradc_calibrate_battery() for an accepted measurement {actual_mv, raw}:
 *   none                          -> single point
 *   single, |new - old| <  gap    -> single point replaced
 *   single, |new - old| >= gap    -> two points (single point = the higher one)
 *   two points                    -> the point with the closer voltage is replaced (a tie replaces the higher
 *                                    one); fails when the result is not a valid two-point calibration
 * st is left unchanged on failure.
 */
static WISE_STATUS _batt_cal_add_point(ASARADC_BATT_CAL_STATE_T *st, uint16_t actual_mv, uint16_t raw)
{
    ASARADC_BATT_CAL_STATE_T next = *st;
    WISE_ASARADC_BATT_CAL_T pt;
    WISE_ASARADC_BATT_CAL_T keep;
    uint32_t gap;

    pt.cal_mv  = actual_mv;
    pt.cal_raw = raw;

    switch (_batt_cal_mode(st)) {
    case ASARADC_BATT_CAL_NONE:
        next.pt1 = pt;
        break;
    case ASARADC_BATT_CAL_1PT:
        gap = (actual_mv > st->pt1.cal_mv) ? (uint32_t)(actual_mv - st->pt1.cal_mv) : (uint32_t)(st->pt1.cal_mv - actual_mv);
        if (gap < ASARADC_BATT_CAL_2PT_GAP_MIN_MV) {
            next.pt1 = pt;
        } else if (!_batt_cal_make_2pt(&next, &st->pt1, &pt)) {
            return WISE_FAIL;
        }
        break;
    default:
        if (((uint32_t)actual_mv * 2u) < ((uint32_t)st->pt2.lo_mv + st->pt2.hi_mv)) {
            keep.cal_mv  = st->pt2.hi_mv;
            keep.cal_raw = st->pt2.hi_raw;
        } else {
            keep.cal_mv  = st->pt2.lo_mv;
            keep.cal_raw = st->pt2.lo_raw;
        }
        if (!_batt_cal_make_2pt(&next, &keep, &pt)) {
            return WISE_FAIL;
        }
        break;
    }

    *st = next;

    return WISE_SUCCESS;
}

/* CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) over the members before crc, little-endian. */
static uint16_t _batt_cal_data_crc(const WISE_ASARADC_BATT_CAL_DATA_T *data)
{
    uint8_t buf[ASARADC_BATT_CAL_DATA_CRC_LEN];
    uint16_t crc = 0xFFFFu;
    uint32_t i;
    uint32_t b;

    buf[0]  = (uint8_t)(data->magic & 0xFFu);
    buf[1]  = (uint8_t)(data->magic >> 8);
    buf[2]  = data->version;
    buf[3]  = data->mode;
    buf[4]  = (uint8_t)(data->p1_mv & 0xFFu);
    buf[5]  = (uint8_t)(data->p1_mv >> 8);
    buf[6]  = (uint8_t)(data->p1_raw & 0xFFu);
    buf[7]  = (uint8_t)(data->p1_raw >> 8);
    buf[8]  = (uint8_t)(data->p2_mv & 0xFFu);
    buf[9]  = (uint8_t)(data->p2_mv >> 8);
    buf[10] = (uint8_t)(data->p2_raw & 0xFFu);
    buf[11] = (uint8_t)(data->p2_raw >> 8);
    buf[12] = (uint8_t)(data->reserved & 0xFFu);
    buf[13] = (uint8_t)(data->reserved >> 8);

    for (i = 0; i < ASARADC_BATT_CAL_DATA_CRC_LEN; i++) {
        crc ^= (uint16_t)((uint16_t)buf[i] << 8);
        for (b = 0; b < 8u; b++) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1);
        }
    }

    return crc;
}

static WISE_STATUS _batt_cal_data_encode(const ASARADC_BATT_CAL_STATE_T *st, WISE_ASARADC_BATT_CAL_DATA_T *data)
{
    WISE_ASARADC_BATT_CAL_DATA_T out;
    WISE_ASARADC_BATT_CAL_MODE_T mode = _batt_cal_mode(st);

    if (mode == ASARADC_BATT_CAL_NONE) {
        return WISE_FAIL;
    }

    out.magic    = ASARADC_BATT_CAL_DATA_MAGIC;
    out.version  = ASARADC_BATT_CAL_DATA_VERSION;
    out.mode     = (uint8_t)mode;
    out.reserved = 0;
    if (mode == ASARADC_BATT_CAL_2PT) {
        out.p1_mv  = st->pt2.lo_mv;
        out.p1_raw = st->pt2.lo_raw;
        out.p2_mv  = st->pt2.hi_mv;
        out.p2_raw = st->pt2.hi_raw;
    } else {
        out.p1_mv  = st->pt1.cal_mv;
        out.p1_raw = st->pt1.cal_raw;
        out.p2_mv  = 0;
        out.p2_raw = 0;
    }
    out.crc = _batt_cal_data_crc(&out);
    *data   = out;

    return WISE_SUCCESS;
}

/* st receives the decoded calibration; it is not written on failure. */
static WISE_STATUS _batt_cal_data_decode(const WISE_ASARADC_BATT_CAL_DATA_T *data, ASARADC_BATT_CAL_STATE_T *st)
{
    ASARADC_BATT_CAL_STATE_T out = {{0, 0}, {0, 0, 0, 0}};

    if ((data->magic != ASARADC_BATT_CAL_DATA_MAGIC) || (data->version != ASARADC_BATT_CAL_DATA_VERSION) || (data->reserved != 0) ||
        (data->crc != _batt_cal_data_crc(data))) {
        return WISE_FAIL;
    }

    if (data->mode == (uint8_t)ASARADC_BATT_CAL_1PT) {
        out.pt1.cal_mv  = data->p1_mv;
        out.pt1.cal_raw = data->p1_raw;
        if (!_batt_cal_1pt_valid(&out.pt1) || (data->p2_mv != 0) || (data->p2_raw != 0)) {
            return WISE_FAIL;
        }
    } else if (data->mode == (uint8_t)ASARADC_BATT_CAL_2PT) {
        out.pt2.lo_mv  = data->p1_mv;
        out.pt2.lo_raw = data->p1_raw;
        out.pt2.hi_mv  = data->p2_mv;
        out.pt2.hi_raw = data->p2_raw;
        if (!_batt_cal_2pt_valid(&out.pt2)) {
            return WISE_FAIL;
        }
        out.pt1.cal_mv  = data->p2_mv;
        out.pt1.cal_raw = data->p2_raw;
    } else {
        return WISE_FAIL;
    }

    *st = out;

    return WISE_SUCCESS;
}
/* BATT_PURE_END */

/* Reference selected by wise_asaradc_config(); 1.6 V until it is called. */
static WISE_ASARADC_VREF s_asaradc_user_vref = ASARADC_VREF_1P6V;
/* Battery calibration: single point and two points, stored independently. */
static ASARADC_BATT_CAL_STATE_T s_asaradc_batt_cal = {{0, 0}, {0, 0, 0, 0}};

WISE_STATUS wise_asaradc_init(void)
{
    return WISE_SUCCESS;
}

WISE_STATUS wise_asaradc_config(WISE_ASARADC_VREF vref)
{
    s_asaradc_user_vref = vref;
    hal_intf_asaradc_config((bool)vref, ASARADC_CFG_DEF_FETCH_MODE, ASARADC_CFG_DEF_TIMER_MODE1, ASARADC_CFG_DEF_TIMER_MODE2,
                            ASARADC_CFG_DEF_DAF_ENABLE, ASARADC_CFG_DEF_DAF_SHIFT_N);

    return WISE_SUCCESS;
}

static WISE_STATUS _asaradc_exec_once(uint32_t timeoutMs)
{
    WISE_STATUS result = WISE_SUCCESS;
    uint32_t startTime = 0;

    hal_intf_asaradc_set_interrupt(ENABLE);
    hal_intf_asaradc_start();

    startTime = wise_tick_get_counter();
    while (1) {
        if (hal_intf_asaradc_is_ready()) {
            result = WISE_SUCCESS;
            break;
        }

        if (((uint32_t)(wise_tick_get_counter() - startTime)) > MS_TO_CLK(timeoutMs)) {
            result = WISE_FAIL;
            break;
        }
    }

    hal_intf_asaradc_set_interrupt(DISABLE);

    return result;
}

/* The battery read switched to the 1.6 V reference: re-apply the user's reference with the divider off. */
static void _asaradc_restore_user_vref(void)
{
    uint8_t i;

    hal_intf_asaradc_set_vref_scaler((bool)s_asaradc_user_vref, false, ASARADC_USER_SCALER_LV);
    if (s_asaradc_user_vref != ASARADC_VREF_1P6V) {
        /* The reference was switched back: spend the settling conversions here, not on the next read. */
        for (i = 0; i < ASARADC_BATT_DISCARD_CNT; i++) {
            (void)_asaradc_exec_once(ASARADC_CONV_TIMEOUT_MS);
        }
    }
}

/*
 * Convert avgCnt samples from vin_sel; raw12 receives their rounded average and raw27 the last
 * high-resolution value. The vref / divider setting is re-applied before every read because
 * other code (e.g. the radio PHY setup) can overwrite ASARADC_CONFIG_1 in between. The battery input
 * uses the 1.6 V reference with a fixed divider level, and the first conversions after re-applying it
 * are discarded. The user's reference and "divider off" are restored on every exit path.
 */
static WISE_STATUS _asaradc_read_sample(ASARADC_VIN_SEL_T vin_sel, uint8_t avgCnt, uint16_t *raw12, uint32_t *raw27)
{
    WISE_STATUS result = WISE_SUCCESS;
    bool isBattery     = (vin_sel == ASARADC_VIN_BATTERY);
    uint32_t sum12     = 0;
    uint32_t last27    = 0;
    uint8_t i;

    if (avgCnt == 0) {
        return WISE_FAIL;
    }

    if (isBattery) {
        hal_intf_asaradc_set_vref_scaler((bool)ASARADC_VREF_1P6V, true, ASARADC_BATT_SCALER_LV);
    } else {
        hal_intf_asaradc_set_vref_scaler((bool)s_asaradc_user_vref, false, ASARADC_USER_SCALER_LV);
    }
    hal_intf_asaradc_set_vin_sel(vin_sel);

    if (isBattery) {
        for (i = 0; i < ASARADC_BATT_DISCARD_CNT; i++) {
            result = _asaradc_exec_once(ASARADC_CONV_TIMEOUT_MS);
            if (result != WISE_SUCCESS) {
                goto exit;
            }
        }
    }

    for (i = 0; i < avgCnt; i++) {
        result = _asaradc_exec_once(ASARADC_CONV_TIMEOUT_MS);
        if (result != WISE_SUCCESS) {
            goto exit;
        }
        sum12  += hal_intf_asaradc_get_data();
        last27  = hal_intf_asaradc_get_hr_data();
    }

    if (raw12 != NULL) {
        *raw12 = (uint16_t)((sum12 + (avgCnt / 2u)) / avgCnt);
    }
    if (raw27 != NULL) {
        *raw27 = last27;
    }

exit:
    if (isBattery) {
        _asaradc_restore_user_vref();
    }

    return (result == WISE_SUCCESS) ? WISE_SUCCESS : WISE_FAIL;
}

#ifdef CHIP_ADC_HAS_DAF_CTRL
/*
 * Battery read with hardware averaging. Order: save the DAF fields of CONFIG_1, CONFIG_12 and CONFIG_17,
 * CONFIG_12 = DAF_MODE 1 / AUTOEN 0, CONFIG_17 fetch / timer mode = the wise_asaradc_config() defaults, 1.6 V
 * reference with the battery divider level, input select, DAF on with 2^N samples, discard
 * ASARADC_BATT_DAF_DISCARD_CNT conversions, one conversion whose HR_DATA (sum of 2^N samples) is shifted right by N
 * with rounding. The read therefore does not depend on whether wise_asaradc_config() was called (the CONFIG_17
 * reset value has TIMER_MODE_2 = 0; the accuracy was measured with the config value 3). On every exit path the DAF
 * fields, CONFIG_12, CONFIG_17 and the user's reference are restored, so that wise_asaradc_read_input() /
 * wise_asaradc_read_input_hires() on other inputs behave as before.
 */
static WISE_STATUS _asaradc_read_battery_daf(uint16_t *raw12)
{
    WISE_STATUS result = WISE_SUCCESS;
    bool dafEn         = false;
    uint8_t dafShift   = 0;
    uint32_t dafModeCfg;
    uint32_t basicCfg;
    uint32_t sum;
    uint32_t raw;
    uint8_t i;

    hal_intf_asaradc_get_daf(&dafEn, &dafShift);
    dafModeCfg = hal_intf_asaradc_get_daf_mode_cfg();
    basicCfg   = hal_intf_asaradc_get_basic_cfg();

    hal_intf_asaradc_set_daf_mode(ASARADC_BATT_DAF_MODE, ASARADC_BATT_DAF_AUTOEN);
    hal_intf_asaradc_set_basic(ASARADC_CFG_DEF_FETCH_MODE, ASARADC_CFG_DEF_TIMER_MODE1, ASARADC_CFG_DEF_TIMER_MODE2);
    hal_intf_asaradc_set_vref_scaler((bool)ASARADC_VREF_1P6V, true, ASARADC_BATT_SCALER_LV);
    hal_intf_asaradc_set_vin_sel(ASARADC_VIN_BATTERY);
    hal_intf_asaradc_set_daf(true, ASARADC_BATT_DAF_SHIFT_N);

    for (i = 0; i < ASARADC_BATT_DAF_DISCARD_CNT; i++) {
        result = _asaradc_exec_once(ASARADC_CONV_TIMEOUT_MS);
        if (result != WISE_SUCCESS) {
            goto exit;
        }
    }

    result = _asaradc_exec_once(ASARADC_CONV_TIMEOUT_MS);
    if (result != WISE_SUCCESS) {
        goto exit;
    }
    sum = hal_intf_asaradc_get_hr_data();
#if (ASARADC_BATT_DAF_SHIFT_N > 0)
    raw = (sum + (1u << (ASARADC_BATT_DAF_SHIFT_N - 1))) >> ASARADC_BATT_DAF_SHIFT_N;
#else
    raw = sum;
#endif
    *raw12 = (raw > ASARADC_RAW_MAX) ? (uint16_t)ASARADC_RAW_MAX : (uint16_t)raw;

exit:
    hal_intf_asaradc_set_daf(dafEn, dafShift);
    hal_intf_asaradc_set_daf_mode_cfg(dafModeCfg);
    hal_intf_asaradc_set_basic_cfg(basicCfg);
    _asaradc_restore_user_vref();

    return (result == WISE_SUCCESS) ? WISE_SUCCESS : WISE_FAIL;
}
#endif /* CHIP_ADC_HAS_DAF_CTRL */

WISE_STATUS wise_asaradc_read_input(ASARADC_VIN_SEL_T vin_sel, uint16_t *rawValue)
{
    if (rawValue == NULL) {
        return WISE_FAIL;
    }

    return _asaradc_read_sample(vin_sel, 1, rawValue, NULL);
}

WISE_STATUS wise_asaradc_read_input_hires(ASARADC_VIN_SEL_T vin_sel, uint32_t *rawValue)
{
    if (rawValue == NULL) {
        return WISE_FAIL;
    }

    return _asaradc_read_sample(vin_sel, 1, NULL, rawValue);
}

WISE_STATUS wise_asaradc_read_battery_raw(uint16_t *rawValue)
{
    if (rawValue == NULL) {
        return WISE_FAIL;
    }

#ifdef CHIP_ADC_HAS_DAF_CTRL
    return _asaradc_read_battery_daf(rawValue);
#else
    return _asaradc_read_sample(ASARADC_VIN_BATTERY, ASARADC_BATT_AVG_CNT, rawValue, NULL);
#endif
}

WISE_STATUS wise_asaradc_measure_battery_cal_raw(uint16_t *rawValue, uint16_t *spread)
{
    uint32_t sum   = 0;
    uint16_t raw   = 0;
    uint16_t rawLo = 0xFFFF;
    uint16_t rawHi = 0;
    uint32_t i;

    if (rawValue == NULL) {
        return WISE_FAIL;
    }

    for (i = 0; i < ASARADC_BATT_CAL_READ_CNT; i++) {
        if (wise_asaradc_read_battery_raw(&raw) != WISE_SUCCESS) {
            return WISE_FAIL;
        }
        sum   += raw;
        rawLo  = (raw < rawLo) ? raw : rawLo;
        rawHi  = (raw > rawHi) ? raw : rawHi;
        wise_tick_delay_ms(ASARADC_BATT_CAL_READ_GAP_MS);
    }

    *rawValue = (uint16_t)((sum + (ASARADC_BATT_CAL_READ_CNT / 2u)) / ASARADC_BATT_CAL_READ_CNT);
    if (spread != NULL) {
        *spread = (uint16_t)(rawHi - rawLo);
    }

    return WISE_SUCCESS;
}

WISE_STATUS wise_asaradc_set_battery_cal(const WISE_ASARADC_BATT_CAL_T *cal)
{
    if ((cal == NULL) || !_batt_cal_1pt_valid(cal)) {
        return WISE_FAIL;
    }

    s_asaradc_batt_cal.pt1 = *cal;

    return WISE_SUCCESS;
}

WISE_STATUS wise_asaradc_get_battery_cal(WISE_ASARADC_BATT_CAL_T *cal)
{
    if ((cal == NULL) || (s_asaradc_batt_cal.pt1.cal_raw == 0)) {
        return WISE_FAIL;
    }

    *cal = s_asaradc_batt_cal.pt1;

    return WISE_SUCCESS;
}

WISE_STATUS wise_asaradc_set_battery_cal_2pt(const WISE_ASARADC_BATT_CAL2_T *cal)
{
    if ((cal == NULL) || !_batt_cal_2pt_valid(cal)) {
        return WISE_FAIL;
    }

    s_asaradc_batt_cal.pt2 = *cal;

    return WISE_SUCCESS;
}

WISE_STATUS wise_asaradc_get_battery_cal_2pt(WISE_ASARADC_BATT_CAL2_T *cal)
{
    if ((cal == NULL) || (s_asaradc_batt_cal.pt2.hi_raw == 0)) {
        return WISE_FAIL;
    }

    *cal = s_asaradc_batt_cal.pt2;

    return WISE_SUCCESS;
}

WISE_STATUS wise_asaradc_clear_battery_cal(void)
{
    s_asaradc_batt_cal.pt1.cal_mv  = 0;
    s_asaradc_batt_cal.pt1.cal_raw = 0;
    s_asaradc_batt_cal.pt2.lo_mv   = 0;
    s_asaradc_batt_cal.pt2.lo_raw  = 0;
    s_asaradc_batt_cal.pt2.hi_mv   = 0;
    s_asaradc_batt_cal.pt2.hi_raw  = 0;

    return WISE_SUCCESS;
}

WISE_ASARADC_BATT_CAL_MODE_T wise_asaradc_get_battery_cal_mode(void)
{
    return _batt_cal_mode(&s_asaradc_batt_cal);
}

uint16_t wise_asaradc_get_battery_accuracy_mv(void)
{
    return _batt_accuracy_mv(_batt_cal_mode(&s_asaradc_batt_cal));
}

WISE_STATUS wise_asaradc_read_battery_mv(uint16_t *mv)
{
    uint16_t raw = 0;

    if (mv == NULL) {
        return WISE_FAIL;
    }

    if (wise_asaradc_read_battery_raw(&raw) != WISE_SUCCESS) {
        return WISE_FAIL;
    }

    *mv = _batt_mv_from_raw(&s_asaradc_batt_cal, raw);

    return WISE_SUCCESS;
}

WISE_STATUS wise_asaradc_read_battery_mv_uncal(uint16_t *mv)
{
    uint16_t raw = 0;

    if (mv == NULL) {
        return WISE_FAIL;
    }

    if (wise_asaradc_read_battery_raw(&raw) != WISE_SUCCESS) {
        return WISE_FAIL;
    }

    *mv = _batt_mv_uncal(raw);

    return WISE_SUCCESS;
}

WISE_STATUS wise_asaradc_calibrate_battery(uint16_t actual_mv)
{
    uint16_t raw    = 0;
    uint16_t spread = 0;

    /* Reject an unusable voltage before spending the measurement time. */
    if ((actual_mv < ASARADC_BATT_CAL_MV_MIN) || (actual_mv > ASARADC_BATT_MV_MAX)) {
        return WISE_FAIL;
    }
    if (wise_asaradc_measure_battery_cal_raw(&raw, &spread) != WISE_SUCCESS) {
        return WISE_FAIL;
    }
    if (_batt_cal_check_point(actual_mv, raw, spread) != WISE_SUCCESS) {
        return WISE_FAIL;
    }

    return _batt_cal_add_point(&s_asaradc_batt_cal, actual_mv, raw);
}

WISE_STATUS wise_asaradc_get_battery_cal_data(WISE_ASARADC_BATT_CAL_DATA_T *data)
{
    if (data == NULL) {
        return WISE_FAIL;
    }

    return _batt_cal_data_encode(&s_asaradc_batt_cal, data);
}

WISE_STATUS wise_asaradc_set_battery_cal_data(const WISE_ASARADC_BATT_CAL_DATA_T *data)
{
    ASARADC_BATT_CAL_STATE_T st;

    if ((data == NULL) || (_batt_cal_data_decode(data, &st) != WISE_SUCCESS)) {
        (void)wise_asaradc_clear_battery_cal();
        return WISE_FAIL;
    }

    s_asaradc_batt_cal = st;

    return WISE_SUCCESS;
}

//kevinyang, 20251114, keep these APIs as internal test
typedef struct {
    uint16_t code; /* ADC raw code (e.g., 0..4095) */
    int32_t mv;    /* measured voltage in millivolts */
} WISE_ASARADC_PT_T;

typedef struct {
    uint16_t x1, x2;          /* inclusive range [x1, x2] */
    int32_t slope_uV_per_LSB; /* uV/LSB */
    int32_t offset_uV;        /* uV: uV = slope*code + offset */
} WISE_ASARADC_SEG_T;

typedef struct {
    WISE_ASARADC_PT_T pts[ASARADC_MAX_POINTS]; /* sorted copy of user points   */
    uint8_t npts;
    WISE_ASARADC_SEG_T segs[ASARADC_MAX_POINTS - 1]; /* derived segments             */
    uint8_t nsegs;
    bool clamp; /* true: clamp; false: extrapolate */
} WISE_ASARADC_CALIB_T;

WISE_STATUS wise_asaradc_config_detail(WISE_ASARADC_VREF vref, bool fetch_mode, uint8_t timer_mode1, uint8_t timer_mode2, bool daf_enable,
                                       uint8_t daf_shift_n, ASARADC_VIN_SEL_T vin_sel);
void wise_asaradc_start(void);
bool wise_asaradc_is_ready(void);
void wise_asaradc_enable_interrupt(bool enable);
bool wise_asaradc_check_interrupt(void);
void wise_asaradc_clear_interrupt(void);
bool wise_asaradc_read_data(WISE_ASARADC_DATA_T *result);
bool wise_asaradc_capture_once(ASARADC_VIN_SEL_T vin_sel, WISE_ASARADC_DATA_T *out_data);
int32_t wise_asaradc_code_to_mV(uint16_t code);
bool wise_asaradc_cal_table_set(const uint16_t *code, const int32_t *mv, uint8_t n, bool clamp);

WISE_STATUS wise_asaradc_config_detail(WISE_ASARADC_VREF vref, bool fetch_mode, uint8_t timer_mode1, uint8_t timer_mode2, bool daf_enable,
                                       uint8_t daf_shift_n, ASARADC_VIN_SEL_T vin_sel)
{
    s_asaradc_user_vref = vref;
    hal_intf_asaradc_config((bool)vref, fetch_mode, timer_mode1, timer_mode2, daf_enable, daf_shift_n);
    hal_intf_asaradc_set_vin_sel(vin_sel);
    return WISE_SUCCESS;
}

void wise_asaradc_start(void)
{
    hal_intf_asaradc_start();
}

bool wise_asaradc_is_ready(void)
{
    return hal_intf_asaradc_is_ready();
}

void wise_asaradc_enable_interrupt(bool enable)
{
    hal_intf_asaradc_set_interrupt(enable);

    if (enable) {
        NVIC_EnableIRQ((IRQn_Type)ASARADC_IRQn);
    } else {
        NVIC_DisableIRQ((IRQn_Type)ASARADC_IRQn);
    }
}

bool wise_asaradc_check_interrupt(void)
{
    return hal_intf_asaradc_get_int_masked_status();
}

void wise_asaradc_clear_interrupt(void)
{
    hal_intf_asaradc_clear_int_status();
}

bool wise_asaradc_read_data(WISE_ASARADC_DATA_T *result)
{
    if (!hal_intf_asaradc_is_ready()) {
        return false;
    }

    result->data_12bit = hal_intf_asaradc_get_data();
    result->data_27bit = hal_intf_asaradc_get_hr_data();

    return true;
}

bool wise_asaradc_capture_once(ASARADC_VIN_SEL_T vin_sel, WISE_ASARADC_DATA_T *out_data)
{
    hal_intf_asaradc_set_vin_sel(vin_sel);
    wise_asaradc_enable_interrupt(ENABLE);
    hal_intf_asaradc_start();
    uint32_t startTime = wise_tick_get_counter();
    while (wise_asaradc_is_ready() == FALSE) {
        if (((uint32_t)(wise_tick_get_counter() - startTime)) > MS_TO_CLK(2000)) {
            wise_asaradc_enable_interrupt(DISABLE);
            return false;
        }
    }
    wise_asaradc_enable_interrupt(DISABLE);
    out_data->data_12bit = hal_intf_asaradc_get_data();
    out_data->data_27bit = hal_intf_asaradc_get_hr_data();

    return true;
}

/* ----------------------- Utilities ---------------------------------------- */
static WISE_ASARADC_CALIB_T g_calib_ctx;

static inline void swap_pts(WISE_ASARADC_PT_T *a, WISE_ASARADC_PT_T *b)
{
    WISE_ASARADC_PT_T t = *a;

    *a = *b;
    *b = t;
}

static void sort_by_code(WISE_ASARADC_PT_T *p, uint8_t n)
{
    for (uint8_t i = 1; i < n; ++i) {
        uint8_t j = i;
        while (j > 0 && p[j - 1].code > p[j].code) {
            swap_pts(&p[j - 1], &p[j]);
            --j;
        }
    }
}

/* Find segment: return index where segs[idx] satisfies x1 <= code <= x2; 
   return 0xFF if not found */
static uint8_t find_segment(const WISE_ASARADC_CALIB_T *c, uint16_t code)
{
    for (uint8_t i = 0; i < c->nsegs; ++i) {
        if (code >= c->segs[i].x1 && code <= c->segs[i].x2) {
            return i;
        }
    }
    return 0xFF;
}

/**
 * @brief Initialize calibration from user points (code,mV). 
 * @param ctx    Calibration context (output).
 * @param in     User adc points array 
 * @param n      Number of points (>=2, <=ASARADC_MAX_POINTS).
 * @param clamp  true: clamp out-of-range to end points; false: extrapolate.
 */
int asaradc_calib_init(WISE_ASARADC_CALIB_T *ctx, const WISE_ASARADC_PT_T *in, uint8_t n, bool clamp)
{
    if (!ctx || !in || n < 2 || n > ASARADC_MAX_POINTS) {
        return -1; /* invalid args */
    }

    /* copy & sort */
    for (uint8_t i = 0; i < n; ++i) {
        ctx->pts[i] = in[i];
    }
    sort_by_code(ctx->pts, n);

    /* build segments */
    for (uint8_t i = 0; i < n - 1; ++i) {
        if (ctx->pts[i + 1].code == ctx->pts[i].code) {
            return -2; /* duplicate code detected */
        }

        int32_t dy_mV = (int32_t)ctx->pts[i + 1].mv - (int32_t)ctx->pts[i].mv;
        int32_t dx    = (int32_t)ctx->pts[i + 1].code - (int32_t)ctx->pts[i].code;
        if (dx == 0) {
            return -3; /* zero-length segment */
        }

        /* Input voltage(uV) = slope * code + offset */
        int32_t slope_uV  = (dy_mV * 1000) / dx; /* uV/LSB */
        int32_t offset_uV = (int32_t)ctx->pts[i].mv * 1000 - slope_uV * (int32_t)ctx->pts[i].code;

        ctx->segs[i].x1               = ctx->pts[i].code;
        ctx->segs[i].x2               = ctx->pts[i + 1].code;
        ctx->segs[i].slope_uV_per_LSB = slope_uV;
        ctx->segs[i].offset_uV        = offset_uV;
    }

    ctx->npts  = n;
    ctx->nsegs = n - 1;
    ctx->clamp = clamp;
    return 0;
}

/**
 * @brief Build the global calibration table (user provides code[] / mv[])
 * @param code   Array of raw ADC codes, length n
 * @param mv     Array of voltages in mV, length n
 * @param n      Number of points (>=2 && <=ASARADC_MAX_POINTS)
 * @param clamp  true: clamp to endpoints; false: allow extrapolation
 * @return true on success; false on failure (invalid args / duplicate code / zero-length segment)
 */
bool wise_asaradc_cal_table_set(const uint16_t *code, const int32_t *mv, uint8_t n, bool clamp)
{
    if (!code || !mv || n < 2 || n > ASARADC_MAX_POINTS) {
        return false;
    }

    WISE_ASARADC_PT_T tmp[ASARADC_MAX_POINTS];
    for (uint8_t i = 0; i < n; ++i) {
        tmp[i].code = (uint16_t)code[i];
        tmp[i].mv   = (int32_t)mv[i];
    }

    int rc = asaradc_calib_init(&g_calib_ctx, tmp, (uint8_t)n, clamp);
    return (rc == 0);
}

/**
 * @brief Convert raw code to mV 
 * @param ctx   Initialized calibration context.
 * @param code  ADC raw code.
 */
static int32_t asaradc_code_to_mV(const WISE_ASARADC_CALIB_T *ctx, uint16_t code)
{
    if (!ctx || ctx->nsegs == 0) {
        return 0;
    }

    uint8_t idx                   = find_segment(ctx, code);
    const WISE_ASARADC_SEG_T *seg = NULL;

    if (idx == 0xFF) {
        if (ctx->clamp) {
            /* Clamp to endpoints (return endpoint mV directly) */
            if (code < ctx->pts[0].code) {
                int32_t uV = (int32_t)ctx->pts[0].mv * 1000;
                return (uV + 500) / 1000;
            } else {
                int32_t uV = (int32_t)ctx->pts[ctx->npts - 1].mv * 1000;
                return (uV + 500) / 1000;
            }
        } else {
            /* Extrapolate: use the first or last segment coefficients */
            seg = (code < ctx->segs[0].x1) ? &ctx->segs[0] : &ctx->segs[ctx->nsegs - 1];
        }
    } else {
        seg = &ctx->segs[idx];
    }

    int32_t uV = seg->slope_uV_per_LSB * (int32_t)code + seg->offset_uV;
    /* Round to nearest mV */
    return (uV >= 0) ? (uV + 500) / 1000 : (uV - 500) / 1000;
}

int32_t wise_asaradc_code_to_mV(uint16_t code)
{
    return asaradc_code_to_mV(&g_calib_ctx, code);
}
