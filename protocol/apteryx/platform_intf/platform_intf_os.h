#ifndef __PLATFORM_INTF_OS_H
#define __PLATFORM_INTF_OS_H

/*
 * OS services the Apteryx protocol needs from the host platform.
 *
 * The protocol core (network/, application/) must use only these names, never
 * the host SDK directly, so the same sources build on every port. Each port
 * provides:
 *   - a port header (APTERYX_PLATFORM_PORT_HEADER, default: WISE SDK) with the
 *     critical-section macros, PLATFORM_PRINTF / PLATFORM_DUMP_BUFFER and the
 *     byte-order helpers PUT_BE_16/24/32, LOAD_BE_16/24/32, LOAD_LE_32;
 *   - an implementation of the functions declared below.
 *
 * Time unit: 1 tu = 100 us (PLATFORM_TU_PER_MS). All scheduler delays, time
 * stamps and time differences are in tu.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef APTERYX_PLATFORM_PORT_HEADER
#include APTERYX_PLATFORM_PORT_HEADER
#else
#include "platform_port_wise.h"     /* WISE SDK (ER8130 / subg_soc_9006) */
#endif

/* A port header must define these; fail early if one is missing. */
#if !defined(PLATFORM_DECLARE_CRITICAL) || !defined(PLATFORM_ENTER_CRITICAL) || \
    !defined(PLATFORM_EXIT_CRITICAL) || !defined(PLATFORM_IS_IN_ISR)
#error "platform port header must define PLATFORM_*_CRITICAL and PLATFORM_IS_IN_ISR"
#endif
#if !defined(PLATFORM_PRINTF) || !defined(PLATFORM_DUMP_BUFFER)
#error "platform port header must define PLATFORM_PRINTF and PLATFORM_DUMP_BUFFER"
#endif

#define PLATFORM_INVALID_INDEX          (-1)

#define PLATFORM_TU_PER_MS              (10)                /* 1 tu = 100 us */
#define PLATFORM_MS_TO_TU(ms)           ((uint32_t)(ms) * PLATFORM_TU_PER_MS)
#define PLATFORM_US_TO_TU(us)           ((uint32_t)(us) / (1000 / PLATFORM_TU_PER_MS))
#define PLATFORM_TU_TO_US(tu)           ((uint32_t)(tu) * (1000 / PLATFORM_TU_PER_MS))
#define PLATFORM_TU_TO_MS(tu)           ((uint32_t)(tu) / PLATFORM_TU_PER_MS)
#define platform_time_diff(start, end)  ((uint32_t)((uint32_t)(end) - (uint32_t)(start)))

typedef void (*PLATFORM_TASK_PROC)(void* pData);
typedef void (*PLATFORM_SCHLR_CB)(void* pData);

typedef enum
{
    E_PLATFORM_TASK_PRI_NORMAL = 0,
    E_PLATFORM_TASK_PRI_HIGH,
} E_PLATFORM_TASK_PRI_T;

/* Time */
uint32_t platform_get_tu(void);

/* Cooperative tasks: proc runs once per main-loop pass while active. */
int8_t platform_task_create(PLATFORM_TASK_PROC proc, void* pData, const char* name, E_PLATFORM_TASK_PRI_T pri);
int8_t platform_task_remove(int8_t taskId);
int8_t platform_task_set_active(int8_t taskId);
int8_t platform_task_set_idle(int8_t taskId);

/* Scheduler: callbacks run from the main loop, not from ISR. */
int8_t platform_schlr_add_single(uint32_t afterTu, PLATFORM_SCHLR_CB cb, void* pData);
int8_t platform_schlr_add_periodical(uint32_t periodTu, PLATFORM_SCHLR_CB cb, void* pData);
int8_t platform_schlr_remove(int8_t schId);

/* Power management: counted sleep lock, system may sleep only when count is 0. */
void platform_pm_enable(uint8_t enable);
void platform_pm_sleep_lock(void);
void platform_pm_sleep_unlock(void);

/* Debug */
void platform_debug_io_toggle(uint8_t ioIndex);

#endif
