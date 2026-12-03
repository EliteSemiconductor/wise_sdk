/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/*
 * Event message queue.
 *
 * Producers (usually ISRs) post (module, event bit, payload) messages; the
 * main loop drains them in order and hands each one to every handler whose
 * (module, mask) matches. Every post is queued as its own message - there is
 * no coalescing - so N posts produce N dispatches, in post order.
 *
 * Handlers come in two kinds that coexist in one table: the original
 * wise_event_handler(module, event) and the payload-aware
 * wise_event_data_handler(module, event, pData). wise_event_post() keeps its
 * original signature (payload NULL) so existing callers and prebuilt
 * libraries stay source and binary compatible.
 */

#include "es_platform_components.h"
#if MIDDLEWARE_WISE_SYSTEM
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wise_core.h"
#include "wise.h"

#define GET_EVENT_MODULE(e) ((e >> WISE_EVENT_TYPE_SHIFT) & WISE_EVENT_TYPE_MASK)
#define GET_EVENT(e) (e & WISE_EVENT_MASK)

typedef struct {
    uint32_t event; /* PACK_EVENT(module, bit) */
    void *pData;    /* producer-owned payload, NULL for wise_event_post() */
} ST_WISE_EVT_MSG_T;

typedef struct {
    ST_WISE_EVT_MSG_T msgs[WISE_MAX_EVENT_QUEUE];
    uint8_t eventNum;
    uint8_t wIndex;
    uint8_t rIndex;
} ST_WISE_EVT_Q_T;

typedef struct {
    uint32_t events;                     /* PACK_EVENT(module, mask); 0 = free slot */
    wise_event_handler handler;          /* no-payload handler, or NULL */
    wise_event_data_handler dataHandler; /* payload handler, or NULL */
} ST_WISE_EVT_HANDLER_T;

static ST_WISE_EVT_Q_T stEvtQueue;
static ST_WISE_EVT_HANDLER_T stEvtHandlers[WISE_MAX_EVENT_HANDLER];

/* Posting runs in ISR context, where printing is not safe. Faults are only
   counted there and reported from _wise_process_event() instead. */
static uint32_t evtDropNum    = 0;
static uint32_t evtLastDrop   = 0;
static uint32_t evtInvalidNum = 0;

void _wise_process_event();
uint8_t _wise_get_evt_num();

static void dispatchEvent(uint32_t event, void *pData)
{
    int i;
    uint8_t module = GET_EVENT_MODULE(event);

    event = GET_EVENT(event);

    /* Walk every slot rather than a live count: a handler may unregister
       (itself or another) while this loop runs, which only clears a slot. */
    for (i = 0; i < WISE_MAX_EVENT_HANDLER; i++) {
        ST_WISE_EVT_HANDLER_T *h = &stEvtHandlers[i];

        if (0 == h->events) {
            continue;
        }

        if ((GET_EVENT_MODULE(h->events) == module) && (event & GET_EVENT(h->events))) {
            if (h->dataHandler) {
                (h->dataHandler)(module, event, pData);
            } else if (h->handler) {
                (h->handler)(module, event);
            }
        }
    }
}

/* An event must be exactly one bit. */
static inline uint8_t evtValid(uint32_t event)
{
    return ((event != 0) && ((event & (event - 1)) == 0)) ? 1 : 0;
}

void wise_event_init()
{
    memset(&stEvtQueue, 0, sizeof(stEvtQueue));
    memset((void *)stEvtHandlers, 0, sizeof(stEvtHandlers));
}

uint8_t _wise_get_evt_num()
{
    return stEvtQueue.eventNum;
}

static void reportPostFaults()
{
    static uint32_t reportedDrop    = 0;
    static uint32_t reportedInvalid = 0;
    unsigned long dropNum           = evtDropNum;
    unsigned long lastDrop          = evtLastDrop;
    unsigned long invalidNum        = evtInvalidNum;

    if (dropNum != reportedDrop) {
        debug_print("EVT_Q drop %lu last %08lx\n", dropNum, lastDrop);
        reportedDrop = dropNum;
    }

    if (invalidNum != reportedInvalid) {
        debug_print("EVT_E invalid %lu\n", invalidNum);
        reportedInvalid = invalidNum;
    }
}

void _wise_process_event()
{
    uint8_t pending;

    reportPostFaults();

    /* Drain only what was pending on entry. Messages posted by a handler wait
       for the next main-loop pass, so a handler that re-posts its own event
       cannot starve the tasks and the scheduler. */
    pending = stEvtQueue.eventNum;

    while (pending > 0) {
        ST_WISE_EVT_MSG_T msg;

        CORE_DECLARE_IRQ_STATE;
        CORE_ENTER_CRITICAL();

        msg                                      = stEvtQueue.msgs[stEvtQueue.rIndex];
        stEvtQueue.msgs[stEvtQueue.rIndex].event = 0;
        stEvtQueue.msgs[stEvtQueue.rIndex].pData = NULL;
        stEvtQueue.rIndex++;
        if (stEvtQueue.rIndex == WISE_MAX_EVENT_QUEUE) {
            stEvtQueue.rIndex = 0;
        }
        stEvtQueue.eventNum--;
        CORE_EXIT_CRITICAL();

        pending--;

        dispatchEvent(msg.event, msg.pData);
    }
}

int8_t wise_event_post_data(uint8_t module, uint32_t event, void *pData)
{
    uint32_t newEvt = PACK_EVENT(module, event);
    int8_t status   = WISE_SUCCESS;

    CORE_DECLARE_IRQ_STATE;
    CORE_ENTER_CRITICAL();

    if (!evtValid(event)) {
        evtInvalidNum++;
        status = WISE_FAIL;
        goto finish;
    }

    /* The full check must stay inside the critical section: a higher-priority
       ISR posting between the check and the write would overrun the queue. */
    if (stEvtQueue.eventNum >= WISE_MAX_EVENT_QUEUE) {
        evtDropNum++;
        evtLastDrop = newEvt;
        status      = WISE_FAIL;
        goto finish;
    }

    stEvtQueue.msgs[stEvtQueue.wIndex].event = newEvt;
    stEvtQueue.msgs[stEvtQueue.wIndex].pData = pData;
    stEvtQueue.wIndex++;
    if (stEvtQueue.wIndex == WISE_MAX_EVENT_QUEUE) {
        stEvtQueue.wIndex = 0;
    }
    stEvtQueue.eventNum++;

finish:
    CORE_EXIT_CRITICAL();

    return status;
}

void wise_event_post(uint8_t module, uint32_t event)
{
    (void)wise_event_post_data(module, event, NULL);
}

static int8_t registerSlot(uint8_t module, uint32_t event, wise_event_handler handler, wise_event_data_handler dataHandler)
{
    uint32_t packed = PACK_EVENT(module, event);
    int i;
    int freeIdx = WISE_INVALID_INDEX;

    if (!module || !event || (!handler && !dataHandler)) {
        return WISE_FAIL;
    }

    for (i = 0; i < WISE_MAX_EVENT_HANDLER; i++) {
        ST_WISE_EVT_HANDLER_T *h = &stEvtHandlers[i];

        if (0 == h->events) {
            if (WISE_INVALID_INDEX == freeIdx) {
                freeIdx = i;
            }
            continue;
        }

        /* Same (module, mask, function) already registered: do not add a
           second slot, otherwise a re-initialised module gets every event
           twice. */
        if ((h->events == packed) && (h->handler == handler) && (h->dataHandler == dataHandler)) {
            return WISE_SUCCESS;
        }
    }

    if (WISE_INVALID_INDEX == freeIdx) {
        debug_print("EVT_H full\n");
        return WISE_FAIL;
    }

    stEvtHandlers[freeIdx].events      = packed;
    stEvtHandlers[freeIdx].handler     = handler;
    stEvtHandlers[freeIdx].dataHandler = dataHandler;

    return WISE_SUCCESS;
}

static int8_t unregisterSlot(uint8_t module, uint32_t event, wise_event_handler handler, wise_event_data_handler dataHandler)
{
    uint32_t packed = PACK_EVENT(module, event);
    int i;

    for (i = 0; i < WISE_MAX_EVENT_HANDLER; i++) {
        ST_WISE_EVT_HANDLER_T *h = &stEvtHandlers[i];

        if ((h->events == packed) && (h->handler == handler) && (h->dataHandler == dataHandler)) {
            /* Only the slot is cleared, never compacted, so this is safe
               from inside a handler during dispatch. */
            memset(h, 0, sizeof(*h));
            return WISE_SUCCESS;
        }
    }

    return WISE_FAIL;
}

int8_t wise_event_register_handler(uint8_t module, uint32_t event, wise_event_handler evtHandler)
{
    return registerSlot(module, event, evtHandler, NULL);
}

int8_t wise_event_register_data_handler(uint8_t module, uint32_t event, wise_event_data_handler evtHandler)
{
    return registerSlot(module, event, NULL, evtHandler);
}

int8_t wise_event_unregister_handler(uint8_t module, uint32_t event, wise_event_handler evtHandler)
{
    return unregisterSlot(module, event, evtHandler, NULL);
}

int8_t wise_event_unregister_data_handler(uint8_t module, uint32_t event, wise_event_data_handler evtHandler)
{
    return unregisterSlot(module, event, NULL, evtHandler);
}

#endif /* MIDDLEWARE_WISE_SYSTEM*/
