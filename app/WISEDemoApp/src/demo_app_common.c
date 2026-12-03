#include <stdio.h>
#include "wise.h"
#include "wise_core.h"
#include "wise_radio_api.h"
#include "demo_app_common.h"

void print_banner(char* appName)
{
    WISE_SDK_VERSION_T sdkVer = {0};
    WISE_RADIO_VERSION_INFO_T radioVer = {0};
    uint8_t devAddr[WISE_DEVICE_ADDR_LEN] = {0};
    int32_t addrStatus;

    wise_core_get_version(&sdkVer);
    wise_radio_get_version(&radioVer);

    addrStatus = wise_get_device_addr(devAddr);

    printf("\n");
    printf("============================================\n");
    printf("   ESMT WISE Demo Application: %s\n", appName);
    printf("   Built@ %s %s\n", __DATE__, __TIME__);
    printf("   WISE SDK Version %d.%02d.%02d %08x\n", sdkVer.verMajor, sdkVer.verMinor, sdkVer.verRelease, sdkVer.signature);
    printf("   Radio Platform: %s V%d.%02d.%02d\n", radioVer.platform_name, radioVer.ver_major, radioVer.ver_minor, radioVer.ver_build);
    if (WISE_SUCCESS == addrStatus) {
        printf("   Device Addr: %02X:%02X:%02X:%02X:%02X:%02X\n",
               devAddr[0], devAddr[1], devAddr[2], devAddr[3], devAddr[4], devAddr[5]);
    } else {
        printf("   Device Addr: unavailable (flash UID not readable)\n");
    }
    printf("============================================\n");
    fflush(stdout);
}

/* App name supplied by the demo via demo_app_common_init(); cached here so the
 * 'info' shell command (app_shell_commands.c) can print it later. */
static const char *s_app_name = "WISE Demo";

const char *demo_app_get_name(void)
{
    return s_app_name;
}

void demo_app_common_init(const char *appName)
{
    if (appName != NULL) {
        s_app_name = appName;
    }

    if (WISE_SUCCESS != wise_init())
	{
	    while (1);
	}

	print_banner((char*)s_app_name);
}
