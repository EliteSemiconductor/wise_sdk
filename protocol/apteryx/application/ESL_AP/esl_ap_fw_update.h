#ifndef __ESL_AP_FW_UPDATE_H
#define __ESL_AP_FW_UPDATE_H

/*
 * AP firmware update over the PC tool's ctrl channel (spec 6.12).
 *
 * The new binary goes, in order, into the firmware update stage (ER8130: the
 * ESFU partition, platform_storage_image_* / platform_storage_fw_stage_*), the
 * same stage an ED uses (spec 6.11). FINISH records length and CRC in the
 * stage; at the next reboot the AppLoader copies it to the application
 * partition. Start stops the network: the flash is erased and written while
 * the AP runs from it, which the MAC timing cannot share.
 */

#include <stdint.h>

/* Open a session (fwLen > 0) or close it (fwLen 0). Returns ESL_FW_RESULT_*. */
uint8_t esl_ap_fw_start(uint32_t fwLen, uint16_t fwCrc, uint32_t productId);

/* Write one chunk at offset; it must be the next one. A chunk that lies wholly
 * before the next offset was written already (the tool missed the ack) and is
 * accepted again without writing. Returns ESL_FW_RESULT_*. */
uint8_t esl_ap_fw_data(uint32_t offset, const uint8_t* data, uint32_t len);

/* All bytes written: validate the stage. Returns ESL_FW_RESULT_*. */
uint8_t esl_ap_fw_finish(void);

/* Firmware offset the session expects next (0 without a session). */
uint32_t esl_ap_fw_next_offset(void);

/* Reset the AP after delayMs (the ack and the console line get out first). */
void esl_ap_reboot(uint32_t delayMs);

#endif
