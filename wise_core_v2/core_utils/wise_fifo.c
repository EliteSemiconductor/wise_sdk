/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

#include <stdio.h>
#include <stdlib.h>

#include "wise_core.h"
#include "util.h"
#include "wise_fifo.h"
#include "util_debug_log.h"

#define MAX_FIFO_NUM 8

typedef struct {
    uint8_t *buffer;
    uint16_t bufLen;
    uint16_t wPos;
    uint16_t rPos;
    uint16_t dataLen;
} ST_WISE_FIFO_T;

uint8_t fifoNum                               = 0;
static ST_WISE_FIFO_T *fifoBank[MAX_FIFO_NUM] = {0};

int8_t wise_fifo_check_empty()
{
    int i;

    if (fifoNum) {
        for (i = 0; i < fifoNum; i++) {
            if ((fifoBank[i]) && (fifoBank[i]->dataLen > 0)) {
                return 0;
            }
        }
    }

    return 1;
}

WISE_FIFO_REF wise_fifo_create(uint8_t *buffer, uint16_t bufLen)
{
    ST_WISE_FIFO_T *fifoHandle =
        (ST_WISE_FIFO_T *)malloc(sizeof(ST_WISE_FIFO_T));

    if (!fifoHandle) {
        WISE_LOG_ERR("Failed to allocate FIFO handle\n");
        return NULL;
    }

    memset(fifoHandle, 0, sizeof(ST_WISE_FIFO_T));

    fifoHandle->buffer = buffer;
    fifoHandle->bufLen = bufLen;

    if (fifoNum < MAX_FIFO_NUM) {
        fifoBank[fifoNum] = fifoHandle;
        fifoNum++;
    } else {
        WISE_LOG_ERR("WARNING!! fifo bank overflow\n");
    }

    return fifoHandle;
}

void wise_fifo_reset(WISE_FIFO_REF fifoRef)
{
    ST_WISE_FIFO_T *fifo = (ST_WISE_FIFO_T *)fifoRef;

    CORE_DECLARE_IRQ_STATE;
    CORE_ENTER_CRITICAL();

    fifo->wPos    = 0;
    fifo->rPos    = 0;
    fifo->dataLen = 0;
    memset(fifo->buffer, 0, fifo->bufLen);

    CORE_EXIT_CRITICAL();
}

int8_t wise_fifo_push_char(WISE_FIFO_REF fifoRef, uint8_t inputC)
{
    ST_WISE_FIFO_T *fifo = (ST_WISE_FIFO_T *)fifoRef;
    int8_t result        = WISE_FAIL;
    CORE_DECLARE_IRQ_STATE;

    if (!CORE_IS_IN_ISR()) {
        CORE_ENTER_CRITICAL();
    }

    if (fifo->dataLen < fifo->bufLen) {
        fifo->buffer[fifo->wPos] = inputC;
        fifo->wPos++;
        if (fifo->wPos == fifo->bufLen) {
            fifo->wPos = 0;
        }
        fifo->dataLen++;

        result = WISE_SUCCESS;
    }
    
    if (!CORE_IS_IN_ISR()) {
        CORE_EXIT_CRITICAL();
    }

    return result;
}

int8_t wise_fifo_pop_char(WISE_FIFO_REF fifoRef, uint8_t *c)
{
    ST_WISE_FIFO_T *fifo = (ST_WISE_FIFO_T *)fifoRef;
    int8_t result        = WISE_FAIL;

    if (fifo->dataLen > 0) {
        CORE_DECLARE_IRQ_STATE;

        if (!CORE_IS_IN_ISR()) {
            CORE_ENTER_CRITICAL();
        }

        *c = fifo->buffer[fifo->rPos];
        fifo->rPos++;
        if (fifo->rPos == fifo->bufLen) {
            fifo->rPos = 0;
        }
        fifo->dataLen--;

        if (!CORE_IS_IN_ISR()) {
            CORE_EXIT_CRITICAL();
        }

        result = WISE_SUCCESS;
    }

    return result;
}

int8_t wise_fifo_push_char_no_crit(WISE_FIFO_REF fifoRef, uint8_t inputC)
{
    ST_WISE_FIFO_T *fifo = (ST_WISE_FIFO_T *)fifoRef;
    int8_t result        = WISE_FAIL;
    
    if (fifo->dataLen < fifo->bufLen) {
        fifo->buffer[fifo->wPos] = inputC;
        fifo->wPos++;
        if (fifo->wPos == fifo->bufLen) {
            fifo->wPos = 0;
        }
        fifo->dataLen++;

        result = WISE_SUCCESS;
    }
    
    return result;
}

int8_t wise_fifo_pop_char_no_crit(WISE_FIFO_REF fifoRef, uint8_t *c)
{
    ST_WISE_FIFO_T *fifo = (ST_WISE_FIFO_T *)fifoRef;
    int8_t result        = WISE_FAIL;

    if (fifo->dataLen > 0) 
    {
        *c = fifo->buffer[fifo->rPos];
        fifo->rPos++;
        if (fifo->rPos == fifo->bufLen) {
            fifo->rPos = 0;
        }
        fifo->dataLen--;

        result = WISE_SUCCESS;
    }

    return result;
}

/* The bulk push / pop hold the critical section in an ISR too: ISRs can nest
 * once an IRQ priority is raised (the ER8130 AP raises UART0), and the
 * enter / exit pair saves and restores PRIMASK, so nesting it is safe. */
uint16_t wise_fifo_push(WISE_FIFO_REF fifoRef, uint8_t *buf, uint16_t len)
{
    ST_WISE_FIFO_T *fifo = (ST_WISE_FIFO_T *)fifoRef;
    uint16_t first       = 0;
    CORE_DECLARE_IRQ_STATE;

    CORE_ENTER_CRITICAL();

    if (len > (fifo->bufLen - fifo->dataLen)) {
        len = fifo->bufLen - fifo->dataLen;
    }

    first = fifo->bufLen - fifo->wPos; /* room up to the end of the buffer */
    if (first > len) {
        first = len;
    }

    memcpy(&fifo->buffer[fifo->wPos], buf, first);
    if (len > first) {
        memcpy(&fifo->buffer[0], &buf[first], len - first);
    }

    fifo->wPos += len;
    if (fifo->wPos >= fifo->bufLen) {
        fifo->wPos = fifo->wPos - fifo->bufLen;
    }
    fifo->dataLen += len;

    CORE_EXIT_CRITICAL();

    return len;
}

uint16_t wise_fifo_pop(WISE_FIFO_REF fifoRef, uint8_t *buf, uint16_t len)
{
    ST_WISE_FIFO_T *fifo = (ST_WISE_FIFO_T *)fifoRef;
    uint16_t first       = 0;
    CORE_DECLARE_IRQ_STATE;

    CORE_ENTER_CRITICAL();

    if (len > fifo->dataLen) {
        len = fifo->dataLen;
    }

    first = fifo->bufLen - fifo->rPos; /* data up to the end of the buffer */
    if (first > len) {
        first = len;
    }

    memcpy(buf, &fifo->buffer[fifo->rPos], first);
    if (len > first) {
        memcpy(&buf[first], &fifo->buffer[0], len - first);
    }

    fifo->rPos += len;
    if (fifo->rPos >= fifo->bufLen) {
        fifo->rPos = fifo->rPos - fifo->bufLen;
    }
    fifo->dataLen -= len;

    CORE_EXIT_CRITICAL();

    return len;
}

int16_t wise_fifo_get_data_len(WISE_FIFO_REF fifoH)
{
    return ((ST_WISE_FIFO_T *)fifoH)->dataLen;
}
