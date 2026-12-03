/**
 * @file wise_radio_802154_api.h
 * @brief IEEE 802.15.4 radio PHY/MAC control APIs.
 *
 * @ingroup WISE_CORE_API
 *
 * This header provides the interface for the IEEE 802.15.4 mode of the radio
 * on ESMT ER81xx SoC family devices: interface init, PAN ID and address
 * filtering, and waiting for an acknowledgement after transmission.
 */

#ifndef __WISE_RADIO_802154_API_H 
#define __WISE_RADIO_802154_API_H

#include "types.h"
#include "wise_core.h"
#include "wise_radio_api.h"

/**
 * @defgroup WISE_RADIO_802154_APIs WISE Radio IEEE 802.15.4 APIs
 * @ingroup WISE_CORE_API
 * @brief IEEE 802.15.4 radio control (Core API)
 *
 * This module provides APIs to initialize the radio interface in IEEE 802.15.4
 * mode, set the PAN ID and short / long addresses used to filter received
 * frames, and make the MAC wait for an ACK after transmission.
 * @{
 */

/**
 * @def WISE_802154_MAX_ADDRESSES
 * @brief Maximum number of addresses supported for IEEE 802.15.4 filtering.
 *
 * This macro defines the maximum number of addresses that can be specified
 * for destination filtering in IEEE 802.15.4 communication.
 */
#define WISE_802154_MAX_ADDRESSES               (3U)

/**
 * @struct WISE_RADIO_IEEE802154_AddrConfig_t
 * @brief Structure for IEEE 802.15.4 address configuration.
 *
 * This structure contains configuration for destination filtering in IEEE
 * 802.15.4 communication. It includes PAN IDs, short addresses, and long
 * addresses for filtering.
 */
typedef struct {
    /**
     * @brief PAN IDs for destination filtering.
     *
     * PAN IDs for destination filtering. All must be specified.
     * To disable a PAN ID, set it to the broadcast value, 0xFFFF.
     */
    uint16_t pan_id[WISE_802154_MAX_ADDRESSES];

    /**
     * @brief Short network addresses for destination filtering.
     *
     * A short network addresses for destination filtering. All must be
     * specified. To disable a short address, set it to the broadcast value,
     * 0xFFFF.
     */
    uint16_t short_addr[WISE_802154_MAX_ADDRESSES];

    /**
     * @brief A 64-bit address for destination filtering. All must be specified.
     *
     * This field is parsed in over-the-air (OTA) byte order. To disable a long
     * address, set it to the reserved value of 0x00 00 00 00 00 00 00 00.
     */
    uint8_t long_addr[WISE_802154_MAX_ADDRESSES][8];
} WISE_RADIO_IEEE802154_AddrConfig_t;


/**
 * @brief Initializes the IEEE 802.15.4 radio interface.
 *
 * This function initializes the IEEE 802.15.4 radio interface specified by the
 * index. It follows the same flow as wise_radio_init() and selects the
 * IEEE 802.15.4 PHY mode; call wise_radio_set_buffer() and wise_radio_config()
 * afterwards to apply the radio configuration.
 *
 * @param[in] intf_idx The index of the radio interface to initialize.
 * @return 0 on success, or a negative error code on failure.
 */
int8_t wise_radio_ieee802154_init(int8_t intf_idx);

/**
 * @brief Deinitializes the IEEE 802.15.4 radio interface.
 *
 * This function deinitializes the IEEE 802.15.4 radio interface specified by
 * the index, releasing any resources allocated during initialization.
 *
 * @param[in] intf_idx The index of the radio interface to deinitialize.
 */
void wise_radio_ieee802154_deinit(int8_t intf_idx);

/**
 * @brief Sets the PAN ID for the IEEE 802.15.4 radio interface.
 *
 * This function sets the PAN ID for the specified IEEE 802.15.4 radio
 * interface.
 *
 * @param[in] intf_idx The index of the radio interface to configure.
 * @param[in] pan_id The PAN ID to set. Set to 0xFFFF to disable.
 */
void wise_radio_ieee802154_set_pan_id(int8_t intf_idx, uint16_t pan_id);

/**
 * @brief Sets the short address for the IEEE 802.15.4 radio interface.
 *
 * This function sets the short address for the specified IEEE 802.15.4 radio
 * interface.
 *
 * @param[in] intf_idx The index of the radio interface to configure.
 * @param[in] short_addr The short address to set. Set to 0xFFFF to disable.
 */
void wise_radio_ieee802154_set_short_address(int8_t intf_idx, uint16_t short_addr);

/**
 * @brief Sets the long address for the IEEE 802.15.4 radio interface.
 *
 * This function sets the 64-bit long address for the specified IEEE 802.15.4
 * radio interface.
 *
 * @param[in] intf_idx The index of the radio interface to configure.
 * @param[in] long_addr Pointer to the 64-bit long address. Set to 0x00 00 00 00
 * 00 00 00 00 to disable.
 */
void wise_radio_ieee802154_set_long_address(int8_t intf_idx, const uint8_t *long_addr);

/**
 * @brief Enable or disable waiting for an ACK after transmission.
 *
 * When enabled, the radio waits for an IEEE 802.15.4 acknowledgement after
 * each transmitted frame; the result is reported by
 * ::wise_radio_get_tx_stats() (tx_ok / tx_no_ack). Takes effect from the
 * next transmission.
 *
 * @param[in] enable Non-zero to wait for ACK; zero to disable.
 */
void wise_radio_ieee802154_set_tx_wait_for_ack(uint8_t enable);

/** @} */ /* end of WISE_RADIO_802154_APIs group */

#endif
