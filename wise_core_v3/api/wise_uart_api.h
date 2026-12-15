/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file wise_uart_api.h
 * @brief UART (Universal Asynchronous Receiver-Transmitter) driver APIs.
 *
 * @ingroup WISE_UART
 *
 * This header provides the interfaces for configuring and using UART
 * peripherals, including baud rate, data format, flow control, FIFO
 * buffers, and interrupt-based RX handling.
 */

#ifndef __WISE_UART_API_H
#define __WISE_UART_API_H

#include "wise_core.h"
//#include "soc_core.h"
#include "esmt_chip_specific.h"
#include "types.h"

/**
 * @defgroup WISE_UART WISE UART APIs
 * @ingroup WISE_CORE_API
 * @brief UART configuration, data transfer and interrupt handling.
 * @{
 */

/**
 * @name UART operation flags
 * @brief Flags used in wise_uart_enable().
 * @{
 */
#define WISE_UART_FLAG_NONE             0
#define WISE_UART_FLAG_RX               0x01
#define WISE_UART_FLAG_TX               0x02
#define WISE_UART_FLAG_BI_DIR           (WISE_UART_FLAG_RX | WISE_UART_FLAG_TX)
/** @} */

/**
 * @name UART Line Status Bits
 * @brief Bits returned by wise_uart_get_line_status() and wise_uart_get_last_error().
 * @{
 */
#define WISE_UART_LSR_DR (1 << 0)     /**< Data ready. */
#define WISE_UART_LSR_OE (1 << 1)     /**< Overrun error. */
#define WISE_UART_LSR_PE (1 << 2)     /**< Parity error. */
#define WISE_UART_LSR_FE (1 << 3)     /**< Framing error. */
#define WISE_UART_LSR_LBREAK (1 << 4) /**< Line break. */
#define WISE_UART_LSR_THRE (1 << 5)   /**< THR empty. */
#define WISE_UART_LSR_TEMT (1 << 6)   /**< Transmitter empty. */
#define WISE_UART_LSR_ERRF (1 << 7)   /**< Error in RX FIFO. */
/** @} */

/**
 * @name UART FIFO Trigger Levels
 * @brief Values for wise_uart_set_fifo_trigger().
 * @{
 */
#define WISE_UART_FIFO_TRIG_1 0  /**< 1 byte. */
#define WISE_UART_FIFO_TRIG_4 1  /**< 1/4 FIFO depth. */
#define WISE_UART_FIFO_TRIG_8 2  /**< 1/2 FIFO depth. */
#define WISE_UART_FIFO_TRIG_14 3 /**< FIFO depth - 2. */
/** @} */

/**
 * @typedef UART_RX_HANDLER
 * @brief RX callback function type.
 *
 * @param uartIntf UART interface index.
 * @param rxByte   Received byte.
 */
typedef void (*UART_RX_HANDLER)(uint8_t uartIntf, uint8_t rxByte);

/**
 * @name UART data bits options
 * @{
 */
enum {
    E_UART_DATA_5_BIT = 0, /**< 5 data bits. */
    E_UART_DATA_6_BIT,     /**< 6 data bits. */
    E_UART_DATA_7_BIT,     /**< 7 data bits. */
    E_UART_DATA_8_BIT,     /**< 8 data bits. */
};
/** @} */

/**
 * @name UART parity options
 * @{
 */
enum {
    E_UART_PARITY_NONE = 0, /**< No parity. */
    E_UART_PARITY_ODD,      /**< Odd parity. */
    E_UART_PARITY_EVEN,     /**< Even parity. */
};
/** @} */


/**
 * @name UART stop bit options
 * @{
 */
enum {
    E_UART_STOP_1_BIT = 0, /**< 1 stop bit. */
    E_UART_STOP_2_BIT,     /**< 2 stop bits. */
};
/** @} */

/**
 * @name UART flow control options
 * @{
 */
enum {
    E_UART_FLOW_NONE = 0, /**< No flow control. */
    E_UART_FLOW_CTS_RTS,  /**< CTS/RTS flow control. */
};
/** @} */

/**
 * @struct WISE_UART_CFG_T
 * @brief UART configuration parameters.
 */
typedef struct {
    uint32_t baudrate; /**< Baud rate for UART communication. */
    uint8_t  data;     /**< Data bits setting, see E_UART_DATA_* definitions. */
    uint8_t  parity;   /**< Parity setting, see E_UART_PARITY_* definitions. */
    uint8_t  stop;     /**< Stop bits setting, see E_UART_STOP_* definitions. */
#if (defined CHIP_HAS_DMA) && (defined CHIP_DMA_SUPPORT_PERIPHERAL)
    uint8_t  dmaEnable;/**< DMA enable setting (0 = disable, 1 = enable). */
#endif
} WISE_UART_CFG_T;

/* ==== API functions ====================================================== */

/**
 * @brief Initialize UART subsystem.
 *
 * Sets up UART hardware and internal resources. Must be called before
 * using other UART APIs.
 */
void wise_uart_init(void);

/**
 * @brief Configure a UART interface.
 *
 * Applies baud rate, data bits, parity, stop bits and optional DMA settings.
 *
 * @param[in] uartIntf UART interface index.
 * @param[in] cfg      Pointer to a ::WISE_UART_CFG_T structure.
 */
void wise_uart_config(uint8_t uartIntf, WISE_UART_CFG_T *cfg);

/**
 * @brief Set FIFO buffers for a UART interface.
 *
 * Associates RX and TX FIFO buffers with the UART interface to enable
 * buffered (FIFO) mode operation.
 *
 * @param[in] uartIntf UART interface index.
 * @param[in] rxBuffer Pointer to RX FIFO buffer descriptor.
 * @param[in] txBuffer Pointer to TX FIFO buffer descriptor.
 */
void wise_uart_set_buffer(uint8_t uartIntf, WISE_BUFFER_T *rxBuffer, WISE_BUFFER_T *txBuffer);

/**
 * @brief Enable or disable UART directions.
 *
 * Controls whether RX, TX or both are enabled on the specified interface.
 *
 * @param[in] uartIntf UART interface index.
 * @param[in] opMode   Operation flags, see WISE_UART_FLAG_* macros.
 */
void wise_uart_enable(uint8_t uartIntf, uint8_t opMode);

/**
 * @brief Write data to UART.
 *
 * Sends up to @p reqLen bytes from @p buf. When a TX FIFO is set with
 * wise_uart_set_buffer(), the bytes are queued and sent from the TX interrupt;
 * otherwise the call busy-waits until every byte is handed to the UART.
 *
 * @param[in] uartIntf UART interface index.
 * @param[in] buf      Pointer to data buffer.
 * @param[in] reqLen   Number of bytes to send.
 *
 * @retval ::WISE_SUCCESS Data sent, queued in the TX FIFO, or DMA transfer started.
 * @retval ::WISE_FAIL    TX FIFO full (the bytes that did not fit are dropped), or with DMA:
 *                        @p buf is outside the DMA pool or the DMA setup failed.
 */
int32_t wise_uart_write(uint8_t uartIntf, uint8_t *buf, int reqLen);

/**
 * @brief Write a single byte to UART.
 *
 * @param[in] uartIntf UART interface index.
 * @param[in] dataByte Byte to transmit.
 *
 * @retval ::WISE_SUCCESS Byte written to the transmitter.
 * @retval ::WISE_FAIL    TX is not enabled on @p uartIntf.
 */
int32_t wise_uart_write_char(uint8_t uartIntf, uint8_t dataByte);

/**
 * @brief Read data from UART.
 *
 * Not implemented yet: always returns ::WISE_FAIL without reading.
 * Use wise_uart_read_char() instead.
 *
 * @param[in]  uartIntf UART interface index.
 * @param[out] buf      Pointer to receive buffer.
 * @param[in]  reqLen   Maximum number of bytes to read.
 *
 * @retval ::WISE_FAIL Always.
 */
int32_t wise_uart_read(uint8_t uartIntf, uint8_t *buf, int reqLen);

/**
 * @brief Read a single byte from UART.
 *
 * Non-blocking. Reads from the RX FIFO when one is set with
 * wise_uart_set_buffer(), otherwise polls the UART receive register once.
 *
 * @param[in]  uartIntf UART interface index.
 * @param[out] outputC  Pointer to variable that receives the byte.
 *
 * @retval ::WISE_SUCCESS A byte was stored in @p outputC.
 * @retval ::WISE_FAIL    No data available; @p outputC is unchanged.
 */
int32_t wise_uart_read_char(uint8_t uartIntf, uint8_t *outputC);

/**
 * @brief Check length of data available in UART RX buffer.
 *
 * @param[in] uartIntf UART interface index.
 *
 * @return Number of bytes in the RX FIFO. Always 0 when no RX FIFO is set
 *         with wise_uart_set_buffer(); use wise_uart_read_char() to poll then.
 */
int32_t wise_uart_check_data_len(uint8_t uartIntf);

/**
 * @brief Set RX interrupt handler callback.
 *
 * The callback is invoked when RX data is available.
 *
 * @param[in] uartIntf    UART interface index.
 * @param[in] rxCallback  Callback function.
 */
void wise_uart_set_rx_int_handler(uint8_t uartIntf, UART_RX_HANDLER rxCallback);

/**
 * @brief Enable UART interrupt.
 *
 * @param[in] uartIntf UART interface index.
 */
void wise_uart_enable_interrupt(int uartIntf);

/**
 * @brief Disable UART interrupt.
 *
 * @param[in] uartIntf UART interface index.
 */
void wise_uart_disable_interrupt(int uartIntf);

/**
 * @brief Set UART flow control (CTS/RTS).
 *
 * Enables or disables hardware auto flow control via the MCR register.
 * When enabled, the UART controller automatically manages RTS/CTS handshaking.
 * PIO pin configuration for RTS/CTS must be done separately via wise_gpio_func_cfg().
 *
 * @param[in] uartIntf    UART interface index.
 * @param[in] flowControl Flow control mode, see E_UART_FLOW_* definitions.
 */
void wise_uart_set_flow_control(uint8_t uartIntf, uint8_t flowControl);

/**
 * @brief Read UART Line Status Register.
 *
 * Returns the current LSR value which indicates data ready, TX status,
 * and error conditions (overrun, parity, framing, break, RXFIFO error).
 * Reading LSR clears the error bits in hardware; the driver still keeps them
 * for wise_uart_get_last_error().
 *
 * @param[in] uartIntf UART interface index.
 *
 * @return LSR register value. Use WISE_UART_LSR_* masks to decode:
 *         - WISE_UART_LSR_DR:     Data ready
 *         - WISE_UART_LSR_OE:     Overrun error
 *         - WISE_UART_LSR_PE:     Parity error
 *         - WISE_UART_LSR_FE:     Framing error
 *         - WISE_UART_LSR_LBREAK: Line break
 *         - WISE_UART_LSR_THRE:   THR empty
 *         - WISE_UART_LSR_TEMT:   Transmitter empty
 *         - WISE_UART_LSR_ERRF:   Error in RXFIFO
 */
uint8_t wise_uart_get_line_status(uint8_t uartIntf);

/**
 * @brief Get the receive errors seen since the last call.
 *
 * The driver collects the LSR error flags (overrun, parity, framing, break)
 * from every LSR read: the line status interrupt, each received byte and
 * wise_uart_get_line_status(). This returns them and clears the collection,
 * so polling it counts errors without losing any to a later LSR read.
 *
 * @param[in] uartIntf UART interface index.
 *
 * @return WISE_UART_LSR_OE / _PE / _FE / _LBREAK flags seen since the last call,
 *         or 0 if none.
 */
uint8_t wise_uart_get_last_error(uint8_t uartIntf);

/**
 * @brief Set UART hardware FIFO trigger levels.
 *
 * Configures when the UART controller asserts RX data available interrupt
 * or DMA request based on FIFO fill level. Higher trigger levels reduce
 * interrupt frequency but increase latency.
 *
 * @param[in] uartIntf  UART interface index.
 * @param[in] rxTrigger RX FIFO trigger level (WISE_UART_FIFO_TRIG_*).
 * @param[in] txTrigger TX FIFO trigger level (WISE_UART_FIFO_TRIG_*).
 */
void wise_uart_set_fifo_trigger(uint8_t uartIntf, uint8_t rxTrigger, uint8_t txTrigger);

/**
 * @brief Send a line break signal.
 *
 * When enabled, forces the UART TX output LOW (break condition).
 * The break must be manually cleared by calling with enable=0.
 *
 * @param[in] uartIntf UART interface index.
 * @param[in] enable   1 to assert break, 0 to de-assert.
 */
void wise_uart_set_break(uint8_t uartIntf, uint8_t enable);

/**
 * @brief Reset UART FIFO.
 *
 * @param[in] uartIntf UART interface index.
 * @param[in] type     Reset type (implementation-specific).
 */
void wise_uart_reset_fifo(uint8_t uartIntf, uint8_t type);

/**
 * @brief Wait until the transmitter is idle, if that is quick.
 *
 * Returns at once with ::WISE_FAIL while bytes are still queued in the TX FIFO
 * or a DMA transfer is running (those drain from interrupt context); otherwise
 * waits for the UART shift register to empty, at most about two character
 * times. Call it before entering a low-power mode so the last bytes written
 * are not cut off.
 *
 * @param[in] uartIntf UART interface index.
 *
 * @retval ::WISE_SUCCESS Transmitter idle, or TX is not enabled on @p uartIntf.
 * @retval ::WISE_FAIL    Bytes still pending, or @p uartIntf is out of range; retry later.
 */
int32_t wise_uart_flush_tx(uint8_t uartIntf);

/**
 * @brief UART processing routine.
 *
 * Intended to be called periodically or from a main loop to handle
 * UART-related background tasks.
 */
void wise_uart_proc(void);


/** @} */ /* end of WISE_UART group */

#endif /* __WISE_UART_API_H */
