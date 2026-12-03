#ifndef __APTERYX_EVENT_H 
#define __APTERYX_EVENT_H

#include "stdint.h"
#include "apteryx_event_define.h"

//APTERYX event fields
// [24:31]  1-byte event module
// [0:23]   1-bit event flag

#define APTX_EVENT_TYPE_MASK            0xff
#define APTX_EVENT_TYPE_SHIFT           24

#define APTX_EVENT_MASK                 0x00ffffff

#define APTX_PACK_EVENT(m, e)                (((m & APTX_EVENT_TYPE_MASK) << APTX_EVENT_TYPE_SHIFT) | (e & APTX_EVENT_MASK))

typedef void (*aptx_event_handler)(uint8_t module, uint32_t event, uint32_t param);

//API
void aptx_event_init();
int8_t aptx_event_register_handler(uint8_t module, uint32_t event, aptx_event_handler evtHandler); //should be called in init stage
void aptx_event_post(uint8_t module, uint32_t event, uint32_t param);


void aptx_event_main_proc(); //put in main loop


#endif
