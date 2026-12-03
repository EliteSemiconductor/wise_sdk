/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file main.c
 * @brief Simple SPI master example using WISE Core APIs only (zero middleware).
 */

#define SPI_CLK_PIN         5       /**< EVK pin for SPI0 CLK. */
#define SPI_CS_PIN          6       /**< EVK pin for SPI0 CS. */
#define SPI_MOSI_PIN        7       /**< EVK pin for SPI0 MOSI. */
#define SPI_MISO_PIN        8       /**< EVK pin for SPI0 MISO. */
#define SPI_CH              0       /**< SPI channel index (SPI0). */

#include "wise_core.h"
#include "wise_tick_api.h"
#include "wise_gpio_api.h"
#include "wise_spi_api.h"

int main(void)
{
    WISE_SPI_CONF_T spiCfg = {
        .clock_mode     = CLOCK_MODE0,
        .bit_order      = SPI_MSB_FIRST,
        .io_mode        = WISE_SPI_IO_SINGLE,
        .data_bit_width = 8,
        .data_merge     = WISE_SPI_ENABLE,
        .clock_sel      = E_SPI_CLOCK_SEL_1M,
        .block_mode     = E_SPI_BLOCK_MODE,
        .dma_enable     = WISE_SPI_DISABLE,
    };

    /* 1. Initialize WISE core hardware and platform */
    if (wise_core_init() != WISE_SUCCESS) {
        while (1)
            ;
    }

    /* 2. Initialize Core Tick timer */
    wise_tick_init();

    /* 3. Initialize GPIO and configure SPI0 pin functions */
    wise_gpio_init();
    wise_gpio_func_cfg(SPI_CLK_PIN, MODE_PIO_FUNC_SPI0_CLK);
    wise_gpio_func_cfg(SPI_CS_PIN, MODE_PIO_FUNC_SPI0_CS);
    wise_gpio_func_cfg(SPI_MOSI_PIN, MODE_PIO_FUNC_SPI0_MOSI);
    wise_gpio_func_cfg(SPI_MISO_PIN, MODE_PIO_FUNC_SPI0_MISO);

    /* 4. Initialize SPI peripheral driver */
    wise_spi_init();

    /* 5. Open SPI0 in Master mode */
    wise_spi_master_open(SPI_CH, &spiCfg);

    uint8_t tx_byte = 0xA5;
    uint8_t rx_byte = 0x00;

    while (1) {
        /* Single byte write and read */
        wise_spi_write_byte(SPI_CH, tx_byte);
        wise_spi_read_byte(SPI_CH, &rx_byte);
        (void)rx_byte;

        wise_tick_delay_ms(1000);
    }

    wise_spi_close(SPI_CH);
    return 0;
}
