/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * The platform interface for code outside the platform, and only that: the services the
 * shared drivers in wise_core_v3/peripherals use, and the platform values the public api
 * headers expose. Every platform implements it; the names are the ones of the 9006
 * platform. SystemCoreClock (CMSIS, system.h) is used as well and is not repeated here.
 */

#ifndef __SOC_PLATFORM_INTF_H
#define __SOC_PLATFORM_INTF_H

#include "esmt_chip_specific.h"
#include "types.h"
#include <stdbool.h>
#include <stdint.h>

/** Low-frequency clock source; the value of WISE_LFOSC_SRC_T.clk_src in wise_sys_api.h. */
typedef enum {
    SYS_LFOSC_CLK_DISABLE          = 0, /**< Low-frequency clock off. */
    SYS_LFOSC_CLK_SRC_INTERNAL_32K = 1, /**< Internal 32 kHz oscillator. */
    SYS_LFOSC_CLK_SRC_INTERNAL_16K = 2, /**< Internal 16 kHz oscillator. */
    SYS_LFOSC_CLK_SRC_EXTERNAL_32K = 3, /**< External 32.768 kHz crystal. */
} INTERNAL_SCLK_SEL_T;

/** SoC power mode; wise_nfc_set_wakeup_config() in wise_nfc_api.h takes PWR_MODE_SLEEP or PWR_MODE_SHUTDOWN. */
enum es_pwr_mode {
    PWR_MODE_ACTIVITY = 0, /**< Active. */
    PWR_MODE_SLEEP,        /**< Sleep. */
    PWR_MODE_DEEP_SLEEP,   /**< Deep sleep. */
    PWR_MODE_SHUTDOWN,     /**< Shutdown. */
};

/* Module clocks; module_idx is a *_MODULE mask of esmt_chip_specific.h. */
int32_t hal_drv_pmu_module_clk_enable(uint32_t module_idx);
bool hal_drv_pmu_module_clk_is_enabled(uint32_t module_idx);

/* eFuse: allow writing the eFuse data. */
void hal_drv_radio_enable_efuse_write_data(uint8_t enable);

/* DMA for the SHA, SPI and I2C drivers. */
enum m2m_data_size {
    DATA_SIZE_8BITS = 0,
    DATA_SIZE_16BITS,
    DATA_SIZE_32BITS,
    /* Sentinel for hal_drv_dma_extsrc_update(): keep the per-channel default
     * width from the static dma_extsrc_info table (used by I2C/UART/generic
     * callers). SPI passes an explicit width derived from its data-merge. */
    DMA_DATA_SIZE_KEEP = 0xFF,
};

typedef struct {
    const void *input;
    void *output;
    uint32_t input_length;
    uint32_t output_length;
} HAL_DMA_DATA_CFG_T;

#ifdef CHIP_DMA_SUPPORT_PERIPHERAL
HAL_STATUS hal_drv_sha_dma_update(const HAL_DMA_DATA_CFG_T *cfg);
HAL_STATUS hal_drv_spi_dma_init(void);
/* True when a DMA channel is routed to the TX side of this SPI channel. */
bool hal_drv_spi_dma_has_tx_channel(uint8_t spi_index);
HAL_STATUS hal_drv_spi_dma_update(uint8_t spi_index, void *tx_fifo_ptr, uint32_t tx_count, void *rx_fifo_ptr, uint32_t rx_count, uint8_t data_size);
HAL_STATUS hal_drv_spi_dma_trigger(uint8_t spi_index, void *tx_fifo_ptr, uint32_t tx_count, void *rx_fifo_ptr, uint32_t rx_count);
HAL_STATUS hal_drv_i2c_dma_init(void);
HAL_STATUS hal_drv_i2c_dma_update(uint8_t i2c_index, void *tx_fifo_ptr, uint32_t tx_count, void *rx_fifo_ptr, uint32_t rx_count);
HAL_STATUS hal_drv_i2c_dma_trigger(uint8_t i2c_index, void *tx_fifo_ptr, uint32_t tx_count, void *rx_fifo_ptr, uint32_t rx_count);
#else
static inline HAL_STATUS hal_drv_sha_dma_update(const HAL_DMA_DATA_CFG_T *cfg)
{
    (void)cfg;
    return HAL_ERR;
}

static inline HAL_STATUS hal_drv_spi_dma_init(void)
{
    return HAL_ERR;
}

static inline bool hal_drv_spi_dma_has_tx_channel(uint8_t spi_index)
{
    (void)spi_index;
    return false;
}

static inline HAL_STATUS hal_drv_spi_dma_update(uint8_t spi_index, void *tx_fifo_ptr, uint32_t tx_count, void *rx_fifo_ptr, uint32_t rx_count,
                                                uint8_t data_size)
{
    (void)spi_index;
    (void)tx_fifo_ptr;
    (void)tx_count;
    (void)rx_fifo_ptr;
    (void)rx_count;
    (void)data_size;
    return HAL_ERR;
}

static inline HAL_STATUS hal_drv_spi_dma_trigger(uint8_t spi_index, void *tx_fifo_ptr, uint32_t tx_count, void *rx_fifo_ptr, uint32_t rx_count)
{
    (void)spi_index;
    (void)tx_fifo_ptr;
    (void)tx_count;
    (void)rx_fifo_ptr;
    (void)rx_count;
    return HAL_ERR;
}

static inline HAL_STATUS hal_drv_i2c_dma_init(void)
{
    return HAL_ERR;
}

static inline HAL_STATUS hal_drv_i2c_dma_update(uint8_t i2c_index, void *tx_fifo_ptr, uint32_t tx_count, void *rx_fifo_ptr, uint32_t rx_count)
{
    (void)i2c_index;
    (void)tx_fifo_ptr;
    (void)tx_count;
    (void)rx_fifo_ptr;
    return HAL_ERR;
}

static inline HAL_STATUS hal_drv_i2c_dma_trigger(uint8_t i2c_index, void *tx_fifo_ptr, uint32_t tx_count, void *rx_fifo_ptr, uint32_t rx_count)
{
    (void)i2c_index;
    (void)tx_fifo_ptr;
    (void)tx_count;
    (void)rx_fifo_ptr;
    return HAL_ERR;
}
#endif

#endif /* __SOC_PLATFORM_INTF_H */
