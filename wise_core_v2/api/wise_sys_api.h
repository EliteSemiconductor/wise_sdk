/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file wise_sys_api.h
 * @brief System-level APIs for initialization, chip information, power control,
 *        DMA channel configuration, oscillator setup, and ASARADC access.
 *
 * @ingroup WISE_SYS
 *
 * This header exposes system-wide functionality such as reset control, chip ID
 * queries, sleep/shutdown management, DMA mapping, oscillator selection,
 * board-level RF properties, and ASARADC sensor read operations.
 */

#ifndef __WISE_SYS_API_H
#define __WISE_SYS_API_H

#include "wise_core.h"
//#include "cmsis/include/er8xxx.h"
#include "hal_intf_efuse.h"
#include "hal_intf_pmu.h"
#include "hal_intf_dma.h"
#include "radio_lib/hal_intf_radio.h"
#include "hal_intf_sys.h"
#include "hal_intf_extpmu.h"
#include "types.h"
#include <stdint.h>

/**
 * @defgroup WISE_SYS WISE System APIs
 * @ingroup WISE_CORE_API
 * @brief System initialization, power control, DMA configuration, LFOSC, and ADC.
 * @{
 */

#define CHIP_UNIQUE_LEN 8 /**< Length of the unique device ID (bytes). */

#define SYS_DMA_CHANNEL_NUM 6 /**< Total number of DMA channels. */

#ifndef ASARADC_MAX_POINTS
#define ASARADC_MAX_POINTS 6
#endif

#define RESET_INFO_SYS_REQ BIT0
#define RESET_INFO_WDOG_RST BIT1
#define RESET_INFO_LOCKUP_RST BIT2
#define RESET_INFO_BOD_RST BIT3
#define RESET_INFO_CHIP_RST BIT6
#define RESET_INFO_EXT_PMU_RST BIT7
#define WARM_RESET_RELEVANT_MASK                                                                                                                     \
    (RESET_INFO_SYS_REQ | RESET_INFO_WDOG_RST | RESET_INFO_LOCKUP_RST | RESET_INFO_BOD_RST | RESET_INFO_CHIP_RST | RESET_INFO_EXT_PMU_RST)

/**
 * @enum SYS_DMA_FUNC_MAP
 * @brief DMA function mapping values for each peripheral.
 *
 * These enumerations map a DMA channel to a specific peripheral direction.
 */
enum {
    SYS_DMA_FUNC_UNSED  = 0, /**< Unused DMA channel mapping. */
    SYS_DMA_FUNC_AES_IN = 3, /**< AES input channel. */
    SYS_DMA_FUNC_AES_OUT,    /**< AES output channel. */
    SYS_DMA_FUNC_AES_AUTH_IN,/**< AES authentication input channel. */
    SYS_DMA_FUNC_SHA,        /**< SHA hash engine input channel. */
    SYS_DMA_FUNC_SPI0_TX,    /**< SPI0 transmit channel. */
    SYS_DMA_FUNC_SPI0_RX,    /**< SPI0 receive channel. */
    SYS_DMA_FUNC_SPI1_TX,    /**< SPI1 transmit channel. */
    SYS_DMA_FUNC_SPI1_RX,    /**< SPI1 receive channel. */
    SYS_DMA_FUNC_UART0_TX,   /**< UART0 transmit channel. */
    SYS_DMA_FUNC_UART0_RX,   /**< UART0 receive channel. */
    SYS_DMA_FUNC_UART1_TX,   /**< UART1 transmit channel. */
    SYS_DMA_FUNC_UART1_RX,   /**< UART1 receive channel. */
    SYS_DMA_FUNC_UART2_TX,   /**< UART2 transmit channel. */
    SYS_DMA_FUNC_UART2_RX,   /**< UART2 receive channel. */
    SYS_DMA_FUNC_I2C0_TX,    /**< I2C0 transmit channel. */
    SYS_DMA_FUNC_I2C0_RX,    /**< I2C0 receive channel. */
    SYS_DMA_FUNC_I2C1_TX,    /**< I2C1 transmit channel. */
    SYS_DMA_FUNC_I2C1_RX,    /**< I2C1 receive channel. */
    SYS_DMA_FUNC_USER,       /**< User-defined DMA channel function. */
    SYS_DMA_FUNC_MAX         /**< Maximum number of DMA functions. */
};

/**
 * @enum LFOSC_32K_MODE_T
 * @brief 32K LFOSC operational modes.
 */
typedef enum {
    LFOSC_32K_MODE_32K = 0, /**< Standard 32 kHz mode. */
    LFOSC_32K_MODE_16K,     /**< 16 kHz derived mode. */
    LFOSC_32K_MODE_8K,      /**< 8 kHz derived mode. */
} LFOSC_32K_MODE_T;

/**
 * @enum LFOSC_16K_MODE_T
 * @brief 16K LFOSC operational modes.
 */
typedef enum {
    LFOSC_16K_MODE_TEMP_COMP = 0, /**< Temperature-compensated mode. */
    LFOSC_16K_MODE_32K,           /**< 32K derived mode. */
    LFOSC_16K_MODE_LOW_POWER,     /**< Low-power mode. */
    LFOSC_16K_MODE_LP_VOLT_0P6,   /**< 0.6 V low-power variant. */
} LFOSC_16K_MODE_T;

/**
 * @enum CACHE_SIZE_CFG_T
 * @brief Selectable XIP flash cache sizes.
 *
 * The cache is 2-way set associative with a 32-byte line. Each way is 4 KB, so
 * the size selection is really a way-enable selection.
 */
typedef enum {
    CACHE_SIZE_4K_BYTE = 0, /**< WAY0 only. */
    CACHE_SIZE_8K_BYTE = 1, /**< WAY0 and WAY1, the full cache. */
} CACHE_SIZE_CFG_T;

/**
 * @struct WISE_ASARADC_DATA_T
 * @brief ASARADC reading container (12-bit and high-resolution 27-bit data).
 */
typedef struct {
    uint16_t data_12bit; /**< 12-bit raw ADC data. */
    uint32_t data_27bit; /**< High-resolution 27-bit ADC data. */
} WISE_ASARADC_DATA_T;

/**
 * @enum WISE_ASARADC_BATT_CAL_MODE_T
 * @brief Battery voltage conversion used by wise_asaradc_read_battery_mv(), see
 *        wise_asaradc_get_battery_cal_mode().
 *
 * @par Quick start
 * @code
 * uint16_t mv;
 *
 * wise_asaradc_init();
 * wise_asaradc_read_battery_mv(&mv);         // any time: uses the best calibration available
 * wise_asaradc_calibrate_battery(actual_mv); // production: once = single point, again at another voltage = two points
 * @endcode
 * In production, hold the battery pin at a known voltage, measured with a meter, and call
 * wise_asaradc_calibrate_battery() with that voltage. For two-point calibration call it again at a second voltage at
 * least ::ASARADC_BATT_CAL_2PT_GAP_MIN_MV away (about 2.0 V and 3.0 V). Store the block returned by
 * wise_asaradc_get_battery_cal_data() in non-volatile memory and pass it to wise_asaradc_set_battery_cal_data()
 * after every boot. Without a calibration wise_asaradc_read_battery_mv() uses the nominal conversion.
 * wise_asaradc_config() is not needed for the battery functions: every battery read applies the reference, divider,
 * timing and hardware averaging it needs and restores the previous settings afterwards.
 *
 * @par Comparison of the three methods
 * | Method | Production step | Measured maximum error (2 boards, room temperature, 1.80 to 3.00 V) |
 * |---|---|---|
 * | None (nominal), wise_asaradc_read_battery_mv_uncal() | none | -3 to +39 mV (the two boards: -3 to +9 and +29 to +39 mV) |
 * | Single point | each chip measured once at one known voltage | 9 to 15 mV (calibration at 2.25 V or about 3.0 V; calibrating below 1.9 V gives up to 24 mV) |
 * | Two points | each chip measured once at each of two known voltages | 5 to 6 mV (calibration at about 2.0 V and 3.0 V); badly chosen points give up to 12 to 14 mV |
 *
 * @par Recommendation and limits
 * - Recommended: single-point calibration of each chip for low-battery notification and similar uses. Use two
 *   points only when the error must stay within 10 mV. No calibration only suits products that accept about 40 mV
 *   of error plus a margin for noise.
 * - A calibration belongs to one chip. Do not write the calibration of one chip to another one: applied across
 *   boards the error was 30 to 53 mV.
 * - The error of the voltage measurement used for calibration goes into the result by the same amount.
 * - The figures above were measured on 2 boards at room temperature. They are neither a production distribution
 *   nor a guarantee over temperature; keep your own margin.
 * - Usable range: VBAT 1.80 V and above. With the fixed divider level the reading saturates at about 3.5 V.
 *   Calibration points are accepted up to ::ASARADC_BATT_MV_MAX (3.3 V), but there is no measured accuracy for
 *   calibration or reading between 3.0 V and 3.3 V (the meter resolution was not sufficient there).
 * - Noise of one read (hardware average of 256 samples, the default): about 0.6 mV 1 sigma.
 */
typedef enum {
    ASARADC_BATT_CAL_NONE = 0, /**< No calibration: nominal conversion, see wise_asaradc_read_battery_mv_uncal(). */
    ASARADC_BATT_CAL_1PT,      /**< Single-point calibration, see ::WISE_ASARADC_BATT_CAL_T. */
    ASARADC_BATT_CAL_2PT,      /**< Two-point calibration, see ::WISE_ASARADC_BATT_CAL2_T. */
} WISE_ASARADC_BATT_CAL_MODE_T;

/** Lowest battery voltage, in mV, accepted for a two-point calibration point. Below it the raw value is not
 *  proportional to the battery voltage. */
#define ASARADC_BATT_MV_MIN 1800u
/** Highest battery voltage, in mV, accepted as a calibration point. */
#define ASARADC_BATT_MV_MAX 3300u
/** Lowest actual_mv accepted by wise_asaradc_calibrate_battery(): calibrating between 1.8 V and 1.9 V gave
 *  errors up to 24 mV. */
#define ASARADC_BATT_CAL_MV_MIN 1900u
/** Minimum distance, in mV, between the two points of a two-point calibration. Closer points give errors
 *  above 100 mV. */
#define ASARADC_BATT_CAL_2PT_GAP_MIN_MV 600u

/** Measured maximum error without calibration, in mV, see wise_asaradc_get_battery_accuracy_mv(). */
#define ASARADC_BATT_ACCURACY_UNCAL_MV 40u
/** Measured maximum error with single-point calibration at about 2.25 V or about 3.0 V, in mV, see
 *  wise_asaradc_get_battery_accuracy_mv(). */
#define ASARADC_BATT_ACCURACY_1PT_MV 15u
/** Measured maximum error with two-point calibration at about 2.0 V and about 3.0 V, in mV, see
 *  wise_asaradc_get_battery_accuracy_mv(). */
#define ASARADC_BATT_ACCURACY_2PT_MV 6u

/** WISE_ASARADC_BATT_CAL_DATA_T::magic of a valid calibration block. */
#define ASARADC_BATT_CAL_DATA_MAGIC 0xBA7Du
/** WISE_ASARADC_BATT_CAL_DATA_T::version written by this SDK. */
#define ASARADC_BATT_CAL_DATA_VERSION 1u

/**
 * @struct WISE_ASARADC_BATT_CAL_T
 * @brief Single-point calibration of the battery voltage measurement.
 *
 * Both members are taken at the same moment: the battery voltage measured with an external meter, and the
 * raw value at that voltage, see wise_asaradc_measure_battery_cal_raw(). wise_asaradc_calibrate_battery() does
 * both steps in one call.
 *
 * @note cal_raw depends on the reference and divider setting the SDK uses for the battery input. Calibrate
 *       again if an SDK update changes how the battery input is read. Changing from software to hardware
 *       averaging changed the average by less than 0.3 code, so a calibration taken with either stays valid.
 * @note Accuracy: the conversion assumes that the raw value is proportional to the battery voltage, so the
 *       error grows with the distance from cal_mv. See ::WISE_ASARADC_BATT_CAL_MODE_T for the measured error
 *       (9 to 15 mV with the calibration point at 2.25 V or about 3.0 V). Do not calibrate below 1.9 V, and do
 *       not rely on the result below 1.8 V, where the raw value is no longer proportional to the battery voltage.
 */
typedef struct {
    uint16_t cal_mv;  /**< Battery voltage at calibration time, in mV. Must not be 0. */
    uint16_t cal_raw; /**< wise_asaradc_measure_battery_cal_raw() result at cal_mv. Valid range 1..4095. */
} WISE_ASARADC_BATT_CAL_T;

/**
 * @struct WISE_ASARADC_BATT_CAL2_T
 * @brief Two-point calibration of the battery voltage measurement.
 *
 * Each point is taken like the point of ::WISE_ASARADC_BATT_CAL_T. The conversion is the straight line through
 * both points: mV = lo_mv + (raw - lo_raw) * (hi_mv - lo_mv) / (hi_raw - lo_raw).
 *
 * Requirements: lo_raw >= 1, hi_raw <= 4095, hi_raw > lo_raw, hi_mv > lo_mv, hi_mv - lo_mv >=
 * ::ASARADC_BATT_CAL_2PT_GAP_MIN_MV, lo_mv >= ::ASARADC_BATT_MV_MIN and hi_mv <= ::ASARADC_BATT_MV_MAX.
 * Points about 2.0 V and 3.0 V are recommended, see ::WISE_ASARADC_BATT_CAL_MODE_T.
 */
typedef struct {
    uint16_t lo_mv;  /**< Battery voltage of the lower point, in mV. */
    uint16_t lo_raw; /**< wise_asaradc_measure_battery_cal_raw() result at lo_mv. */
    uint16_t hi_mv;  /**< Battery voltage of the higher point, in mV. */
    uint16_t hi_raw; /**< wise_asaradc_measure_battery_cal_raw() result at hi_mv. */
} WISE_ASARADC_BATT_CAL2_T;

/**
 * @struct WISE_ASARADC_BATT_CAL_DATA_T
 * @brief Battery calibration as one block to store in non-volatile memory.
 *
 * Get it with wise_asaradc_get_battery_cal_data() after calibration, store its sizeof() bytes as they are, and
 * hand them to wise_asaradc_set_battery_cal_data() after every boot. The application does not need to interpret
 * the members. The size is 16 bytes without padding; the CRC covers the members before it in little-endian byte
 * order. Erased flash (all 0xFF) and all 0 are rejected by the magic.
 */
typedef struct {
    uint16_t magic;    /**< ::ASARADC_BATT_CAL_DATA_MAGIC. */
    uint8_t version;   /**< ::ASARADC_BATT_CAL_DATA_VERSION. */
    uint8_t mode;      /**< ::ASARADC_BATT_CAL_1PT or ::ASARADC_BATT_CAL_2PT. */
    uint16_t p1_mv;    /**< Single point: its voltage in mV. Two points: the lower voltage. */
    uint16_t p1_raw;   /**< Raw value at p1_mv. */
    uint16_t p2_mv;    /**< Single point: 0. Two points: the higher voltage in mV. */
    uint16_t p2_raw;   /**< Single point: 0. Two points: raw value at p2_mv. */
    uint16_t reserved; /**< Always 0. */
    uint16_t crc;      /**< CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF) of the 14 bytes before it. */
} WISE_ASARADC_BATT_CAL_DATA_T;

/**
 * @enum WISE_ASARADC_VREF
 * @brief ASARADC voltage reference selection.
 *
 * The selection applies to all inputs except ::ASARADC_VIN_BATTERY. When reading the battery input the
 * driver temporarily uses the 1.6 V reference and restores the selected one afterwards.
 */
typedef enum {
    ASARADC_VREF_1P6V = 0, /**< 1.6 V reference. */
    ASARADC_VREF_2P4V      /**< 2.4 V reference. */
} WISE_ASARADC_VREF;

/**
 * @enum WISE_SYS_ULPLDO_VREF_T
 * @brief ULPLDO reference voltage selection.
 */
typedef enum {
    WISE_SYS_ULPLDO_VREF_NORMAL = 0, /**< Default reference voltage. */
    WISE_SYS_ULPLDO_VREF_ULTRA_LOW,  /**< Ultra-low reference voltage. */
    WISE_SYS_ULPLDO_VREF_MAX,        /**< Maximum reference voltage selector (sentinel). */
} WISE_SYS_ULPLDO_VREF_T;

/**
 * @enum WISE_SYS_ULPLDO_ENMODE_T
 * @brief ULPLDO enable mode selection.
 */
typedef enum {
    WISE_SYS_ULPLDO_ENMODE_DISABLE = 0, /**< Disable ULPLDO enable mode override. */
    WISE_SYS_ULPLDO_ENMODE_ENABLE,      /**< Enable ULPLDO enable mode override. */
    WISE_SYS_ULPLDO_ENMODE_MAX,         /**< Maximum enable mode selector (sentinel). */
} WISE_SYS_ULPLDO_ENMODE_T;

/**
 * @enum SHUTDOWN_WAKE_SRC_T
 * @brief Wake-up source bitmask for shutdown mode.
 */
typedef enum {
    SHUTDOWN_WAKE_SRC_WUTMR = 0x01, /**< Wake up from wake-up timer (WUTMR). */
    SHUTDOWN_WAKE_SRC_NFC   = 0x02, /**< Wake up from NFC field detect. */
    SHUTDOWN_WAKE_SRC_GPIO  = 0x04, /**< Wake up from external GPIO pin. */
} SHUTDOWN_WAKE_SRC_T;

/**
 * @enum ASARADC_VIN_SEL_T
 * @brief ASARADC analog input source selection.
 */
typedef enum {
    ASARADC_VIN_EXTERNAL = 0,  /**< External analog input (ANAGPIO). */
    ASARADC_VIN_VREF09   = 11, /**< Internal 0.9 V reference (process drift monitor). */
    ASARADC_VIN_BATTERY  = 12, /**< Battery voltage (VOUT). The driver temporarily uses the 1.6 V reference and a fixed
                                    internal divider level while reading this input, so the raw value is approximately
                                    proportional to the battery voltage. */
    ASARADC_VIN_TEMP     = 14, /**< Temperature sensor (bandgap-related). */
} ASARADC_VIN_SEL_T;

/**
 * @struct WISE_SYS_BOARD_PROPERTY_T
 * @brief RF and XTAL board-level configuration properties.
 */
typedef struct {
    uint8_t tcxo_output_en;                 /**< 0 = disable TCXO output, 1 = enable. */
    uint8_t pa_type;                        /**< 0 = 10 dB PA, 1 = 14 dB PA. */
    uint8_t matching_type;                  /**< 0 = 915 MHz, 1 = 868 MHz, 2 = 490 MHz. */
    uint8_t gain_ctrl_40m;                  /**< Gain control level (1–8). */
    uint8_t gain_ctrl_40m_s;                /**< Gain control level (1–8) for sleep mode. */
    uint8_t cap_xtal_i;                     /**< Internal XTAL capacitor setting (default = 64). */
    uint8_t cap_xtal_o;                     /**< External XTAL capacitor setting (default = 64). */
    uint8_t maincap_xtal_i;                 /**< 40M XTAL MAINCAP_I_EN (0/1). */
    uint8_t maincap_xtal_o;                 /**< 40M XTAL MAINCAP_O_EN (0/1). */
    uint8_t cap_lpxtal_i;                   /**< ext32k LPXTAL CAP_I_CTRL (0-63). All-zero CAP tuple = keep factory default. */
    uint8_t cap_lpxtal_o;                   /**< ext32k LPXTAL CAP_O_CTRL (0-63). */
    uint8_t maincap_lpxtal_i;               /**< ext32k LPXTAL MAINCAP_I_EN (0/1). */
    uint8_t maincap_lpxtal_o;               /**< ext32k LPXTAL MAINCAP_O_EN (0/1). */
    uint8_t gain_lpxtal;                    /**< ext32k LPXTAL GAIN_CTRL (0-63). 0 = keep whatever analog stack set. */
    uint8_t sram_retain;                    /**< SRAM retaintion mode, 0 = 32K, 1 = 64K */
    uint8_t ext32k_lp_workaround;           /**< 0 = disable, 1 = enable EXT32K low-power sleep-current workaround. */
    WISE_SYS_ULPLDO_VREF_T ulpldo_vref;     /**< ULPLDO reference selection. */
    WISE_SYS_ULPLDO_ENMODE_T ulpldo_enmode; /**< ULPLDO enable mode selection. */
} WISE_SYS_BOARD_PROPERTY_T;

/**
 * @struct SYS_SHUTDOWN_CFT_T
 * @brief Shutdown mode configuration parameters.
 */
typedef struct {
    SHUTDOWN_WAKE_SRC_T wake_src;    /**< Wake-up source bitmask (see @ref SHUTDOWN_WAKE_SRC_T). */
    uint32_t            shutdown_ms; /**< Timeout in milliseconds to exit shutdown if SHUTDOWN_WAKE_SRC_WUTMR is set. */
    uint8_t             wake_io_idx; /**< GPIO pin index to exit shutdown if SHUTDOWN_WAKE_SRC_GPIO is set. */
} SYS_SHUTDOWN_CFT_T;

/**
 * @struct WISE_LFOSC_SRC_T
 * @brief LFOSC clock source configuration.
 */
typedef struct {
    uint8_t clk_src; /**< Clock source selector (device-specific). */
    union {
        uint8_t          mode_select; /**< Raw mode selector byte. */
        LFOSC_32K_MODE_T mode_32k;    /**< 32K LFOSC mode options. */
        LFOSC_16K_MODE_T mode_16k;    /**< 16K LFOSC mode options. */
    } mode;            /**< Mode selection depends on @ref clk_src. */
    uint8_t calFinish; /**< Calibration status flag. */
} WISE_LFOSC_SRC_T;

/* ------------------------------------------------------------------------- */
/*                            System Core APIs                               */
/* ------------------------------------------------------------------------- */

/**
 * @brief Perform a full system reset.
 */
void wise_sys_reset(void);

/**
 * @brief Retrieve the device's unique ID.
 *
 * @param[out] uniqueID  Pointer to an 8-byte buffer that receives the ID.
 *
 * @retval >=0  Length of unique ID returned.
 * @retval <0   Error occurred.
 */
int32_t wise_sys_get_chip_unique(uint8_t uniqueID[8]);

/**
 * @brief Remap system memory to another address region.
 *
 * @param[in] remap_addr New base address for remapping.
 */
void wise_sys_remap(uint32_t remap_addr);

/**
 * @brief Lock system resources to prevent concurrent modification.
 */
void wise_sys_lock(void);

/**
 * @brief Configure SWD (debug) interface availability.
 *
 * @param[in] enable  true = enable SWD pins, false = disable.
 */
void wise_sys_swd_config(bool enable);

/**
 * @brief Reset the chip using hardware reset logic.
 */
void wise_sys_chip_reset();

/**
 * @brief Put CPU into power-down mode.
 */
void wise_sys_set_cpu_pd(void);

/**
 * @brief Enter MCU sleep mode.
 *
 * Returns after the chip wakes up and the system is back in activity mode.
 *
 * @retval WISE_SUCCESS Slept and woke up normally.
 * @retval WISE_FAIL    The PMU did not report the wakeup state in time
 *                      (wakeup timeout); the system continues anyway.
 */
int8_t wise_sys_enter_sleep_mode(void);

/**
 * @brief Enter MCU shutdown mode.
 *
 * Configures wake-up sources and puts the system into deep shutdown mode.
 *
 * @param[in] shutdownCfg Shutdown mode configuration parameters.
 */
void wise_sys_enter_shutdown_mode(SYS_SHUTDOWN_CFT_T shutdownCfg);

/**
 * @brief Get chip ID value from hardware.
 *
 * @return Chip ID (device-specific format).
 */
uint32_t wise_sys_get_chip_id(void);

/**
 * @brief System background processing routine.
 *
 * Called periodically from main loop.
 */
void wise_sys_proc();

/* ------------------------------------------------------------------------- */
/*                               DMA Mapping                                 */
/* ------------------------------------------------------------------------- */

/**
 * @brief Initialize DMA channels based on a function mapping table.
 *
 * @param[in] dma_func_map Pointer to an array of function IDs for each DMA channel.
 */
void wise_sys_init_dma_channel(const uint8_t *dma_func_map);

/**
 * @brief Export the current DMA channel configuration for debugging.
 */
void wise_sys_dma_channel_export(void);

/**
 * @brief Perform DMA-based memory copy.
 *
 * @param[out] dst        Destination pointer.
 * @param[in]  src        Source pointer.
 * @param[in]  byte_count Number of bytes to copy.
 *
 * @retval 0   Success.
 * @retval <0  Failure.
 */
int32_t wise_dma_memcpy_bytes(void *dst, const void *src, uint32_t byte_count);

/* ------------------------------------------------------------------------- */
/*                         Board RF Property Config                          */
/* ------------------------------------------------------------------------- */

/**
 * @brief Apply RF board-matching and oscillator properties.
 *
 * @param[in] property Pointer to a ::WISE_SYS_BOARD_PROPERTY_T structure.
 */
void wise_sys_set_board_property(const WISE_SYS_BOARD_PROPERTY_T *property);

/**
 * @brief Enable or disable TCXO configuration.
 *
 * @param[in] enable  true = enable TCXO, false = disable.
 */
void wise_sys_tcxo_config(bool enable);

/**
 * @brief Set PA (power amplifier) type.
 *
 * @param[in] pa_type 0 = 10 dB, 1 = 14 dB.
 */
void wise_sys_set_pa_type(uint8_t pa_type);

/**
 * @brief Get current PA type.
 *
 * @return PA type value.
 */
uint8_t wise_sys_get_pa_type(void);

/**
 * @brief Set RF matching network type.
 *
 * @param[in] mat_type 0 = 915, 1 = 868, 2 = 490 MHz.
 */
void wise_sys_set_board_match_type(uint8_t mat_type);

/**
 * @brief Get RF matching network type.
 *
 * @return Board RF matching type (0 = 915 MHz, 1 = 868 MHz, 2 = 490 MHz).
 */
uint8_t wise_sys_get_board_match_type(void);

/**
 * @brief Dynamically set the 40M XTAL capacitor configuration and apply it to the analog block.
 *
 * @param[in] cap_i     XO_40M_CAP_I_CTRL trim (0-127).
 * @param[in] cap_o     XO_40M_CAP_O_CTRL trim (0-127).
 * @param[in] maincap_i XO_40M_MAINCAP_I_EN (0/1).
 * @param[in] maincap_o XO_40M_MAINCAP_O_EN (0/1).
 */
void wise_sys_set_xtal_cap(uint8_t cap_i, uint8_t cap_o, uint8_t maincap_i, uint8_t maincap_o);

/**
 * @brief Get the current 40M XTAL capacitor configuration.
 *
 * Any of the output pointers may be NULL.
 *
 * @param[out] cap_i     Receives XO_40M_CAP_I_CTRL trim.
 * @param[out] cap_o     Receives XO_40M_CAP_O_CTRL trim.
 * @param[out] maincap_i Receives XO_40M_MAINCAP_I_EN.
 * @param[out] maincap_o Receives XO_40M_MAINCAP_O_EN.
 */
void wise_sys_get_xtal_cap(uint8_t *cap_i, uint8_t *cap_o, uint8_t *maincap_i, uint8_t *maincap_o);

/**
 * @brief Dynamically set the 40M XTAL gain control and apply it to the analog block.
 *
 * @param[in] gain XO_40M_GAIN_CTRL level (1-8).
 */
void wise_sys_set_40m_gain_ctrl(uint8_t gain);

/**
 * @brief Get the current 40M XTAL gain control level.
 *
 * @return XO_40M_GAIN_CTRL level.
 */
uint8_t wise_sys_get_40m_gain_ctrl(void);

/**
 * @brief Configure deglitch function of BOD
 *
 * @param[in] dg_en         enable/disable deglitch function (0:disable, 1:enable)
 * @param[in] dg_period     configure deglitch period to (N+2) clock counter, N: 0-7 
 */
void wise_sys_config_bod_deglitch(uint8_t dg_en, uint8_t dg_period);

/**
 * @brief Enable/disable BOD reset function
 *
 * @param[in] bod_lv        configure trigger level of BOD threshold
 * @param[in] bod_en        enable/disable BOD reset function (0:disable, 1:enable)
 */
void wise_sys_enable_bod(uint8_t bod_lv, uint8_t bod_en);

/* ------------------------------------------------------------------------- */
/*                     LFOSC (Low Frequency Oscillator)                      */
/* ------------------------------------------------------------------------- */

/**
 * @brief Configure LFOSC clock source.
 *
 * On ER8130A/ER8131A, an already selected and powered EXT32K is reused
 * without switching the source again. The software configuration and WUTMR
 * clock base are still updated.
 *
 * @param[in] clk_cfg Structure specifying LFOSC mode and source.
 *
 * @retval 0   Success.
 * @retval <0  Failure.
 */
int32_t wise_sys_lfosc_clk_src_config(WISE_LFOSC_SRC_T clk_cfg);

/**
 * @brief Get current LFOSC configuration.
 *
 * @param[out] clk_cfg Pointer to structure that receives current LFOSC config.
 */
void wise_sys_lfosc_clk_get_config(WISE_LFOSC_SRC_T *clk_cfg);

/**
 * @brief Perform LFOSC calibration procedure.
 *
 * On ER8130A/ER8131A, when EXT32K is configured and hardware readback confirms
 * it is selected and powered, mark calibration complete and return success
 * without repeating the procedure. Internal oscillator calibration is unchanged.
 *
 * @retval 0   Success.
 * @retval <0  Failure.
 */
int32_t wise_sys_lfosc_clk_calibration();

/* ------------------------------------------------------------------------- */
/*                              ASARADC APIs                                 */
/* ------------------------------------------------------------------------- */

/**
 * @brief Initialize ASARADC subsystem.
 *
 * @retval WISE_SUCCESS Initialization successful.
 * @retval WISE_FAIL    Initialization failed.
 */
WISE_STATUS wise_asaradc_init(void);

/**
 * @brief Configure ASARADC voltage reference.
 *
 * The selected reference is remembered and re-applied before every read by wise_asaradc_read_input() and
 * wise_asaradc_read_input_hires(), except for ::ASARADC_VIN_BATTERY, which always uses the 1.6 V reference
 * (the selected one is restored after the read). If this function has not been called, the 1.6 V
 * reference is used.
 *
 * @param[in] vref Reference setting, see ::WISE_ASARADC_VREF.
 *
 * @retval WISE_SUCCESS Configuration successful.
 * @retval WISE_FAIL    Configuration failed.
 */
WISE_STATUS wise_asaradc_config(WISE_ASARADC_VREF vref);

/**
 * @brief Read 12-bit ASARADC value from a selected input.
 *
 * Before the conversion the driver re-applies the reference selected by wise_asaradc_config() (1.6 V if it
 * was never called) with the internal divider disabled. For ::ASARADC_VIN_BATTERY it instead uses the 1.6 V
 * reference with a fixed divider level and discards the first conversions before returning a value; the
 * returned raw value is approximately proportional to the battery voltage. Afterwards the selected
 * reference is applied again with the divider disabled, also on failure.
 *
 * @param[in]  vin_sel  Analog input select, see ::ASARADC_VIN_SEL_T.
 * @param[out] rawValue Pointer to variable that receives the 12-bit result.
 *
 * @retval WISE_SUCCESS Read successful.
 * @retval WISE_FAIL    Read failed.
 */
WISE_STATUS wise_asaradc_read_input(ASARADC_VIN_SEL_T vin_sel, uint16_t *rawValue);

/**
 * @brief Read high-resolution (27-bit) ASARADC value.
 *
 * The reference and divider handling is the same as in wise_asaradc_read_input(), including the fixed
 * divider level and 1.6 V reference used for ::ASARADC_VIN_BATTERY.
 *
 * @param[in]  vin_sel  Analog input select.
 * @param[out] rawValue Pointer to variable that receives 27-bit data.
 *
 * @retval WISE_SUCCESS Read successful.
 * @retval WISE_FAIL    Read failed.
 */
WISE_STATUS wise_asaradc_read_input_hires(ASARADC_VIN_SEL_T vin_sel, uint32_t *rawValue);

/*
 * Battery voltage. Basic use needs three functions: wise_asaradc_init(), wise_asaradc_read_battery_mv() and, in
 * production, wise_asaradc_calibrate_battery(). See WISE_ASARADC_BATT_CAL_MODE_T for the quick start, the
 * comparison of the three methods and the recommendation.
 */

/**
 * @brief Read the averaged 12-bit raw value of the battery input.
 *
 * Reads ::ASARADC_VIN_BATTERY with the 1.6 V reference and the fixed divider level, averaged by the ADC hardware
 * over 2^N samples: one conversion after three discarded ones. N is ASARADC_BATT_DAF_SHIFT_N, set when the SDK is
 * built (default 8, i.e. 256 samples and about 1.2 ms in total; one conversion takes about 33 us + 1 us * 2^N). The
 * read also applies the timing of wise_asaradc_config(), so it does not depend on whether that was called. The
 * hardware averaging and timing settings are restored afterwards, so wise_asaradc_read_input() and
 * wise_asaradc_read_input_hires() behave as before. To get the value to store as WISE_ASARADC_BATT_CAL_T::cal_raw, use wise_asaradc_measure_battery_cal_raw(),
 * which repeats this read.
 *
 * @note Blocking: returns after all conversions have completed or one of them has timed out; the
 *       reference is then re-applied, which can take further conversions. Not
 *       thread-safe: the caller must serialize all ASARADC calls. @p rawValue is not written on failure.
 *
 * @param[out] rawValue Pointer to variable that receives the averaged 12-bit result.
 *
 * @retval WISE_SUCCESS Read successful.
 * @retval WISE_FAIL    @p rawValue is NULL or the conversion timed out.
 */
WISE_STATUS wise_asaradc_read_battery_raw(uint16_t *rawValue);

/**
 * @brief Measure the raw value to store as WISE_ASARADC_BATT_CAL_T::cal_raw.
 *
 * Calls wise_asaradc_read_battery_raw() 16 times, 10 ms apart, and returns the rounded average together
 * with the difference between the highest and the lowest read. Call it while the battery pin is held at
 * the voltage that is measured with the external meter. The application decides whether @p spread is small
 * enough to accept the result, then passes it to wise_asaradc_set_battery_cal() and stores it.
 * wise_asaradc_calibrate_battery() does these steps in one call. See ::WISE_ASARADC_BATT_CAL_MODE_T for the
 * supported voltage range and the expected accuracy.
 *
 * @note Blocking for about 160 ms plus the conversions, and not thread-safe, see
 *       wise_asaradc_read_battery_raw(). @p rawValue and @p spread are not written on failure.
 *
 * @param[out] rawValue Pointer to variable that receives the averaged 12-bit result.
 * @param[out] spread   Pointer to variable that receives highest minus lowest read; a large value means the
 *                      supply was not stable during the measurement. May be NULL when not needed.
 *
 * @retval WISE_SUCCESS Measurement successful.
 * @retval WISE_FAIL    @p rawValue is NULL or a conversion timed out.
 */
WISE_STATUS wise_asaradc_measure_battery_cal_raw(uint16_t *rawValue, uint16_t *spread);

/**
 * @brief Set the single-point calibration (advanced use).
 *
 * The calibration is kept in RAM only and is lost on reset. The application is responsible for storing it
 * in non-volatile memory and calling this function again after every boot; wise_asaradc_get_battery_cal_data() /
 * wise_asaradc_set_battery_cal_data() do this with one block. The single point and the two points are stored
 * independently: setting the single point does not clear the two points, and wise_asaradc_read_battery_mv() uses the
 * two points whenever they are set. Use wise_asaradc_clear_battery_cal() to return to the uncalibrated state.
 *
 * @param[in] cal Calibration point, see ::WISE_ASARADC_BATT_CAL_T.
 *
 * @retval WISE_SUCCESS Calibration accepted.
 * @retval WISE_FAIL    @p cal is NULL or one of its members is out of range; the previous calibration is kept.
 */
WISE_STATUS wise_asaradc_set_battery_cal(const WISE_ASARADC_BATT_CAL_T *cal);

/**
 * @brief Get the single-point calibration (advanced use).
 *
 * When a two-point calibration is in use, this is the point set last by wise_asaradc_set_battery_cal(), or the
 * higher point after wise_asaradc_calibrate_battery() or wise_asaradc_set_battery_cal_data().
 *
 * @param[out] cal Pointer to structure that receives the calibration point.
 *
 * @retval WISE_SUCCESS Calibration copied to @p cal.
 * @retval WISE_FAIL    @p cal is NULL or no single point is set (never set since reset, or cleared). This does not
 *                      mean that wise_asaradc_read_battery_mv() fails: it then uses the two points or the nominal
 *                      conversion.
 */
WISE_STATUS wise_asaradc_get_battery_cal(WISE_ASARADC_BATT_CAL_T *cal);

/**
 * @brief Clear the single-point and the two-point calibration.
 *
 * Afterwards wise_asaradc_get_battery_cal() and wise_asaradc_get_battery_cal_2pt() fail and
 * wise_asaradc_read_battery_mv() uses the nominal conversion (earlier SDK versions made it fail) until a new
 * calibration is set. Calling it when no calibration is set has no effect.
 *
 * @retval WISE_SUCCESS Calibration cleared.
 */
WISE_STATUS wise_asaradc_clear_battery_cal(void);

/**
 * @brief Read the battery voltage in millivolts, with the best conversion available.
 *
 * Reads the raw value as wise_asaradc_read_battery_raw() does and converts it with, in this order of priority:
 * the two-point calibration (::WISE_ASARADC_BATT_CAL2_T), the single-point calibration
 * (::WISE_ASARADC_BATT_CAL_T, mV = raw * cal_mv / cal_raw), or the nominal conversion of
 * wise_asaradc_read_battery_mv_uncal() when no calibration is set. wise_asaradc_get_battery_cal_mode() tells which
 * one is used, wise_asaradc_get_battery_accuracy_mv() its measured error. Integer arithmetic, rounded; the result
 * is limited to 0..65535.
 *
 * @note Behaviour change: earlier SDK versions failed when no calibration was set. This function now returns the
 *       nominal conversion instead; check wise_asaradc_get_battery_cal_mode() for ::ASARADC_BATT_CAL_NONE if the
 *       application needs to know that the board is not calibrated.
 * @note Blocking and not thread-safe, see wise_asaradc_read_battery_raw(). @p mv is not written on failure.
 *
 * @param[out] mv Pointer to variable that receives the battery voltage in mV.
 *
 * @retval WISE_SUCCESS Read successful.
 * @retval WISE_FAIL    @p mv is NULL or the conversion timed out.
 */
WISE_STATUS wise_asaradc_read_battery_mv(uint16_t *mv);

/**
 * @brief Read the battery voltage in millivolts with the nominal conversion, ignoring any calibration.
 *
 * mV = raw * 1600 * 33 / (4096 * 15), rounded, integer arithmetic only: the 1.6 V reference and the divider ratio
 * 15/33 of the fixed divider level used for the battery input (the factor 33 was fitted to measurements). Needs no
 * calibration. Useful to compare with the calibrated result; see ::WISE_ASARADC_BATT_CAL_MODE_T for its error.
 *
 * @note Blocking and not thread-safe, see wise_asaradc_read_battery_raw(). @p mv is not written on failure.
 *
 * @param[out] mv Pointer to variable that receives the battery voltage in mV.
 *
 * @retval WISE_SUCCESS Read successful.
 * @retval WISE_FAIL    @p mv is NULL or the conversion timed out.
 */
WISE_STATUS wise_asaradc_read_battery_mv_uncal(uint16_t *mv);

/**
 * @brief Calibrate the battery measurement at a known voltage, in one call.
 *
 * Call it while the battery pin is held at @p actual_mv, measured with an external meter. The function measures
 * the raw value as wise_asaradc_measure_battery_cal_raw() does and rejects the measurement when the reads were not
 * stable, when the raw value is close to the ADC full scale, or when it is more than 10 % away from the nominal
 * value for @p actual_mv (wrong meter value or wrong supply). Recommended calibration voltages: about 2.25 V or
 * about 3.0 V for a single point; about 2.0 V and about 3.0 V for two points. Other choices are accepted but give a
 * larger error, see ::WISE_ASARADC_BATT_CAL_MODE_T. An accepted measurement updates the calibration:
 * - no calibration: it becomes the single-point calibration;
 * - single point, new voltage less than ::ASARADC_BATT_CAL_2PT_GAP_MIN_MV away: it replaces the single point
 *   (a new calibration at about the same voltage);
 * - single point, new voltage at least ::ASARADC_BATT_CAL_2PT_GAP_MIN_MV away: the two points form the two-point
 *   calibration, sorted by voltage; the single point is set to the higher one;
 * - two points: the new point replaces the one with the closer voltage (on a tie the higher one), and the single
 *   point is set to the higher point. If the two points are then less than ::ASARADC_BATT_CAL_2PT_GAP_MIN_MV
 *   apart, the call fails and the calibration is not changed.
 * Call wise_asaradc_get_battery_cal_mode() afterwards to see which calibration is in use, and
 * wise_asaradc_get_battery_cal_data() to get the block to store. Use wise_asaradc_clear_battery_cal() to start
 * again from no calibration.
 *
 * @note Blocking for about 180 ms, and not thread-safe, see wise_asaradc_measure_battery_cal_raw(). The
 *       calibration is kept in RAM only; storing it is up to the application.
 *
 * @param[in] actual_mv Battery voltage in mV, ::ASARADC_BATT_CAL_MV_MIN..::ASARADC_BATT_MV_MAX.
 *
 * @retval WISE_SUCCESS Calibration updated.
 * @retval WISE_FAIL    @p actual_mv is out of range, a conversion timed out, the measurement was rejected, or the
 *                      resulting two points are not valid. The calibration is not changed.
 */
WISE_STATUS wise_asaradc_calibrate_battery(uint16_t actual_mv);

/**
 * @brief Get the calibration in use as one block to store in non-volatile memory.
 *
 * @param[out] data Pointer to the block, see ::WISE_ASARADC_BATT_CAL_DATA_T. For a two-point calibration it holds
 *                  the two points; the single point is restored as the higher one.
 *
 * @retval WISE_SUCCESS Block written to @p data.
 * @retval WISE_FAIL    @p data is NULL or no calibration is set; @p data is not written.
 */
WISE_STATUS wise_asaradc_get_battery_cal_data(WISE_ASARADC_BATT_CAL_DATA_T *data);

/**
 * @brief Load a calibration block stored by the application, typically once after boot.
 *
 * Replaces the single-point and the two-point calibration with the content of the block.
 *
 * @param[in] data Block from wise_asaradc_get_battery_cal_data().
 *
 * @retval WISE_SUCCESS Calibration loaded.
 * @retval WISE_FAIL    @p data is NULL, or the magic, version, CRC or a calibration value is not valid (for example
 *                      erased flash). All calibration is cleared, so wise_asaradc_read_battery_mv() uses the nominal
 *                      conversion.
 */
WISE_STATUS wise_asaradc_set_battery_cal_data(const WISE_ASARADC_BATT_CAL_DATA_T *data);

/**
 * @brief Get the calibration method used by wise_asaradc_read_battery_mv().
 *
 * @return ::ASARADC_BATT_CAL_2PT when a two-point calibration is set, else ::ASARADC_BATT_CAL_1PT when a
 *         single-point calibration is set, else ::ASARADC_BATT_CAL_NONE.
 */
WISE_ASARADC_BATT_CAL_MODE_T wise_asaradc_get_battery_cal_mode(void);

/**
 * @brief Get the measured maximum error of the method used by wise_asaradc_read_battery_mv().
 *
 * Returns ::ASARADC_BATT_ACCURACY_UNCAL_MV (40), ::ASARADC_BATT_ACCURACY_1PT_MV (15) or
 * ::ASARADC_BATT_ACCURACY_2PT_MV (6) according to wise_asaradc_get_battery_cal_mode().
 *
 * @note The values assume the recommended calibration voltages: 15 mV applies to a single point at about 2.25 V or
 *       about 3.0 V, 6 mV to two points at about 2.0 V and about 3.0 V. Other calibration voltages are accepted,
 *       but were measured up to 24 mV for a single point below 1.9 V (set with wise_asaradc_set_battery_cal()) and
 *       12 to 14 mV for badly chosen two points. This function does not check where the calibration was taken.
 * @note These are values measured on 2 boards at room temperature. They do not include the noise of one read
 *       (about 0.6 mV 1 sigma), temperature, the production distribution, or the error of the voltage source used
 *       for calibration. Keep a further margin when setting a low-battery threshold. Example: to notify for sure
 *       below 2.0 V, notify when wise_asaradc_read_battery_mv() is below 2000 + wise_asaradc_get_battery_accuracy_mv()
 *       plus your own margin.
 *
 * @return Maximum error in mV.
 */
uint16_t wise_asaradc_get_battery_accuracy_mv(void);

/**
 * @brief Set the two-point calibration (advanced use).
 *
 * Kept in RAM only, like wise_asaradc_set_battery_cal(). Setting the two points does not clear the single point;
 * wise_asaradc_read_battery_mv() uses the two points while they are set.
 *
 * @param[in] cal Calibration points, see ::WISE_ASARADC_BATT_CAL2_T for the requirements.
 *
 * @retval WISE_SUCCESS Calibration accepted.
 * @retval WISE_FAIL    @p cal is NULL or does not meet the requirements; the previous calibration is kept.
 */
WISE_STATUS wise_asaradc_set_battery_cal_2pt(const WISE_ASARADC_BATT_CAL2_T *cal);

/**
 * @brief Get the two-point calibration (advanced use).
 *
 * @param[out] cal Pointer to structure that receives the calibration points.
 *
 * @retval WISE_SUCCESS Calibration copied to @p cal.
 * @retval WISE_FAIL    @p cal is NULL or no two-point calibration is set.
 */
WISE_STATUS wise_asaradc_get_battery_cal_2pt(WISE_ASARADC_BATT_CAL2_T *cal);

/* ------------------------------------------------------------------------- */
/*                           Warm Reset Info                                 */
/* ------------------------------------------------------------------------- */

/**
 * @brief Get warm reset information.
 *
 * @return Warm reset info register value.
 */
uint32_t wise_sys_get_warm_reset_info(void);

/**
 * @brief Clear warm reset information flags.
 */
void wise_sys_clear_warm_reset_info(void);

/* ------------------------------------------------------------------------- */
/*                           system cache                                    */
/* ------------------------------------------------------------------------- */

/**
 * @brief Configure and enable the XIP flash cache.
 *
 * Selects how many ways are active (see ::CACHE_SIZE_CFG_T), enables the
 * hit/miss counters, and leaves the cache enabled on success.
 *
 * @note The cache contents are invalidated as part of this call, so the first
 *       accesses afterwards run cold.
 * @note Intended for the system initialisation phase. It is called once from
 *       wise_core_init(); calling it at run time discards a warm cache.
 *
 * @param[in] cache_size Cache size to apply.
 *
 * @retval WISE_SUCCESS Configuration applied.
 * @retval WISE_FAIL    Invalid size, or the invalidate handshake timed out.
 *                      The cache is left enabled either way.
 */
WISE_STATUS wise_sys_cache_config(CACHE_SIZE_CFG_T cache_size);

/**
 * @brief Discard the entire cache contents.
 *
 * The enable state in force before the call is restored afterwards.
 *
 * @retval WISE_SUCCESS Cache invalidated.
 * @retval WISE_FAIL    The invalidate handshake timed out.
 */
WISE_STATUS wise_sys_cache_invalidate(void);

/** @} */ /* end of WISE_SYS group */


#endif /* __WISE_SYS_API_H */
