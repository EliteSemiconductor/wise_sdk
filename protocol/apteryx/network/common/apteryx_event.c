#include "apteryx.h"

#define APTX_MAX_EVENT_QUEUE        8
#define APTX_MAX_EVENT_HANDLER      16

#define GET_EVENT_MODULE(e)         ((e >> APTX_EVENT_TYPE_SHIFT) & APTX_EVENT_TYPE_MASK)
#define GET_EVENT(e)                (e & APTX_EVENT_MASK)

typedef struct
{
    uint32_t events[APTX_MAX_EVENT_QUEUE];
    uint32_t eventParams[APTX_MAX_EVENT_QUEUE];
    uint8_t eventNum;
    uint8_t wIndex;
    uint8_t rIndex;
} ST_APTX_EVT_Q_T;

typedef struct
{
    uint32_t events;
    aptx_event_handler handler;
} ST_APTX_EVT_HANDLER_T;

static ST_APTX_EVT_Q_T aptxEvtQueue;
static ST_APTX_EVT_HANDLER_T aptxEvtHandler[APTX_MAX_EVENT_HANDLER];
static uint8_t aptxEvtHdrNum = 0;

/* The dispatch task runs only while events are queued: aptx_event_post()
 * activates it (from any context) and it idles itself once the queue is
 * empty, so an idle node is free to sleep. */
static int8_t aptxEvtTaskId = PLATFORM_INVALID_INDEX;

static void aptxEvtDispatch(uint32_t event, uint32_t param);
static void aptxEvtDump();

static void aptxEvtDump()
{
    int i;
    int startIdx = aptxEvtQueue.rIndex;
    
    PLATFORM_PRINTF("evtNum = %d\n", aptxEvtQueue.eventNum);
    for(i = 0; i < aptxEvtQueue.eventNum; i++)
    {
        PLATFORM_PRINTF("%08x\n", aptxEvtQueue.events[startIdx]);
        startIdx++;
        if(startIdx == APTX_MAX_EVENT_QUEUE)
            startIdx = 0;
    }
}

static void aptxEvtDispatch(uint32_t event, uint32_t param)
{
    int i;
    uint8_t module = GET_EVENT_MODULE(event);

    event = GET_EVENT(event);
    
    for(i = 0; i < aptxEvtHdrNum; i++)
    {
        if(!aptxEvtHandler[i].handler)
        {
            APTX_INFO("Bug: NULL event handler\n");
            continue;
        }
        
        if((GET_EVENT_MODULE(aptxEvtHandler[i].events) == module) && (event & GET_EVENT(aptxEvtHandler[i].events)))
        {
            (aptxEvtHandler[i].handler)(module, event, param);
        }
    }
}

static uint8_t valid_event(uint32_t event)
{
    int bits = 0;

    while(event)
    {
        if(event & 1)
            bits++;

        event = (event >> 1);
    }
    
    return ((bits == 1) ? 1 : 0);
}

#if 1
void aptxEventTask(void* pData)
{
    uint32_t event = aptxEvtQueue.events[aptxEvtQueue.rIndex];
    uint32_t param = aptxEvtQueue.eventParams[aptxEvtQueue.rIndex];

    if(aptxEvtQueue.eventNum > 0)
    {
        aptx_declare_critical;
        aptx_enter_critical();
        aptxEvtQueue.events[aptxEvtQueue.rIndex] = 0;
        aptxEvtQueue.eventParams[aptxEvtQueue.rIndex] = 0;
        aptxEvtQueue.rIndex++;
        if(aptxEvtQueue.rIndex == APTX_MAX_EVENT_QUEUE)
            aptxEvtQueue.rIndex = 0;
        aptxEvtQueue.eventNum--;
        aptx_exit_critical();

        aptxEvtDispatch(event, param);
    }

    if(aptxEvtQueue.eventNum == 0)
    {
        /* Idle first, then re-check: a post that lands in between has
         * already re-activated the task. */
        platform_task_set_idle(aptxEvtTaskId);
        if(aptxEvtQueue.eventNum != 0)
            platform_task_set_active(aptxEvtTaskId);
    }
}
#else
void aptx_event_main_proc()
{
    while(aptxEvtQueue.eventNum > 0)
    {
        uint32_t event = aptxEvtQueue.events[aptxEvtQueue.rIndex];
        uint32_t param = aptxEvtQueue.eventParams[aptxEvtQueue.rIndex];

        aptx_declare_critical;
        aptx_enter_critical();
        aptxEvtQueue.events[aptxEvtQueue.rIndex] = 0;
        aptxEvtQueue.eventParams[aptxEvtQueue.rIndex] = 0;
        aptxEvtQueue.rIndex++;
        if(aptxEvtQueue.rIndex == APTX_MAX_EVENT_QUEUE)
            aptxEvtQueue.rIndex = 0;
        aptxEvtQueue.eventNum--;
        aptx_exit_critical();

        aptxEvtDispatch(event, param);
    }
}
#endif

void aptx_event_init()
{
    int8_t taskId = PLATFORM_INVALID_INDEX;
    
    memset(&aptxEvtQueue, 0, sizeof(aptxEvtQueue));
    memset((void*)aptxEvtHandler, 0, sizeof(aptxEvtHandler));
    aptxEvtHdrNum = 0;

    taskId = platform_task_create(aptxEventTask, NULL, "aptxEvt", E_PLATFORM_TASK_PRI_HIGH);
    aptxEvtTaskId = taskId;
    if(taskId != PLATFORM_INVALID_INDEX)
    {
        platform_task_set_idle(taskId); /* activated by the first post */
    }
}

void aptx_event_post(uint8_t module, uint32_t event, uint32_t param)
{
    if(aptxEvtQueue.eventNum >= APTX_MAX_EVENT_QUEUE)
    {
        APTX_INFO("event queue full, drop event %d-%x\n", module, event);
        aptxEvtDump();
        return;
    }

    if(!valid_event(event))
    {
        APTX_INFO("Invalid event %08x\n", event);
        return;
    }
    
    aptxEvtQueue.events[aptxEvtQueue.wIndex] = APTX_PACK_EVENT(module, event);
    aptxEvtQueue.eventParams[aptxEvtQueue.wIndex] = param;

    aptx_declare_critical;
    aptx_enter_critical();
    aptxEvtQueue.wIndex++;
    if(aptxEvtQueue.wIndex == APTX_MAX_EVENT_QUEUE)
        aptxEvtQueue.wIndex = 0;
    aptxEvtQueue.eventNum++;
    aptx_exit_critical();

    platform_task_set_active(aptxEvtTaskId);
}

int8_t aptx_event_register_handler(uint8_t module, uint32_t event, aptx_event_handler evtHandler)
{
    if(!module || !event || !evtHandler)
        return APTX_ERR;

    if(aptxEvtHdrNum >= APTX_MAX_EVENT_HANDLER)
    {
        APTX_INFO("event handler full, enlarge APTX_MAX_EVENT_HANDLER\n");
        return APTX_ERR;
    }
    
    aptxEvtHandler[aptxEvtHdrNum].events = APTX_PACK_EVENT(module, event);
    aptxEvtHandler[aptxEvtHdrNum].handler = evtHandler;
    aptxEvtHdrNum++;
    
    return APTX_NO_ERR;
}

