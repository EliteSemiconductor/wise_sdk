/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file wise.h
 * @brief wise_system middleware: boot, main loop, tasks, events, scheduler, power saving.
 *
 * @ingroup WISE_MIDDLEWARE
 *
 * This header belongs to the Middleware layer of the WISE SDK and provides
 * middleware-level interfaces built on top of the Core APIs.
 *
 * A bare-metal application uses it as
 * @code
 *     if (WISE_SUCCESS != wise_init()) { ... boot faults, see wise_boot_fault_get() ... }
 *     while (1) {
 *         wise_main_proc();
 *     }
 * @endcode
 * Every wise_main_proc() pass runs, in this order: core and UART housekeeping,
 * every task in RUN state, the pending event messages, the scheduler, shell
 * input, a pending reboot, and finally the power manager.
 */


#ifndef __WISE_H
#define __WISE_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "wise_core.h"
#include "es_platform_components.h"

/* ------------------------------------------------------------------------- */
/*                                   tasks                                   */
/* ------------------------------------------------------------------------- */

/** Size of the task bank. May be overridden before including this header. */
#ifndef WISE_MAX_TASK_NUM
#define WISE_MAX_TASK_NUM                               8
#endif

/** Task name storage including the terminator: 7 characters are kept. */
#define WISE_MAX_TASK_NAME_LEN                          8

/** Passed as a duration to mean "no timeout": wait for an interrupt instead. */
#define WISE_TIME_FOREVER                               ((uint32_t)0xFFFFFFFF)

/* ------------------------------------------------------------------------- */
/*                               power saving                                */
/* ------------------------------------------------------------------------- */

/** Argument of wise_pm_enable(). */
typedef enum {
    E_WISE_PM_DISABLE = 0, /**< Never sleep from the main loop (default after reset). */
    E_WISE_PM_ENABLE  = 1, /**< Sleep from the main loop whenever nothing needs the CPU. */
} E_PWR_MODE_EN_T;

/** Why the power manager did not sleep on its last pass. */
typedef enum {
    E_WISE_PM_BLK_NONE = 0, /**< Nothing blocked; the system slept. */
    E_WISE_PM_BLK_LOCK,     /**< A sleep lock is held, see wise_pm_sleep_lock(). */
    E_WISE_PM_BLK_TASK,     /**< A task is in RUN state. */
    E_WISE_PM_BLK_EVENT,    /**< An event is queued. */
    E_WISE_PM_BLK_SCHLR,    /**< A scheduler callback is due within WISE_PM_MIN_SLEEP_MS. */
    E_WISE_PM_BLK_UART,     /**< UART data received or still transmitting. */
    E_WISE_PM_BLK_REBOOT,   /**< wise_request_reboot() is pending. */
} E_WISE_PM_BLOCKER_T;

/** Snapshot returned by wise_pm_get_info(). */
typedef struct {
    E_PWR_MODE_EN_T enable;          /**< Power saving enabled. */
    uint8_t lockCount;               /**< Sleep locks currently held. */
    uint32_t sleepNum;               /**< Timed sleeps taken (bounded by a scheduler callback). */
    uint32_t sleepUntimedNum;        /**< Sleeps with nothing scheduled, ended by an interrupt. */
    uint32_t sleepMsTotal;           /**< Sum of the timed sleep requests, ms. */
    uint32_t lastSleepMs;            /**< Last timed sleep request, ms. */
    E_WISE_PM_BLOCKER_T lastBlocker; /**< Result of the last power-manager pass. */
} WISE_PM_INFO_T;

/** Shortest sleep worth entering; a callback due sooner keeps the CPU awake. */
#ifndef WISE_PM_MIN_SLEEP_MS
#define WISE_PM_MIN_SLEEP_MS 5
#endif

/** Wake this much before the next scheduler callback to cover wake-up latency. */
#ifndef WISE_PM_WAKE_MARGIN_MS
#define WISE_PM_WAKE_MARGIN_MS 2
#endif

/** Longest single timed sleep, ms; a longer wait is taken as several sleeps
 *  of at most this length, each re-evaluated by the power manager. Unlimited
 *  by default: the scheduler keeps its time base across sleeps of any length
 *  (whole tick wraps slept through are credited from
 *  wise_tick_take_sleep_wraps()). Define it to split long sleeps anyway, for
 *  example to poll something the wake-up timer cannot see. */
#ifndef WISE_PM_MAX_SLEEP_MS
#define WISE_PM_MAX_SLEEP_MS WISE_TIME_FOREVER
#endif

/* ------------------------------------------------------------------------- */
/*                             boot and main loop                            */
/* ------------------------------------------------------------------------- */

/**
 * @brief Bring the platform, the peripherals and the middleware up.
 *
 * Runs core, clock, timer, GPIO, flash and efuse initialisation, configures
 * the UARTs selected by the component file and routes stdio to
 * STDIO_UART_PORT, then initialises the task bank, the event queue, the
 * scheduler and the optional shell, control-command and file-system modules.
 * Faults in steps that run before the UART exists are recorded, not reported,
 * and can be read afterwards with wise_boot_fault_get().
 *
 * @retval WISE_SUCCESS Clean boot.
 * @retval WISE_FAIL    At least one boot fault was recorded. The system is
 *                      usable for diagnosis; peripherals may be incomplete.
 */
int32_t wise_init();

/**
 * @brief One pass of the cooperative main loop; call it forever from main().
 *
 * Polls the core and UART drivers, runs every task in RUN state, dispatches
 * the event messages that were pending on entry, fires at most one due
 * scheduler callback, feeds shell and control-command input, executes a
 * pending wise_request_reboot(), and, when wise_pm_enable() is on, sleeps
 * until the next scheduler callback if nothing else needs the CPU.
 */
void wise_main_proc();

/* ------------------------------------------------------------------------- */
/*                          deferred boot fault log                          */
/* ------------------------------------------------------------------------- */

/** Maximum number of pre-UART faults retained; further ones are counted only. */
#define WISE_BOOT_FAULT_MAX 8

/**
 * @struct WISE_BOOT_FAULT_T
 * @brief One recorded boot-time fault.
 */
typedef struct {
    const char *stage;  /**< Static string naming the step that failed. */
    int32_t     status; /**< Status the step returned. */
} WISE_BOOT_FAULT_T;

/**
 * @brief Record a fault that happened before UART was available.
 *
 * Anything running before _peripheral_init() cannot report itself: stdout does
 * not exist yet, so halting or printing there is invisible. Wrap such a call in
 * this function instead and let wise_init() surface the result afterwards:
 * @code
 *     wise_boot_fault_record("wise_core_init", wise_core_init());
 * @endcode
 *
 * @param[in] stage  Static string naming the step. Not copied, so it must
 *                   remain valid for the lifetime of the program.
 * @param[in] status Value the step returned. WISE_SUCCESS is ignored.
 */
void wise_boot_fault_record(const char *stage, int32_t status);

/**
 * @brief Number of boot faults recorded.
 *
 * May exceed ::WISE_BOOT_FAULT_MAX, in which case only the first
 * ::WISE_BOOT_FAULT_MAX are retrievable but the true count is still reported.
 *
 * @return Fault count, 0 when the boot was clean.
 */
uint32_t wise_boot_fault_count(void);

/**
 * @brief Retrieve one recorded boot fault.
 *
 * @param[in]  idx   Index, 0 .. min(wise_boot_fault_count(), WISE_BOOT_FAULT_MAX) - 1.
 * @param[out] fault Receives the entry.
 *
 * @retval WISE_SUCCESS Entry returned.
 * @retval WISE_FAIL    Index out of range, or @p fault is NULL.
 */
int32_t wise_boot_fault_get(uint32_t idx, WISE_BOOT_FAULT_T *fault);

/* ------------------------------------------------------------------------- */
/*                              chip identity                                */
/* ------------------------------------------------------------------------- */

/** Length of the address returned by wise_get_device_addr(). */
#define WISE_DEVICE_ADDR_LEN 6

/**
 * @brief 48-bit device address derived from the flash unique ID.
 *
 * Computed once by wise_init(): the flash UID is split in two halves, each
 * folded into a CRC-32 word, and the low 24 bits of the two words give the
 * 48 bits. The first byte is forced to a locally administered unicast
 * address (bit 1 set, bit 0 clear) in the MAC-48 sense, so the result never
 * collides with a vendor-assigned address and is stable for the life of the
 * chip.
 *
 * @param[out] addr Receives ::WISE_DEVICE_ADDR_LEN bytes, first byte first.
 *
 * @retval WISE_SUCCESS Address copied.
 * @retval WISE_FAIL    @p addr is NULL, or the flash UID could not be read at
 *                      boot; @p addr is then all zero.
 */
int32_t wise_get_device_addr(uint8_t *addr);

/* ------------------------------------------------------------------------- */
/*                         low-power entry (manual)                          */
/* ------------------------------------------------------------------------- */

/**
 * @brief Power the CPU down until the wake timer fires or an interrupt arrives.
 *
 * Peripherals keep running. Runs inside a critical section: the wake timer is
 * armed as a one-shot, the CPU enters power-down, and wise_system_restore() is
 * called before interrupts are re-enabled, so the pending wake interrupt is
 * serviced after this function returns.
 *
 * @param[in] idleMs Duration in milliseconds, or ::WISE_TIME_FOREVER to leave
 *                   the wake timer alone and rely on another interrupt source.
 */
void wise_system_idle(uint32_t idleMs);

/**
 * @brief Enter system sleep mode until the wake timer fires or an interrupt arrives.
 *
 * The radio is put to sleep and peripheral clocks stop; the system tick is
 * backed up and restored from the wake timer so wise_get_tu() and the
 * scheduler continue seamlessly. UART input arriving while asleep is lost.
 * Otherwise behaves like wise_system_idle(). The power manager calls this
 * when wise_pm_enable() is on; applications may also call it directly.
 *
 * @param[in] sleepMs Duration in milliseconds, or ::WISE_TIME_FOREVER to
 *                    sleep until a GPIO, NFC or externally armed wake-timer
 *                    interrupt.
 */
void wise_system_sleep(uint32_t sleepMs);

/**
 * @brief Re-apply the UART configuration and pin routing after a wake-up.
 *
 * Called by wise_system_idle() and wise_system_sleep(); an application that
 * enters a low-power mode through the core API on its own calls it afterwards.
 */
void wise_system_restore();

/* ------------------------------------------------------------------------- */
/*                               power manager                               */
/* ------------------------------------------------------------------------- */

/**
 * @brief Enable or disable system power saving.
 *
 * While enabled, the end of every wise_main_proc() pass puts the system to
 * sleep with wise_system_sleep() whenever no task is in RUN state, no event is
 * queued, no scheduler callback is due within ::WISE_PM_MIN_SLEEP_MS, no sleep
 * lock is held, no UART data is pending and no reboot is requested. The sleep
 * lasts until ::WISE_PM_WAKE_MARGIN_MS before the next scheduler callback, or
 * until an interrupt when nothing is scheduled. UART input arriving during a
 * sleep is lost.
 *
 * @param[in] enable ::E_WISE_PM_ENABLE or ::E_WISE_PM_DISABLE. Off after reset.
 */
void wise_pm_enable(E_PWR_MODE_EN_T enable);

/**
 * @brief Current setting of wise_pm_enable().
 *
 * @return ::E_WISE_PM_ENABLE or ::E_WISE_PM_DISABLE.
 */
E_PWR_MODE_EN_T wise_pm_is_enabled(void);

/**
 * @brief Keep the system awake while a module is busy.
 *
 * Counted: every wise_pm_sleep_lock() needs a matching
 * wise_pm_sleep_unlock(), and the system may sleep only when no lock is held.
 * A task or protocol takes the lock when it starts a job that must not be
 * interrupted by a sleep (a radio exchange, a transfer in progress) and
 * releases it when the job is done. Safe from ISR context. The count
 * saturates at 255.
 */
void wise_pm_sleep_lock(void);

/**
 * @brief Release one sleep lock taken with wise_pm_sleep_lock().
 *
 * Safe from ISR context. Calling it with no lock held does nothing.
 */
void wise_pm_sleep_unlock(void);

/**
 * @brief Number of sleep locks currently held.
 *
 * @return Lock count; the system may sleep only when it is 0.
 */
uint8_t wise_pm_sleep_lock_count(void);

/**
 * @brief Read the power-manager counters, mainly for diagnostics.
 *
 * @param[out] info Receives the snapshot. Ignored when NULL.
 */
void wise_pm_get_info(WISE_PM_INFO_T *info);

/**
 * @brief Set the operation mode a UART comes back with after a sleep.
 *
 * Waking from wise_system_sleep() reconfigures every UART listed in the
 * platform components and re-enables it; by default with
 * WISE_UART_FLAG_RX | WISE_UART_FLAG_TX. An application that has turned a
 * receiver off (for example a node that only logs over the UART while it
 * sleeps between beacons) registers that choice here so the wake-up restore
 * does not switch the receiver back on.
 *
 * @param[in] uartIntf UART interface index.
 * @param[in] opMode   WISE_UART_FLAG_* value to apply after each wake-up.
 */
void wise_uart_set_restore_mode(uint8_t uartIntf, uint8_t opMode);

/* ------------------------------------------------------------------------- */
/*                                   tasks                                   */
/* ------------------------------------------------------------------------- */

/**
 * @brief Task priority passed to wise_create_task().
 *
 * Stored with the task but not used by the dispatcher yet: every task in RUN
 * state is polled once per wise_main_proc() pass regardless of priority.
 */
enum {
    E_WISE_TASK_PRI_LOW = 0, /**< Reserved: intended for a 100 ms poll period. */
    E_WISE_TASK_PRI_NORMAL,  /**< Reserved: intended for a 10 ms poll period. */
    E_WISE_TASK_PRI_HIGH,    /**< Reserved: intended for polling on every pass. */
};

/**
 * @brief Task body. Called once per wise_main_proc() pass while the task is active.
 *
 * @param[in] pData The pointer given to wise_create_task().
 */
typedef void (*wise_task_proc)(void *pData);

/**
 * @brief Add a task to the task bank. It starts idle.
 *
 * @param[in] taskProc Function polled by the main loop while the task is active.
 * @param[in] pData    Opaque pointer handed to @p taskProc on every call.
 * @param[in] name     Optional name for diagnostics, copied up to
 *                     ::WISE_MAX_TASK_NAME_LEN - 1 characters; may be NULL.
 *                     Declared as int8_t* for historical reasons; cast a string.
 * @param[in] priority One of E_WISE_TASK_PRI_LOW/NORMAL/HIGH (reserved, stored only).
 *
 * @return Task id 0 .. ::WISE_MAX_TASK_NUM - 1 for wise_set_task_active() and
 *         friends, or ::WISE_INVALID_INDEX when the bank is full.
 */
int8_t wise_create_task(wise_task_proc taskProc, void *pData, int8_t *name, uint8_t priority);

/**
 * @brief Free a task slot.
 *
 * @param[in] taskId Id returned by wise_create_task(). Out-of-range ids are ignored.
 *
 * @retval WISE_SUCCESS Always.
 */
int8_t wise_remove_task(int8_t taskId);

/**
 * @brief Start polling the task on every wise_main_proc() pass.
 *
 * An active task keeps the power manager from sleeping; set it idle when it
 * has nothing to do.
 *
 * @param[in] taskId Id returned by wise_create_task(). Out-of-range ids are ignored.
 *
 * @retval WISE_SUCCESS Always.
 */
int8_t wise_set_task_active(int8_t taskId);

/**
 * @brief Stop polling the task; the slot and its data are kept.
 *
 * @param[in] taskId Id returned by wise_create_task(). Out-of-range ids are ignored.
 *
 * @retval WISE_SUCCESS Always.
 */
int8_t wise_set_task_idle(int8_t taskId);

/**
 * @brief Reset the chip from the main loop after a delay.
 *
 * The reset happens in a later wise_main_proc() pass, so the caller can still
 * finish its output. While it is pending the power manager does not sleep.
 *
 * @param[in] afterMs Delay in milliseconds; keep it below about 100000 ms, the
 *                    comparison is done on the 32-bit system tick.
 *
 * @retval WISE_SUCCESS Reboot scheduled.
 * @retval WISE_FAIL    A reboot is already pending.
 */
int8_t wise_request_reboot(uint32_t afterMs);

/* ------------------------------------------------------------------------- */
/*                                  events                                   */
/*                                                                           */
/* A message queue of (module, event bit, payload). Each post is queued as its */
/* own message and dispatched in order by wise_main_proc(); nothing is merged, */
/* so N posts give N handler calls. The queue holds WISE_MAX_EVENT_QUEUE       */
/* messages; when it is full a post is dropped, counted, and reported from the */
/* main loop (never printed in ISR context). Only the messages pending when   */
/* dispatch starts are delivered in that pass, so a handler that re-posts its */
/* own event cannot starve the rest of the loop.                              */
/*                                                                           */
/* Packed event word:  [31:24] module id   [23:0] one event bit               */
/* ------------------------------------------------------------------------- */

/** Mask of the module id field of a packed event word. */
#define WISE_EVENT_TYPE_MASK                            0xff
/** Bit position of the module id field of a packed event word. */
#define WISE_EVENT_TYPE_SHIFT                           24

/** Mask of the event bits of a packed event word: 24 single-bit events per module. */
#define WISE_EVENT_MASK                                 0x00ffffff

/** Build a packed event word from a module id and an event mask. */
#define PACK_EVENT(m, e)                                (((m & WISE_EVENT_TYPE_MASK) << WISE_EVENT_TYPE_SHIFT) | (e & WISE_EVENT_MASK))

/** Depth of the message queue; posts beyond it are dropped. */
#define WISE_MAX_EVENT_QUEUE                            16
/** Number of handler registrations, both kinds together. */
#define WISE_MAX_EVENT_HANDLER                          32

/**
 * @brief Handler without payload.
 *
 * @param[in] module Module id the event belongs to.
 * @param[in] event  The single bit that was posted.
 */
typedef void (*wise_event_handler)(uint8_t module, uint32_t event);

/**
 * @brief Handler with payload.
 *
 * @param[in] module Module id the event belongs to.
 * @param[in] event  The single bit that was posted.
 * @param[in] pData  Exactly the pointer given to wise_event_post_data(), or
 *                   NULL for wise_event_post(). It is not copied: the producer
 *                   must keep it valid until the handler has run.
 */
typedef void (*wise_event_data_handler)(uint8_t module, uint32_t event, void *pData);

/**
 * @brief Empty the queue and drop every registration.
 *
 * Called by wise_init(); applications normally never call it.
 */
void wise_event_init();

/**
 * @brief Register a handler without payload for every bit of @p event mask in @p module.
 *
 * Registering the same (module, event, handler) twice keeps one slot.
 *
 * @param[in] module     Module id, 1..255.
 * @param[in] event      Mask of the event bits to receive, within ::WISE_EVENT_MASK.
 * @param[in] evtHandler Function to call for each matching message.
 *
 * @retval WISE_SUCCESS Registered (or already registered).
 * @retval WISE_FAIL    Bad argument, or all ::WISE_MAX_EVENT_HANDLER slots used.
 */
int8_t wise_event_register_handler(uint8_t module, uint32_t event, wise_event_handler evtHandler);

/**
 * @brief Register a handler with payload for every bit of @p event mask in @p module.
 *
 * Same rules as wise_event_register_handler(); both kinds may be registered
 * for the same events and each receives every matching message.
 *
 * @param[in] module     Module id, 1..255.
 * @param[in] event      Mask of the event bits to receive, within ::WISE_EVENT_MASK.
 * @param[in] evtHandler Function to call for each matching message.
 *
 * @retval WISE_SUCCESS Registered (or already registered).
 * @retval WISE_FAIL    Bad argument, or all ::WISE_MAX_EVENT_HANDLER slots used.
 */
int8_t wise_event_register_data_handler(uint8_t module, uint32_t event, wise_event_data_handler evtHandler);

/**
 * @brief Remove a registration made with the same (module, event, handler).
 *
 * Safe to call from inside a handler while events are being dispatched.
 *
 * @param[in] module     Module id used at registration.
 * @param[in] event      Mask used at registration (must match exactly).
 * @param[in] evtHandler Function used at registration.
 *
 * @retval WISE_SUCCESS Removed.
 * @retval WISE_FAIL    No such registration.
 */
int8_t wise_event_unregister_handler(uint8_t module, uint32_t event, wise_event_handler evtHandler);

/**
 * @brief Remove a registration made with wise_event_register_data_handler().
 *
 * @param[in] module     Module id used at registration.
 * @param[in] event      Mask used at registration (must match exactly).
 * @param[in] evtHandler Function used at registration.
 *
 * @retval WISE_SUCCESS Removed.
 * @retval WISE_FAIL    No such registration.
 */
int8_t wise_event_unregister_data_handler(uint8_t module, uint32_t event, wise_event_data_handler evtHandler);

/**
 * @brief Queue one message. ISR safe.
 *
 * @param[in] module Event module, 1..255.
 * @param[in] event  Exactly one bit within ::WISE_EVENT_MASK.
 * @param[in] pData  Payload handed to data handlers unchanged; may be NULL.
 *
 * @retval WISE_SUCCESS Queued.
 * @retval WISE_FAIL    @p event is not a single bit, or the queue is full
 *                      (the message is dropped and counted).
 */
int8_t wise_event_post_data(uint8_t module, uint32_t event, void *pData);

/**
 * @brief Queue one message without payload. ISR safe.
 *
 * Same as wise_event_post_data() with a NULL payload; a drop is counted but
 * not returned.
 *
 * @param[in] module Event module, 1..255.
 * @param[in] event  Exactly one bit within ::WISE_EVENT_MASK.
 */
void wise_event_post(uint8_t module, uint32_t event);

/* ------------------------------------------------------------------------- */
/*                                 scheduler                                 */
/*                                                                           */
/* Up to 8 one-shot or periodic callbacks run from the main loop. Times are   */
/* given in scheduler units of 100 us; use the macros below to convert.      */
/* ------------------------------------------------------------------------- */

/** Microseconds to scheduler units (100 us). */
#define US_TO_SCHLR_UNIT(u)                             ((u) / 100)
/** Milliseconds to scheduler units (100 us). */
#define MS_TO_SCHLR_UNIT(m)                             ((m) * 10)
/** Scheduler units (100 us) to microseconds. */
#define SCHLR_UNIT_TO_US(t)                             ((t) * 100)
/** Scheduler units (100 us) to milliseconds. */
#define SCHLR_UNIT_TO_MS(t)                             ((t) / 10)

/**
 * @brief Scheduler callback. Runs from wise_main_proc(), not from an interrupt.
 *
 * @param[in] pData The pointer given when the callback was armed.
 */
typedef void (*SCHEDULER_CALLBACK)(void *pData);

/** Kind of scheduler entry; informational, the add functions choose it. */
typedef enum {
    E_SCH_EVT_TYPE_ONCE       = 0, /**< Fires once, then the slot is freed. */
    E_SCH_EVT_TYPE_PERIODICAL = 1  /**< Fires every period until removed. */
} E_SCH_EVT_TYPE_T;

/**
 * @brief Reset the scheduler and its time base.
 *
 * Called by wise_init(); applications normally never call it.
 *
 * @retval WISE_SUCCESS Always.
 */
int8_t wise_schlr_init();

/**
 * @brief Arm a one-shot callback.
 *
 * @param[in] afterTick Delay in scheduler units (100 us), see MS_TO_SCHLR_UNIT();
 *                      must be at most 0xff000000.
 * @param[in] eventCb   Callback; must not be NULL.
 * @param[in] pData     Opaque pointer handed to @p eventCb.
 *
 * @return Slot index 0..7 for wise_schlr_remove(), or ::WISE_INVALID_INDEX when
 *         all slots are busy or an argument is invalid.
 */
int8_t wise_schlr_add_single(uint32_t afterTick, SCHEDULER_CALLBACK eventCb, void *pData);

/**
 * @brief Arm a periodic callback.
 *
 * The next due time is computed from the previous due time, not from when the
 * callback actually ran, so the period does not drift; a callback that takes
 * longer than the period is caught up on the following passes.
 *
 * @param[in] periodTick Period in scheduler units (100 us), see MS_TO_SCHLR_UNIT().
 * @param[in] eventCb    Callback; must not be NULL.
 * @param[in] pData      Opaque pointer handed to @p eventCb.
 *
 * @return Slot index 0..7 for wise_schlr_remove(), or ::WISE_INVALID_INDEX when
 *         all slots are busy or @p eventCb is NULL.
 */
int8_t wise_schlr_add_periodical(uint32_t periodTick, SCHEDULER_CALLBACK eventCb, void *pData);

/**
 * @brief Disarm a callback and free its slot.
 *
 * May be called from inside the callback itself. A one-shot slot is freed
 * automatically after it fires.
 *
 * @param[in] index Slot index returned by one of the add functions, 0..7.
 *
 * @retval WISE_SUCCESS Slot freed, or it was already free.
 * @retval WISE_FAIL    @p index is out of range (including ::WISE_INVALID_INDEX).
 */
int8_t wise_schlr_remove(int8_t index);

/**
 * @brief Time since boot in scheduler units (100 us).
 *
 * Derived from the system tick and kept across wise_system_sleep(). Wraps
 * after 2^32 units (about 119 hours); compare with time_diff().
 *
 * @return Time in 100 us units.
 */
uint32_t wise_get_tu();

/**
 * @brief Time since boot in milliseconds.
 *
 * @return Milliseconds; wraps after 2^32 ms.
 */
uint32_t wise_get_cur_ms();

/**
 * @brief Print a time stamp "[s.ffff] " to stdout, for log lines.
 *
 * @param[in] wiseTU Time in scheduler units, typically from wise_get_tu().
 */
void wise_log_time_info(uint32_t wiseTU);

/* ------------------------------------------------------------------------- */
/*                              critical section                             */
/* ------------------------------------------------------------------------- */

/** Declare the storage CORE_ENTER_CRITICAL() needs; put it with the local variables. */
#define WISE_DECLARE_CRITICAL                           CORE_DECLARE_IRQ_STATE
/** Disable interrupts, remembering the previous state. */
#define WISE_ENTER_CRITICAL                             CORE_ENTER_CRITICAL
/** Restore the interrupt state saved by WISE_ENTER_CRITICAL(). */
#define WISE_EXIT_CRITICAL                              CORE_EXIT_CRITICAL
/** Non-zero when executing in interrupt context. */
#define WISE_IS_IN_ISR                                  CORE_IS_IN_ISR

/* ------------------------------------------------------------------------- */
/*                                 debug I/O                                 */
/* ------------------------------------------------------------------------- */

/**
 * @brief Configure a set of GPIO pins as debug outputs, driven low.
 *
 * Meant for timing measurements with a logic analyser.
 *
 * @param[in] pinArray GPIO pin indices. Not copied; must stay valid while the
 *                     pins are in use.
 * @param[in] pinNum   Number of entries in @p pinArray. 0 or NULL does nothing.
 */
void wise_debug_io_init(uint8_t *pinArray, uint8_t pinNum);

/**
 * @brief Drive debug pin @p index high.
 *
 * @param[in] index Position in the array given to wise_debug_io_init();
 *                  out-of-range values are ignored.
 */
void wise_debug_io_high(uint8_t index);

/**
 * @brief Drive debug pin @p index low.
 *
 * @param[in] index Position in the array given to wise_debug_io_init();
 *                  out-of-range values are ignored.
 */
void wise_debug_io_low(uint8_t index);

/**
 * @brief Toggle debug pin @p index.
 *
 * @param[in] index Position in the array given to wise_debug_io_init();
 *                  out-of-range values are ignored.
 */
void wise_debug_io_toggle(uint8_t index);

#endif /* __WISE_H */
