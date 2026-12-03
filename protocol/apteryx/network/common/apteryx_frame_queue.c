#include <stdint.h>
#include <stdlib.h>

#include "apteryx_frame_queue.h"

void aptx_frame_queue_reset(ST_APTERYX_FRAME_QUEUE_T* queue)
{
    queue->rIndex = 0;
    queue->wIndex = 0;
    queue->frameNum = 0;

    memset(queue->frameBank, 0, sizeof(ST_FRAME_T) * queue->maxFrameNum);
    
    //APTX_DEBUG("queue reset %p buffer=%x\n", queue, sizeof(ST_FRAME_T) * queue->maxFrameNum);
}

int aptx_frame_queue_push(ST_APTERYX_FRAME_QUEUE_T* queue, uint8_t* pFrame, uint8_t frameLen, ST_FRAME_META_T meta)
{
    if(queue->frameNum < queue->maxFrameNum)
    {
        ST_FRAME_T* pSlot = &queue->frameBank[queue->wIndex];

        aptx_declare_critical;
        
        if((queue->frameNum != 0) && (queue->wIndex == queue->rIndex))
            APTX_DEBUG("aptx_frame_queue_push bug!!");
            
        memset(pSlot->buffer, 0, APTERYX_MAX_FRAME_LEN);
        memcpy(pSlot->buffer, pFrame, frameLen);
        
        //pSlot->timeStamp = timeStamp;
        memcpy(&pSlot->frameMeta, &meta, sizeof(ST_FRAME_META_T));
        pSlot->frameMeta.frameLen = frameLen;

        if(!aptx_is_in_isr())
            aptx_enter_critical();
        
        queue->frameNum++;
        queue->wIndex++;
        if(queue->wIndex == queue->maxFrameNum)
            queue->wIndex = 0;

        if(!aptx_is_in_isr())
            aptx_exit_critical();
        
        return APTX_NO_ERR;
    }
    else
    {
        APTX_DEBUG("FQ OVF %p\n", queue);
        return APTX_ERR;
    }
}

int aptx_frame_queue_pop(ST_APTERYX_FRAME_QUEUE_T* queue, uint8_t* pFrame, ST_FRAME_META_T* meta)
{
    if(queue->frameNum > 0)
    {
        ST_FRAME_T* pSlot = &queue->frameBank[queue->rIndex];

        aptx_declare_critical;
        
        memcpy(pFrame, pSlot->buffer, APTERYX_MAX_FRAME_LEN);
        
        //*timeStamp = pSlot->timeStamp;
        if(meta)
            memcpy(meta, &pSlot->frameMeta, sizeof(ST_FRAME_META_T));

        if(!aptx_is_in_isr())
            aptx_enter_critical();

        queue->frameNum--;
        queue->rIndex++;
        if(queue->rIndex == queue->maxFrameNum)
            queue->rIndex = 0;

        if(!aptx_is_in_isr())
            aptx_exit_critical();

        return APTX_NO_ERR;
    }
    else
        return APTX_ERR;
}

uint8_t aptx_frame_queue_query(ST_APTERYX_FRAME_QUEUE_T* queue)
{
    return queue->frameNum;
}

