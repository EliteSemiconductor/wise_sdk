#ifndef __APTERYX_COMMON_H 
#define __APTERYX_COMMON_H

#include <stdint.h>

#include "apteryx.h"

#define APTX_NO_ERR                 0
#define APTX_ERR                    (-1)

#define APTX_TRUE                   1
#define APTX_FALSE                  0

#if 0
#define APTX_INFO(...)              do                                                                              \
                                    {                                                                               \
                                        PLATFORM_PRINTF(__VA_ARGS__);                                                        \
                                    } while(0)

#else
#define APTX_INFO(...)              do                                                                              \
                                    {                                                                               \
                                        uint32_t __now = platform_get_tu();                              \
                                        PLATFORM_PRINTF("[%d.%04d] ", (int)(__now / 10000), (int)(__now % 10000));           \
                                        PLATFORM_PRINTF(__VA_ARGS__);                                                        \
                                    } while(0)
#endif

#define APTX_DEBUG(...)             APTX_INFO(__VA_ARGS__)


#define ROUND_UP(v, b)              ((uint32_t)(v + b - 1) / (uint32_t)b)

#define aptx_declare_critical       PLATFORM_DECLARE_CRITICAL
#define aptx_enter_critical         PLATFORM_ENTER_CRITICAL
#define aptx_exit_critical          PLATFORM_EXIT_CRITICAL

#define aptx_is_in_isr              PLATFORM_IS_IN_ISR

#endif
