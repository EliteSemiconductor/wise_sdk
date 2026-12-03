#ifndef __PLATFORM_INTF_STORAGE_H
#define __PLATFORM_INTF_STORAGE_H

#include <stdint.h>
#include "apteryx.h"

#define ERASE_FLAG_CONFIG       0x01
#define ERASE_FLAG_CRITICAL     0x02
#define ERASE_FLAG_APP_DATA     0x04

#if 0
typedef int32_t (*INTF_STORAGE_INIT)();
typedef int32_t (*INTF_STORAGE_ERASE)(uint8_t flag);
typedef int32_t (*INTF_STORAGE_LOAD_CONFIG)(uint8_t* buffer, int32_t length);
typedef int32_t (*INTF_STORAGE_UPDATE_CONFIG)(uint8_t* buffer, int32_t length);
typedef int32_t (*INTF_STORAGE_LOAD_CRITICAL)(uint8_t* buffer, int32_t length);
typedef int32_t (*INTF_STORAGE_UPDATE_CRITICAL)(uint8_t* buffer, int32_t length);
typedef int32_t (*INTF_STORAGE_LOAD_APP_DATA)(uint32_t offset, uint32_t length, uint8_t* buffer);
typedef int32_t (*INTF_STORAGE_UPDATE_APP_DATA)(uint32_t offset, uint32_t length, uint8_t* buffer);

typedef struct
{
    INTF_STORAGE_INIT init;
    INTF_STORAGE_ERASE erase;
    INTF_STORAGE_LOAD_CONFIG loadConfig;
    INTF_STORAGE_UPDATE_CONFIG updateConfig;
    INTF_STORAGE_LOAD_CRITICAL loadCritical;
    INTF_STORAGE_UPDATE_CRITICAL updateCritical;
    INTF_STORAGE_LOAD_APP_DATA loadAppData;
    INTF_STORAGE_UPDATE_APP_DATA updateAppData;
} INTF_STORAGE_DRV_T;

void platform_storage_probe(INTF_STORAGE_DRV_T *drvObj);
#endif

int32_t platform_storage_init();
int32_t platform_storage_erase(uint8_t flag);

int32_t platform_storage_load_config(uint8_t* buffer, int32_t length);
int32_t platform_storage_update_config(uint8_t* buffer, int32_t length);

int32_t platform_storage_load_app_data(uint32_t offset, uint32_t length, uint8_t* buffer);
int32_t platform_storage_update_app_data(uint32_t offset, uint32_t length, uint8_t* buffer);

/* Image area: flash the ESL layer may use for stored images (esl_ed_image_store).
 * Offsets are relative to the area; erase offset/length are multiples of the
 * erase size. ER8130: the data part of the wise_file_system ESFU partition,
 * located through the file system and accessed with wise_flash_api. Platforms
 * without such an area return APTX_ERR from platform_storage_image_area(). */
int32_t platform_storage_image_area(uint32_t* outSize, uint32_t* outEraseSize);
int32_t platform_storage_image_erase(uint32_t offset, uint32_t length);
int32_t platform_storage_image_write(uint32_t offset, const uint8_t* data, uint32_t length);
int32_t platform_storage_image_read(uint32_t offset, uint8_t* buffer, uint32_t length);

/* Firmware update stage: the same flash as the image area (on ER8130 the ESFU
 * partition the AppLoader copies to the application partition at boot). The
 * firmware goes there from offset 0 with platform_storage_image_erase / _write
 * / _read. invalidate() marks the partition empty for the AppLoader (before the
 * first write); validate() records length and CRC (CRC-16/KERMIT, seed 0xFFFF)
 * so the AppLoader installs it on the next boot, APTX_ERR when the CRC over the
 * flash does not match. */
int32_t platform_storage_fw_stage_invalidate(void);
int32_t platform_storage_fw_stage_validate(uint32_t length, uint16_t crc);


#endif

