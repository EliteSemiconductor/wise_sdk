#include "wise.h"
#include "apteryx.h"

#if APTERYX_USE_WISE_FILE_SYSTEM
#include "wise_file_system.h"

#define CONFIG_OFFSET           0x00000000
#define CONFIG_MAX_LEN          0x00001000
#define IMAGE_OFFSET            0x00002000

int32_t platform_storage_init()
{
    int i;
    uint32_t userParLen = 0;
    
    userParLen = wise_fs_user_get_size();
    if((userParLen == 0) || (userParLen < CONFIG_DATA_LEN))
        return APTX_ERR;
    
    return APTX_NO_ERR;
}

int32_t platform_storage_erase(uint8_t flag)
{
    
    return APTX_ERR;
}


int32_t platform_storage_load_config(uint8_t* buffer, int32_t length)
{
    int32_t readLen = (length > CONFIG_MAX_LEN) ? CONFIG_MAX_LEN : length;

    if(readLen == 0)
        return APTX_ERR;

    if(WISE_SUCCESS != wise_fs_user_data_read(CONFIG_OFFSET, readLen, buffer))
        return APTX_ERR;
        
    return APTX_NO_ERR;
}

int32_t platform_storage_update_config(uint8_t* buffer, int32_t length)
{
    length = (length > CONFIG_MAX_LEN) ? CONFIG_MAX_LEN : length;

    if(length == 0)
        return APTX_ERR;
    
    if(WISE_SUCCESS != wise_fs_user_data_update(CONFIG_OFFSET, length, buffer))
        return APTX_ERR;
    
    return APTX_NO_ERR;
}

int32_t platform_storage_load_app_data(uint32_t offset, uint32_t length, uint8_t* buffer)
{
    return APTX_ERR;
}

int32_t platform_storage_update_app_data(uint32_t offset, uint32_t length, uint8_t* buffer)
{
    return APTX_ERR;
}

/* ---- image area: the ESFU (firmware update staging) partition ----
 * wise_file_system tells where the partition is; the last erase sector of a
 * partition holds its header and is left alone, the rest is the image area.
 * Reads, writes and erases go straight to wise_flash_api (the file system has
 * no partition read or per-sector erase). The image store never updates the
 * partition info, so the AppLoader keeps seeing an invalid (not a firmware)
 * partition; only a firmware update validates it (platform_storage_fw_stage_*). */
static struct
{
    uint8_t  ready;
    uint32_t base;          /* flash offset of the partition */
    uint32_t size;          /* usable bytes (partition minus its header sector) */
    uint32_t eraseSize;
} imgArea;

static int32_t imageAreaResolve(void)
{
    PAR_INFO_T par;
    WISE_FLASH_INFO_T flash;

    if(imgArea.ready)
        return APTX_NO_ERR;

    if(wise_fs_get_par_info(FS_SIG_FUTEMP, &par) < 0)      /* returns the partition index, WISE_INVALID_INDEX when absent */
        return APTX_ERR;
    if(wise_flash_get_info(&flash) != WISE_SUCCESS)
        return APTX_ERR;
    if((flash.minEraseSize == 0) || (par.parLen <= flash.minEraseSize))
        return APTX_ERR;

    imgArea.base = par.offset;
    imgArea.size = par.parLen - flash.minEraseSize;
    imgArea.eraseSize = flash.minEraseSize;
    imgArea.ready = 1;
    return APTX_NO_ERR;
}

int32_t platform_storage_image_area(uint32_t* outSize, uint32_t* outEraseSize)
{
    if(APTX_NO_ERR != imageAreaResolve())
        return APTX_ERR;
    if(outSize)
        *outSize = imgArea.size;
    if(outEraseSize)
        *outEraseSize = imgArea.eraseSize;
    return APTX_NO_ERR;
}

int32_t platform_storage_image_erase(uint32_t offset, uint32_t length)
{
    uint32_t end;

    if((APTX_NO_ERR != imageAreaResolve()) || (offset % imgArea.eraseSize) || (length % imgArea.eraseSize) ||
       ((offset + length) > imgArea.size))
        return APTX_ERR;

    for(end = offset + length; offset < end; offset += imgArea.eraseSize)
    {
        if(WISE_SUCCESS != wise_flash_sector_erase(imgArea.base + offset))
            return APTX_ERR;
    }
    return APTX_NO_ERR;
}

int32_t platform_storage_image_write(uint32_t offset, const uint8_t* data, uint32_t length)
{
    if((APTX_NO_ERR != imageAreaResolve()) || !data || ((offset + length) > imgArea.size))
        return APTX_ERR;
    if(length == 0)
        return APTX_NO_ERR;

    return (WISE_SUCCESS == wise_flash_write(imgArea.base + offset, (uint8_t*)data, length)) ? APTX_NO_ERR : APTX_ERR;
}

int32_t platform_storage_image_read(uint32_t offset, uint8_t* buffer, uint32_t length)
{
    if((APTX_NO_ERR != imageAreaResolve()) || !buffer || ((offset + length) > imgArea.size))
        return APTX_ERR;
    if(length == 0)
        return APTX_NO_ERR;

    return (WISE_SUCCESS == wise_flash_read(imgArea.base + offset, buffer, length)) ? APTX_NO_ERR : APTX_ERR;
}

/* Firmware update stage = the image area's partition (ESFU). */
int32_t platform_storage_fw_stage_invalidate(void)
{
    if(APTX_NO_ERR != imageAreaResolve())
        return APTX_ERR;

    return (WISE_SUCCESS == wise_fs_par_invalidate(FS_SIG_FUTEMP)) ? APTX_NO_ERR : APTX_ERR;   /* rewrites the header sector only */
}

int32_t platform_storage_fw_stage_validate(uint32_t length, uint16_t crc)
{
    int32_t parIndex = wise_fs_par_sig_to_index(FS_SIG_FUTEMP);

    if((APTX_NO_ERR != imageAreaResolve()) || (parIndex == WISE_INVALID_INDEX) || (length == 0) || (length > imgArea.size))
        return APTX_ERR;

    /* the file system recomputes the CRC over the flash and writes the header only when it matches */
    return (WISE_SUCCESS == wise_fs_par_update_info(parIndex, length, crc)) ? APTX_NO_ERR : APTX_ERR;
}
#else
#include "wise_flash_api.h"
#include "wise.h"
//#include "util.h"

static uint8_t pageBuffer[STORAGE_PAGE_SIZE];
static WISE_FLASH_INFO_T flashInfo = {0};

int32_t platform_storage_init()
{    
    memset(pageBuffer, 0, STORAGE_PAGE_SIZE);

    wise_flash_get_info(&flashInfo);

    debug_print("Flash size=%08x erase=%08x\n", flashInfo.flashSize, flashInfo.minEraseSize);
    
    return APTX_NO_ERR;
}

int32_t platform_storage_erase(uint8_t flag)
{
    wise_flash_sector_erase(CONFIG_START_ADDR);
    
    return APTX_NO_ERR;
}


int32_t platform_storage_load_config(uint8_t* buffer, int32_t length)
{
    wise_flash_read(CONFIG_START_ADDR, buffer, length);
    
    return APTX_NO_ERR;
}

int32_t platform_storage_update_config(uint8_t* buffer, int32_t length)
{
    if(length < STORAGE_PAGE_SIZE)
    {
        wise_flash_read(CONFIG_START_ADDR, &pageBuffer[0], STORAGE_PAGE_SIZE);
        memcpy(&pageBuffer[0], buffer, length);

        wise_flash_sector_erase(CONFIG_START_ADDR);
        wise_flash_write(CONFIG_START_ADDR, &pageBuffer[0], STORAGE_PAGE_SIZE);
        
        return APTX_NO_ERR;
    }
    
    return APTX_ERR;
}

int32_t platform_storage_load_app_data(uint32_t offset, uint32_t length, uint8_t* buffer)
{
    debug_print("Not impl %s\n", __FUNCTION__);
    return APTX_ERR;
}

int32_t platform_storage_update_app_data(uint32_t offset, uint32_t length, uint8_t* buffer)
{
    debug_print("Not impl %s\n", __FUNCTION__);
    return APTX_ERR;
}
/* no file system: no image area */
int32_t platform_storage_image_area(uint32_t* outSize, uint32_t* outEraseSize)
{
    (void)outSize; (void)outEraseSize;
    return APTX_ERR;
}

int32_t platform_storage_image_erase(uint32_t offset, uint32_t length)
{
    (void)offset; (void)length;
    return APTX_ERR;
}

int32_t platform_storage_image_write(uint32_t offset, const uint8_t* data, uint32_t length)
{
    (void)offset; (void)data; (void)length;
    return APTX_ERR;
}

int32_t platform_storage_image_read(uint32_t offset, uint8_t* buffer, uint32_t length)
{
    (void)offset; (void)buffer; (void)length;
    return APTX_ERR;
}

/* no file system: no firmware update stage */
int32_t platform_storage_fw_stage_invalidate(void)
{
    return APTX_ERR;
}

int32_t platform_storage_fw_stage_validate(uint32_t length, uint16_t crc)
{
    (void)length; (void)crc;
    return APTX_ERR;
}
#endif
