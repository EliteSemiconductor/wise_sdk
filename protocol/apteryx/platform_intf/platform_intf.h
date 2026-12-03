#ifndef __PLATFORM_INTF_H 
#define __PLATFORM_INTF_H

#include <stdint.h>
#include <stdio.h>
//#include "apteryx_common.h"
//#include "util.h"
#include "apteryx.h"
#include "platform_intf_os.h"

#if 0
typedef int32_t (*INTF_SYS_INIT)();
typedef uint32_t (*INTF_SYS_GET_DEV_ADDR)();
typedef void (*INTF_SYS_SLEEP)(uint32_t sleepUs);
typedef void (*INTF_SYS_RESET)();
typedef uint32_t (*INTF_SYS_GET_BATTERY_VOL)();

typedef struct
{
    INTF_SYS_INIT init;
    INTF_SYS_GET_DEV_ADDR getDevAddr;
    INTF_SYS_SLEEP sleep;
    INTF_SYS_RESET reset;
    INTF_SYS_GET_BATTERY_VOL getBatVol;
} INTF_SYS_DRV_T;

void platform_sys_probe(INTF_SYS_DRV_T* sysDrv);
#endif

void platform_init();
uint32_t platform_get_device_addr();
void platform_enter_sleep(uint32_t us);
void platform_soft_reset();
uint32_t platform_get_battry_voltage();
uint16_t platform_calc_crc16(uint8_t * buffer, uint32_t len, uint16_t startValue);

void platform_srand(uint32_t seed);
uint32_t platform_rand();

uint32_t platform_get_clk_counter();


#endif
