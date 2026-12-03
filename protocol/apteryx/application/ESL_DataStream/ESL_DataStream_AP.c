#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apteryx.h"

#define ESL_MAX_AP_DATA_STREAM_NUM          40

typedef enum
{
    E_DS_STATE_IDLE = 0,
    E_DS_STATE_REQUESTING,
    E_DS_STATE_READY,
    E_DS_STATE_DOWNLINK,
    E_DS_STATE_FINISH,
    E_DS_STATE_ABORTED,
} E_DS_STATE_T;

typedef struct
{
    uint32_t targetAddr;
    int32_t dataLength;
    int32_t bufferStart;
    int32_t dataResidue;
    int32_t bufferWPos;
    uint16_t streamID;
    E_DS_STATE_T state;
    
    ESL_DS_REQ_DATA_CALLBACK fillDataCb;
    ESL_DS_FINISH_CALLBACK finishCb;
} ST_DATA_STREAM_T;

static uint8_t dsBuffer[ESL_AP_DATA_STREAM_BUFFER_SIZE];
static uint32_t dsBufferWIndex = 0;
static uint32_t dsBufferResidue = ESL_AP_DATA_STREAM_BUFFER_SIZE;
static ST_LINK_LIST_T* dataStreamList = NULL;
static uint8_t streamCounter = 0;
static ST_DATA_STREAM_T* receivingStream = NULL;

static uint8_t filterProcDeviceAddr(ST_LINK_NODE_T* pNode, void* filterParam);
static uint8_t filterProcListTail(ST_LINK_NODE_T* pNode, void* filterParam);
static uint8_t filterProcIdleState(ST_LINK_NODE_T* pNode, void* filterParam);
static void writeDSData(int32_t wPos, int32_t length, uint8_t* data);
static void readDSData(int32_t rPos, int32_t length, uint8_t* buffer);
static void checkFinishStream();
static void esl_ds_proc(void* pdata);


int32_t esl_ds_ap_init()
{
    int32_t taskId;
    
    memset(dsBuffer, 0, sizeof(dsBuffer));

    receivingStream = NULL;
    streamCounter = 0;

    taskId = platform_task_create(esl_ds_proc, NULL, "esl_ds", E_PLATFORM_TASK_PRI_NORMAL);
    if(taskId != PLATFORM_INVALID_INDEX)
        platform_task_set_active(taskId);
    
    return APTX_NO_ERR;
}

uint8_t filterProcDeviceAddr(ST_LINK_NODE_T* pNode, void* filterParam)
{
    ST_DATA_STREAM_T* pStream = NULL;
    uint32_t devAddr = *((uint32_t*)filterParam);
    
    if(!pNode)
        return 0;

    pStream = (ST_DATA_STREAM_T*)pNode->data;
    if(pStream->targetAddr == devAddr)
        return 1;
    
    return 0;
}

static uint8_t filterProcListTail(ST_LINK_NODE_T* pNode, void* filterParam)
{
    if(!pNode)
        return 0;

    if(pNode->next == NULL)
        return 1;

    return 0;
}

static uint8_t filterProcIdleState(ST_LINK_NODE_T* pNode, void* filterParam)
{
    ST_DATA_STREAM_T* pStream = NULL;
    
    if(!pNode)
        return 0;
    
    pStream = (ST_DATA_STREAM_T*)pNode->data;
    if(pStream->state == E_DS_STATE_IDLE)
    {
        return 1;
    }
    
    return 0;
}


static void writeDSData(int32_t wPos, int32_t length, uint8_t* data)
{
    uint8_t* dataPtr = data;
    int32_t writeLen = 0;

    if((wPos + length) < ESL_AP_DATA_STREAM_BUFFER_SIZE)
        memcpy(&dsBuffer[wPos], data, length);
    else
    {
        writeLen = ESL_AP_DATA_STREAM_BUFFER_SIZE - wPos;
        memcpy(&dsBuffer[wPos], dataPtr, writeLen);

        dataPtr += writeLen;
        writeLen = length - writeLen;
        memcpy(&dsBuffer[0], dataPtr, writeLen);
    }
}

static void readDSData(int32_t rPos, int32_t length, uint8_t* buffer)
{
    uint8_t* dataPtr = buffer;
    int32_t readLen = 0;
    
    if((rPos + length) < ESL_AP_DATA_STREAM_BUFFER_SIZE)
        memcpy(buffer, &dsBuffer[rPos], length);
    else
    {
        readLen = ESL_AP_DATA_STREAM_BUFFER_SIZE - rPos;
        memcpy(dataPtr, &dsBuffer[rPos], readLen);

        dataPtr += readLen;
        readLen = length - readLen;
        memcpy(dataPtr, &dsBuffer[0], readLen);
    }
}

int32_t esl_ds_ap_stream_recv(uint8_t* pData, int32_t length)
{
// cmd format: targetAddr(4) + totalLen(4) + streamID(2) + totalSeg(2) + segIndex(2)
#define DS_SEG_HEADER_LEN       14
    
    uint32_t deviceAddr = 0;
    int32_t totalLen = 0;
    uint16_t totalSegNum = 0, segIndex = 0;
    uint16_t streamID = 0;
    uint8_t* pSegPtr = pData;
    ST_LINK_NODE_T* pNode = NULL;
    int32_t segDataLen = length - DS_SEG_HEADER_LEN;

    deviceAddr = LOAD_BE_32(pSegPtr);
    pSegPtr += 4;
    totalLen = LOAD_BE_32(pSegPtr);
    pSegPtr += 4;
    streamID = LOAD_BE_16(pSegPtr);
    pSegPtr += 2;
    totalSegNum = LOAD_BE_16(pSegPtr);
    pSegPtr += 2;
    segIndex = LOAD_BE_16(pSegPtr);
    pSegPtr += 2;
    
    //APTX_DEBUG("DS %08X %d-%d\n", deviceAddr, totalSegNum, segIndex);

    if((!receivingStream) || (receivingStream && (receivingStream->targetAddr != deviceAddr)))
    {
        APTX_DEBUG("BUG!! invalid working stream\n");
        return APTX_ERR;
    }

    writeDSData(receivingStream->bufferWPos, segDataLen, pSegPtr);

    receivingStream->bufferWPos += segDataLen;
    if(receivingStream->bufferWPos >= ESL_AP_DATA_STREAM_BUFFER_SIZE)
        receivingStream->bufferWPos -= ESL_AP_DATA_STREAM_BUFFER_SIZE;

    receivingStream->dataResidue -= segDataLen;
    if(receivingStream->dataResidue == 0)
    {
        receivingStream->state = E_DS_STATE_READY;
        
        APTX_DEBUG("ESL DS finish %08X %d\n", deviceAddr, receivingStream->streamID);
        //PLATFORM_DUMP_BUFFER(&dsBuffer[receivingStream->bufferStart], receivingStream->dataLength, 0);
    }
    else if(receivingStream->dataResidue < 0)
    {
        APTX_DEBUG("ESL DS overflow %08X\n", deviceAddr);
        return APTX_ERR;
    }
    
    return APTX_NO_ERR;
}



int32_t esl_ds_ap_setup_stream(uint32_t targetAddr, int32_t length, uint16_t streamID, ESL_DS_REQ_DATA_CALLBACK fillDataCb, ESL_DS_FINISH_CALLBACK finishCb)
{
    ST_DATA_STREAM_T* newStream = NULL;
    ST_LINK_NODE_T* newNode = NULL;
    ST_LINK_NODE_T* pTailNode = NULL;

    if((length > dsBufferResidue) || (streamCounter >= ESL_MAX_AP_DATA_STREAM_NUM))
    {
        APTX_DEBUG("ds buffer not enough\n");
        return APTX_ERR;
    }
    
    newStream = (ST_DATA_STREAM_T*)malloc(sizeof(ST_DATA_STREAM_T));
    if(!newStream)
        return APTX_ERR;
    
    memset(newStream, 0, sizeof(ST_DATA_STREAM_T));

    newStream->targetAddr = targetAddr;
    newStream->dataLength = length;
    newStream->dataResidue = length;
    newStream->fillDataCb = fillDataCb;
    newStream->finishCb = finishCb;
    newStream->state = E_DS_STATE_IDLE;
    newStream->streamID = streamID;
    
    newStream->bufferStart = dsBufferWIndex;
    newStream->bufferWPos = newStream->bufferStart;

    APTX_DEBUG("ESL DS setup %08X (%d-%d) ID=%d\n", targetAddr, newStream->bufferStart, newStream->dataLength, streamID);
    
    dsBufferResidue -= length;
    dsBufferWIndex += length;
    if(dsBufferWIndex >= ESL_AP_DATA_STREAM_BUFFER_SIZE)
        dsBufferWIndex -= ESL_AP_DATA_STREAM_BUFFER_SIZE;
    
    if(LIST_NO_ERR != link_list_add_data(&dataStreamList, newStream))
    {
        APTX_DEBUG("[DS] failed to add stream\n");
        free(newStream);
        
        return APTX_ERR;
    }
    
    streamCounter++;
    
    //debug_link_list(&dataStreamList);
    
    return APTX_NO_ERR;
}

int nwkStreamFeeder(uint32_t addr, uint8_t* buffer, uint8_t maxLen, uint8_t* fillLen)
{
    ST_LINK_NODE_T* pNode = link_list_search_first(&dataStreamList, filterProcDeviceAddr, &addr);
    ST_DATA_STREAM_T* pStream = NULL;
    int32_t readLen = 0;
    
    if(!pNode)
    {
        APTX_DEBUG("Invalid fill request %08X\n", addr);
        return -1;
    }

    pStream = (ST_DATA_STREAM_T*)pNode->data;
    
    if(!buffer)
    {
        if(maxLen == 0xff)
        {
            APTX_DEBUG("Nwk stream %08X %d aborted\n", addr, pStream->streamID);
            pStream->state = E_DS_STATE_ABORTED;
        }
        else
        {
            APTX_DEBUG("Nwk stream %08X %d finished\n", addr, pStream->streamID);
            pStream->state = E_DS_STATE_FINISH;
        }
        
        return 0;
    }

    readLen = ((int32_t)maxLen > pStream->dataResidue) ? (uint8_t)pStream->dataResidue : maxLen;
    readDSData(pStream->bufferWPos, readLen, buffer);

    pStream->bufferWPos += readLen;
    if(pStream->bufferWPos >= ESL_AP_DATA_STREAM_BUFFER_SIZE)
        pStream->bufferWPos -= ESL_AP_DATA_STREAM_BUFFER_SIZE;
    pStream->dataResidue -= readLen;
    *fillLen = (uint8_t)readLen;
    
    return 1;
}

static void checkFinishStream()
{
    ST_LINK_NODE_T* pNode = dataStreamList;
    ST_DATA_STREAM_T* pStream = NULL;
    
    while(pNode)
    {
        pStream = (ST_DATA_STREAM_T*)pNode->data;
        if(!pStream)
        {
            APTX_DEBUG("BUG!! empty node\n");
        }
        else
        {
            if((pStream->state == E_DS_STATE_FINISH) || (pStream->state == E_DS_STATE_ABORTED))
            {
                ST_LINK_NODE_T* pTemp = pNode;

                APTX_DEBUG("ESL DS send fin %08X %d\n", pStream->targetAddr, pStream->streamID);
                if(pStream->state == E_DS_STATE_FINISH)
                    esl_ap_finish_stream(pStream->targetAddr, pStream->streamID, 1);
                else
                    esl_ap_finish_stream(pStream->targetAddr, pStream->streamID, 0);
                
                dsBufferResidue += pStream->dataLength;
                streamCounter--;
                
                free(pStream);
                pNode = pNode->next;
                
                link_list_remove_node(&dataStreamList, pTemp);
                
                //APTX_DEBUG("Finish %p\n", pTemp);
                //debug_link_list(&dataStreamList);
            }
            else
                pNode = pNode->next;
        }
    }
}

void esl_ds_proc(void* pdata)
{
    if((receivingStream == NULL) && (streamCounter != 0))
    {
        ST_LINK_NODE_T* pNode = link_list_search_first(&dataStreamList, filterProcIdleState, NULL);

        if(pNode)
        {
            receivingStream = (ST_DATA_STREAM_T*)pNode->data;
            APTX_DEBUG("ESL DS start receiving %08X\n", receivingStream->targetAddr);
        }
    }

    if(receivingStream)
    {
        switch(receivingStream->state)
        {
            case E_DS_STATE_IDLE:
            {
                APTX_DEBUG("ESL DS req %08X %d %d\n", receivingStream->targetAddr, receivingStream->streamID, receivingStream->dataResidue);
                (receivingStream->fillDataCb)(receivingStream->targetAddr, receivingStream->streamID, receivingStream->dataResidue);
                receivingStream->state = E_DS_STATE_REQUESTING;
            }
            break;

            case E_DS_STATE_REQUESTING:
            break;

            case E_DS_STATE_READY:
            {
                receivingStream->bufferWPos = receivingStream->bufferStart;
                receivingStream->dataResidue = receivingStream->dataLength;

                //PLATFORM_DUMP_BUFFER(&dsBuffer[receivingStream->bufferStart], receivingStream->dataLength, 0);
                APTX_DEBUG("DL init %08X %d\n", receivingStream->targetAddr, receivingStream->streamID);
                aptx_nwk_init_data_transfer(receivingStream->targetAddr, receivingStream->dataLength, nwkStreamFeeder);
                
                receivingStream->state = E_DS_STATE_DOWNLINK;
                receivingStream = NULL;
            }
            break;
        }
    }

    checkFinishStream();
}

