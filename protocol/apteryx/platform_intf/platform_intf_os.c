/*
 * platform_intf_os implementation for the WISE SDK (ER8130 / subg_soc_9006):
 * one-to-one wrappers over middleware/wise_system. The WISE scheduler unit is
 * already 100 us, so tu values pass through unchanged.
 */

#include "wise.h"
#include "platform_intf_os.h"

uint32_t platform_get_tu(void)
{
    return wise_get_tu();
}

int8_t platform_task_create(PLATFORM_TASK_PROC proc, void* pData, const char* name, E_PLATFORM_TASK_PRI_T pri)
{
    uint8_t wisePri = (pri == E_PLATFORM_TASK_PRI_HIGH) ? E_WISE_TASK_PRI_HIGH : E_WISE_TASK_PRI_NORMAL;

    return wise_create_task(proc, pData, (int8_t*)name, wisePri);
}

int8_t platform_task_remove(int8_t taskId)
{
    return wise_remove_task(taskId);
}

int8_t platform_task_set_active(int8_t taskId)
{
    return wise_set_task_active(taskId);
}

int8_t platform_task_set_idle(int8_t taskId)
{
    return wise_set_task_idle(taskId);
}

int8_t platform_schlr_add_single(uint32_t afterTu, PLATFORM_SCHLR_CB cb, void* pData)
{
    return wise_schlr_add_single(afterTu, cb, pData);
}

int8_t platform_schlr_add_periodical(uint32_t periodTu, PLATFORM_SCHLR_CB cb, void* pData)
{
    return wise_schlr_add_periodical(periodTu, cb, pData);
}

int8_t platform_schlr_remove(int8_t schId)
{
    return wise_schlr_remove(schId);
}

void platform_pm_enable(uint8_t enable)
{
    wise_pm_enable(enable ? E_WISE_PM_ENABLE : E_WISE_PM_DISABLE);
}

void platform_pm_sleep_lock(void)
{
    wise_pm_sleep_lock();
}

void platform_pm_sleep_unlock(void)
{
    wise_pm_sleep_unlock();
}

void platform_debug_io_toggle(uint8_t ioIndex)
{
    //wise_debug_io_toggle(ioIndex);
}
