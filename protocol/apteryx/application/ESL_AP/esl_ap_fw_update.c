/*
 * AP firmware update over the PC tool's ctrl channel, see esl_ap_fw_update.h.
 */

#include <string.h>

#include "apteryx.h"
#include "platform_intf/platform_intf.h"
#include "platform_intf/platform_intf_os.h"
#include "platform_intf/platform_intf_storage.h"
#include "esl_ap_fw_update.h"

static struct
{
    uint8_t  open;
    uint32_t fwLen;
    uint16_t fwCrc;
    uint32_t next;          /* offset of the next chunk */
} apFw;

uint8_t esl_ap_fw_start(uint32_t fwLen, uint16_t fwCrc, uint32_t productId)
{
    uint32_t areaSize = 0, eraseSize = 0, eraseLen;

    memset(&apFw, 0, sizeof(apFw));
    if(fwLen == 0)
    {
        PLATFORM_PRINTF("AP FW: session closed\n");
        return ESL_FW_RESULT_OK;
    }

    if(APTX_NO_ERR != platform_storage_image_area(&areaSize, &eraseSize))
        return ESL_FW_RESULT_NO_STORAGE;
    if(productId != APTX_AP_PROD_ID)
    {
        PLATFORM_PRINTF("AP FW: product %08lx refused, this AP is %08lx\n", (unsigned long)productId,
                        (unsigned long)APTX_AP_PROD_ID);
        return ESL_FW_RESULT_PRODUCT;
    }
    if((fwLen > areaSize) || (eraseSize == 0))
        return ESL_FW_RESULT_BAD_PARAM;

    /* from here on the AP is no network master any more; only a reboot brings the network back */
    aptx_nwk_stop();
    PLATFORM_PRINTF("AP FW: %lu bytes crc %04x, network stopped\n", (unsigned long)fwLen, fwCrc);

    eraseLen = ((fwLen + eraseSize - 1) / eraseSize) * eraseSize;
    if((APTX_NO_ERR != platform_storage_fw_stage_invalidate()) ||
       (APTX_NO_ERR != platform_storage_image_erase(0, eraseLen)))
    {
        PLATFORM_PRINTF("AP FW: erase failed\n");
        return ESL_FW_RESULT_FLASH;
    }

    apFw.open = 1;
    apFw.fwLen = fwLen;
    apFw.fwCrc = fwCrc;
    return ESL_FW_RESULT_OK;
}

uint8_t esl_ap_fw_data(uint32_t offset, const uint8_t* data, uint32_t len)
{
    if(!apFw.open)
        return ESL_FW_RESULT_NO_SESSION;
    if((len == 0) || (len > ESL_AP_FW_MAX_CHUNK_LEN) || ((offset + len) > apFw.fwLen))
        return ESL_FW_RESULT_BAD_PARAM;
    if((offset + len) <= apFw.next)
        return ESL_FW_RESULT_OK;            /* written already: the tool sent it again */
    if(offset != apFw.next)
        return ESL_FW_RESULT_SEQUENCE;

    if(APTX_NO_ERR != platform_storage_image_write(offset, data, len))
    {
        PLATFORM_PRINTF("AP FW: write at %lu failed\n", (unsigned long)offset);
        return ESL_FW_RESULT_FLASH;
    }
    apFw.next = offset + len;
    return ESL_FW_RESULT_OK;
}

uint8_t esl_ap_fw_finish(void)
{
    if(!apFw.open)
        return ESL_FW_RESULT_NO_SESSION;
    if(apFw.next != apFw.fwLen)
        return ESL_FW_RESULT_SEQUENCE;

    /* the file system recomputes the CRC over the flash and records the stage only when it matches */
    if(APTX_NO_ERR != platform_storage_fw_stage_validate(apFw.fwLen, apFw.fwCrc))
    {
        PLATFORM_PRINTF("AP FW: stage not valid (CRC %04x does not match the flash)\n", apFw.fwCrc);
        apFw.open = 0;
        return ESL_FW_RESULT_FW_CRC;
    }

    PLATFORM_PRINTF("AP FW: %lu bytes staged, the AppLoader installs them at the next reboot\n", (unsigned long)apFw.fwLen);
    apFw.open = 0;
    return ESL_FW_RESULT_OK;
}

uint32_t esl_ap_fw_next_offset(void)
{
    return apFw.next;
}

static void apRebootProc(void* data)
{
    (void)data;
    platform_soft_reset();
}

void esl_ap_reboot(uint32_t delayMs)
{
    PLATFORM_PRINTF("AP reboot in %lu ms\n", (unsigned long)delayMs);
    platform_schlr_add_single(PLATFORM_MS_TO_TU(delayMs), apRebootProc, NULL);
}
