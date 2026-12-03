#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "platform_intf_display.h"
#include "network/common/apteryx_common.h"
//#include "network/common/apteryx_common.h"

static ST_DISPLAY_CTRL_T displayCtrl;
static INTF_DISPLAY_DRV_T* displayIntf = NULL;

void platform_display_probe(INTF_DISPLAY_DRV_T* displayDrv)
{
    displayIntf = displayDrv;
}

int32_t platform_display_init()
{
    if((displayIntf) && (displayIntf->init))
        return (displayIntf->init)();
    
    return APTX_ERR;
}

int32_t platform_display_update(FILL_ROW_CALLBACK fillRowCB)
{
    return APTX_ERR;
}

