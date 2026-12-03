#ifndef __ESL_DATA_STREAM_AP_H 
#define __ESL_DATA_STREAM_AP_H

#include <stdint.h>
#include "apteryx.h"

typedef int32_t (*ESL_DS_REQ_DATA_CALLBACK)(uint32_t targetAddr, uint16_t streamID, int32_t len);
typedef void (*ESL_DS_FINISH_CALLBACK)(uint32_t targetAddr, int8_t success);


int32_t esl_ds_ap_init();
int32_t esl_ds_ap_setup_stream(uint32_t targetAddr, int32_t length, uint16_t streamID, ESL_DS_REQ_DATA_CALLBACK fillDataCb, ESL_DS_FINISH_CALLBACK finishCb);
int32_t esl_ds_ap_stream_recv(uint8_t* pData, int32_t length);

#endif

