#ifndef __PLATFORM_INTF_DISPLAY_H 
#define __PLATFORM_INTF_DISPLAY_H

#include <stdint.h>
#include "apteryx.h"

typedef struct
{
    uint16_t width;
    uint16_t height;
    uint8_t bpp;
    uint8_t layerNum;
    uint16_t rowBytes;
    uint8_t *rowBuffer;
} ST_DISPLAY_CTRL_T;

typedef int (*FILL_ROW_CALLBACK)(uint8_t layerIdx, uint16_t rowIndex, uint8_t maxRowBytes, uint8_t* rowBuffer);

typedef int32_t (*INTF_DISPLAY_INIT)();
typedef int32_t (*INTF_DISPLAY_UPDATE)(FILL_ROW_CALLBACK fillRawCb);

typedef struct
{
    INTF_DISPLAY_INIT init;
    INTF_DISPLAY_UPDATE update;
} INTF_DISPLAY_DRV_T;


void platform_display_probe(INTF_DISPLAY_DRV_T* displayDrv);
int32_t platform_display_init();
int32_t platform_display_update(FILL_ROW_CALLBACK fillRowCB);

#endif
