#ifndef __APTERYX_FRAME_QUEUE_H 
#define __APTERYX_FRAME_QUEUE_H

#include <stdint.h>

#include "apteryx_common.h"
#include "apteryx_mac_format.h"
#include "apteryx_mac.h"

typedef struct
{
    //uint32_t timeStamp;
    ST_FRAME_META_T frameMeta;
    uint8_t buffer[APTERYX_MAX_FRAME_LEN];
} ST_FRAME_T;

typedef struct
{
    uint8_t wIndex;
    uint8_t rIndex;
    uint8_t frameNum;
    const uint8_t maxFrameNum;
    ST_FRAME_T* frameBank;
} ST_APTERYX_FRAME_QUEUE_T;

#define FRAME_QUEUE(type)                   __frame_queue_##type
#define FRAME_QUEUE_REF(type)               (&__frame_queue_##type)
#define CREATE_FRAME_QUEUE(type, num)       ST_FRAME_T __frame_queue_buffer_##type[num];                        \
                                            ST_APTERYX_FRAME_QUEUE_T __frame_queue_##type =                     \
                                            {                                                                   \
                                                .wIndex = 0,                                                    \
                                                .rIndex = 0,                                                    \
                                                .frameNum = 0,                                                  \
                                                .maxFrameNum = num,                                             \
                                                __frame_queue_buffer_##type,                                    \
                                            };


void aptx_frame_queue_reset(ST_APTERYX_FRAME_QUEUE_T* queue);
int aptx_frame_queue_push(ST_APTERYX_FRAME_QUEUE_T* queue, uint8_t* pFrame, uint8_t frameLen, ST_FRAME_META_T meta);
int aptx_frame_queue_pop(ST_APTERYX_FRAME_QUEUE_T* queue, uint8_t* pFrame, ST_FRAME_META_T* meta);
uint8_t aptx_frame_queue_query(ST_APTERYX_FRAME_QUEUE_T* queue);

#endif
