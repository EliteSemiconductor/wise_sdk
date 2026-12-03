
#include <stdlib.h>
#include <stdio.h>
#include "platform_intf.h"

#include "wise.h"
#include "wise_sys_api.h"
#include "wise_pmu_api.h"
#include "wise_tick_api.h"
#include "util.h"

#define APTX_CRC16_SEED     0xFFFF

#if 0
INTF_SYS_DRV_T *sysIntf = NULL;

void platform_sys_probe(INTF_SYS_DRV_T* sysDrv)
{
    sysIntf = sysDrv;
}
#endif

/* Battery voltage through the ASARADC, as app/WISEDemoApp/src/demo_wmbus_link/app_sensor_data.c
 * (_battery_vol_init / _battery_vol_update) and the "sys batt" shell command do it. */
static uint8_t battAdcInited = 0;
static uint16_t battLastRaw = 0;

static void _battery_vol_init(void)
{
    if(battAdcInited)
        return;

    wise_asaradc_init();
    battAdcInited = 1;
}

void platform_init()
{
    _battery_vol_init();
}

/* 32-bit Apteryx address from the WISE 48-bit device address (flash UID based,
 * fixed by wise_init()): the last four bytes; byte 0 only carries the
 * locally-administered marker. */
uint32_t platform_get_device_addr()
{
    uint8_t devAddr[WISE_DEVICE_ADDR_LEN] = {0};

    if(WISE_SUCCESS != wise_get_device_addr(devAddr))
        return 0;

    return LOAD_BE_32(&devAddr[WISE_DEVICE_ADDR_LEN - 4]);
}

void platform_enter_sleep(uint32_t us)
{
    wise_system_sleep(us / 1000);
}

void platform_soft_reset()
{
    wise_sys_chip_reset();
}

uint16_t platform_calc_crc16(uint8_t * buffer, uint32_t len, uint16_t startValue)
{
    return crc16_kermit(buffer, len, startValue);
}

void platform_srand(uint32_t seed)
{
    init_rand(seed);
}

uint32_t platform_rand()
{
    return rand_cmwc();
}


#if 0

void platform_set_led(uint8_t led, uint8_t on)
{
}
#endif

/* 12-bit ASARADC reading of ASARADC_VIN_BATTERY with the 1.6 V reference, the
 * same raw value the WISEDemoApp sensor reports; a failed read returns the
 * previous one. No conversion to millivolts: the SDK documents no scale for it. */
uint32_t platform_get_battry_voltage()
{
    uint16_t raw = 0;

    if(!battAdcInited)
        _battery_vol_init();                        /* also works when platform_init() was not called */
        
    wise_asaradc_config(ASARADC_VREF_1P6V);

    if(WISE_SUCCESS == wise_asaradc_read_input(ASARADC_VIN_BATTERY, &raw))
        battLastRaw = raw;
    else
        PLATFORM_PRINTF("battery adc read failed, keep last=%04x\n", battLastRaw);

    return battLastRaw;
}

uint32_t platform_get_clk_counter()
{
    return wise_tick_get_counter();
}

