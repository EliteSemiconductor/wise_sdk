#ifndef __APTX_ELS_MASTER_H 
#define __APTX_ELS_MASTER_H

#include <stdint.h>

#define FW_VERSION_MAJOR            0
#define FW_VERSION_MINOR            1

int32_t aptx_ap_init();
void aptx_ap_show_info();
void aptx_ap_start();

#endif

