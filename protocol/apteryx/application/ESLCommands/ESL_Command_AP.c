#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "apteryx.h"
#include "wise_ctrl_packet.h"   /* PKT_MAX_PAYLOAD_LEN */
#include "application/ESL_AP/esl_ap_fw_update.h"

//  ESL command format
//      --------------------------------------------------
//      |  |  |  |  |  |  |  |  |  |  |  |  |            |
//      --------------------------------------------------
//      |Target Addr| CMD |Data Len| seq no |   Data     |
//      --------------------------------------------------
//      |    4      |  2  |   3    |   3    |    N       |
//      --------------------------------------------------
//

static uint32_t commandSeqNo = 0;
static uint8_t cmdTempBuffer[NWK_PKT_MAX_LEN];

/* Multi-chunk jobs forwarded to EDs (ESL_REQ_ED_UPDATE_IMAGE, ESL_REQ_ED_TEST_DL, and
 * ESL_REQ_ED_FW_DATA where each firmware segment is one job, index = segment & 0xFF). The AP
 * remembers, per ED, which job the chunks belong to and whether the last chunk
 * has been queued; when the MAC reports that ED's DL queue empty the job is
 * complete and ESL_APRPT_JOB_DONE goes to the tool. A device-lost report aborts it. */
#define ESL_AP_MAX_JOBS     8

/* DL requests the AP keeps queued on behalf of the PC tool. The total budget
 * bounds the DL buffer memory (~300 bytes per frame) and is shared equally by
 * the EDs that currently have requests pending: an ED alone may hold up to
 * ESL_AP_MAX_PENDING_PER_ED (10 slots a round), five EDs get 76 each (4 slots),
 * never less than one slot's worth. Beyond its share, or with the whole budget
 * queued (many EDs at one slot each), a forward is refused (ctrl ack 0) and the
 * tool retries a slot later. The app config may override these. */
#ifndef ESL_AP_DL_BUDGET_FRAMES
#define ESL_AP_DL_BUDGET_FRAMES     (20 * MAC_DL_MAX_TRANSACTION_NUM)     /* 380 frames, about 114 KB */
#endif
#ifndef ESL_AP_MAX_PENDING_PER_ED
#define ESL_AP_MAX_PENDING_PER_ED   (10 * MAC_DL_MAX_TRANSACTION_NUM)     /* 190 */
#endif
#define ESL_AP_MIN_PENDING_PER_ED   MAC_DL_MAX_TRANSACTION_NUM            /* 19 */
typedef struct
{
    uint32_t addr;          /* 0 = free */
    uint16_t cmd;
    uint8_t index;
    uint8_t lastQueued;     /* chunk (num - 1) has been handed to the DL queue */
} ST_ESL_AP_JOB_T;
static ST_ESL_AP_JOB_T eslApJobs[ESL_AP_MAX_JOBS];

static void eslApSendToTool(uint8_t* cmd, int length);
static ST_ESL_AP_JOB_T* eslApJobFind(uint32_t addr);
static void eslApJobTrackChunk(uint32_t addr, uint16_t cmd, uint8_t* cmdBuf, int len);
static void eslApJobReport(ST_ESL_AP_JOB_T* job, uint8_t result);

static uint8_t* allocateCmdBuffer(int dataSize);
static void fillCommand(uint8_t* cmdBuf, uint32_t targetAddr, uint16_t cmd, uint8_t* data, uint32_t dataLen);
static void fillReply(uint8_t* cmdBuf, uint16_t cmd, uint32_t dataLen, uint32_t reqSeq);
static void eslApRelayFromEd(uint32_t srcAddr, uint8_t* cmdBuf, int len, ST_NWK_META_T* nwkMeta);

static uint8_t* allocateCmdBuffer(int dataSize)
{
    int cmdSize = ESL_CMD_HEADER_LEN + dataSize;
    uint8_t* cmdBuf = malloc(cmdSize);

    if(!cmdBuf)
        return NULL;

    memset(cmdBuf, 0, cmdSize);
    return cmdBuf;
}

static void fillCommand(uint8_t* cmdBuf, uint32_t targetAddr, uint16_t cmd, uint8_t* data, uint32_t dataLen)
{
    PUT_BE_32(&cmdBuf[ESL_CMD_HDR_OFFSET_TARGET], targetAddr);    //to Server
    PUT_BE_16(&cmdBuf[ESL_CMD_HDR_OFFSET_CMD], cmd);
    PUT_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN], dataLen);
    PUT_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_SEQ], (commandSeqNo & 0xffffff));

    if(data && (dataLen != 0))
    {
        memcpy(&cmdBuf[ESL_CMD_HDR_OFFSET_DATA], data, dataLen);
    }

    commandSeqNo++;
}

/* Direct reply from the AP to a request it received: target 0 (server/tool),
 * sequence number copied from the request so the tool can match them; the data
 * area is already filled by the caller. */
static void fillReply(uint8_t* cmdBuf, uint16_t cmd, uint32_t dataLen, uint32_t reqSeq)
{
    PUT_BE_32(&cmdBuf[ESL_CMD_HDR_OFFSET_TARGET], 0);
    PUT_BE_16(&cmdBuf[ESL_CMD_HDR_OFFSET_CMD], cmd);
    PUT_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN], dataLen);
    PUT_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_SEQ], (reqSeq & 0xffffff));
}

/* Decode an ESL_EDRPT_INFO reply (6.3) for the AP console. */
static void eslApPrintEdInfo(uint32_t srcAddr, uint8_t* cmdBuf, int len)
{
    #define ED_INFO_MIN_LEN     22
    #define ED_INFO_EPD_LEN     28      /* 22 + panel id (1) + format (1) + width (2) + height (2) */
    #define ED_INFO_SLOTS_LEN   29      /* + image slots in the ED's flash (1) */
    #define ED_INFO_VALID_LEN   34      /* + bulk buffer size (4) + valid image slots, one bit per slot (1) */
    uint32_t dataLen = LOAD_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN]);
    uint8_t* p = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];

    if((dataLen < ED_INFO_MIN_LEN) || (len < (ESL_CMD_HEADER_LEN + ED_INFO_MIN_LEN)))
    {
        PLATFORM_PRINTF("ED info %08lx: short reply, len %lu\n", (unsigned long)srcAddr, (unsigned long)dataLen);
        return;
    }

    PLATFORM_PRINTF("ED info %08lx: fw %08lx, product %08lx, batt %lu, rssi %d dBm, parent %08lx",
                    (unsigned long)LOAD_BE_32(&p[0]),
                    (unsigned long)LOAD_BE_32(&p[4]),
                    (unsigned long)LOAD_BE_32(&p[8]),
                    (unsigned long)LOAD_BE_32(&p[12]),
                    (int)(int16_t)LOAD_BE_16(&p[16]),
                    (unsigned long)LOAD_BE_32(&p[18]));

    if((dataLen >= ED_INFO_EPD_LEN) && (len >= (ESL_CMD_HEADER_LEN + ED_INFO_EPD_LEN)))
    {
        if(p[22] == 0)
            PLATFORM_PRINTF(", epd none");
        else
            PLATFORM_PRINTF(", epd panel %u %ux%u fmt %u", p[22], LOAD_BE_16(&p[24]), LOAD_BE_16(&p[26]), p[23]);
    }
    if((dataLen >= ED_INFO_SLOTS_LEN) && (len >= (ESL_CMD_HEADER_LEN + ED_INFO_SLOTS_LEN)))
        PLATFORM_PRINTF(", %u image slots", p[28]);
    if((dataLen >= ED_INFO_VALID_LEN) && (len >= (ESL_CMD_HEADER_LEN + ED_INFO_VALID_LEN)))
        PLATFORM_PRINTF(" (valid %02x)", p[33]);

    PLATFORM_PRINTF("\n");
}

static int32_t streamReqDataCallback(uint32_t targetAddr, uint16_t streamID, int32_t len)
{
    esl_ap_request_stream_data(targetAddr, streamID, len);
}

static void finishStreamCallback(uint32_t targetAddr, int8_t success)
{
}

#ifdef APTX_AP_MODE_RCP
/* RCP AP (spec 6.13): the PC tool supplies the DL frames slot by slot. */
static void eslApRcpFetch(uint8_t fetchId, uint32_t bcnCounter, uint8_t slotIndex, uint32_t addr, uint8_t maxFrames)
{
    uint8_t cmdBuffer[ESL_CMD_HEADER_LEN + ESL_DL_FETCH_LEN];
    uint8_t* d = &cmdBuffer[ESL_CMD_HDR_OFFSET_DATA];

    if(!aptx_ctrl_is_registered())
        return;

    d[ESL_DL_FETCH_OFFSET_ID] = fetchId;
    PUT_BE_24(&d[ESL_DL_FETCH_OFFSET_BCN], bcnCounter & 0xffffff);
    d[ESL_DL_FETCH_OFFSET_SLOT] = slotIndex;
    PUT_BE_32(&d[ESL_DL_FETCH_OFFSET_ADDR], addr);
    d[ESL_DL_FETCH_OFFSET_MAX] = maxFrames;
    fillCommand(cmdBuffer, 0, ESL_APRPT_DL_FETCH, NULL, ESL_DL_FETCH_LEN);
    eslApSendToTool(cmdBuffer, sizeof(cmdBuffer));
}

static void eslApRcpResult(const ST_MAC_DL_RCP_RESULT_T* r)
{
    uint8_t cmdBuffer[ESL_CMD_HEADER_LEN + ESL_DL_RESULT_LEN];
    uint8_t* d = &cmdBuffer[ESL_CMD_HDR_OFFSET_DATA];

    if(!aptx_ctrl_is_registered())
        return;

    d[ESL_DL_RESULT_OFFSET_ID] = r->fetchId;
    PUT_BE_32(&d[ESL_DL_RESULT_OFFSET_ADDR], r->addr);
    d[ESL_DL_RESULT_OFFSET_RECEIVED] = r->received;
    d[ESL_DL_RESULT_OFFSET_ACKED] = r->acked;
    d[ESL_DL_RESULT_OFFSET_REASON] = r->reason;
    d[ESL_DL_RESULT_OFFSET_FINAL] = r->final;
    d[ESL_DL_RESULT_OFFSET_LEFT] = r->left;
    PUT_BE_32(&d[ESL_DL_RESULT_OFFSET_SEQ], r->unconfirmedSeq);
    fillCommand(cmdBuffer, 0, ESL_APRPT_DL_RESULT, NULL, ESL_DL_RESULT_LEN);
    eslApSendToTool(cmdBuffer, sizeof(cmdBuffer));
}

/* ESL_REQ_AP_DL_DEMAND: APTX_ERR (ctrl ack 0) when an entry did not fit */
static int eslApRcpDemand(uint8_t* cmdBuf, int len)
{
    uint32_t dataLen = LOAD_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN]);
    uint8_t* d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
    int result = APTX_NO_ERR;
    uint8_t n, i;

    if((dataLen < ESL_DL_DEMAND_HDR_LEN) || ((uint32_t)len < ESL_CMD_HEADER_LEN + dataLen))
        return APTX_ERR;

    n = d[ESL_DL_DEMAND_OFFSET_COUNT];
    if(dataLen < ESL_DL_DEMAND_HDR_LEN + (uint32_t)n * ESL_DL_DEMAND_ENTRY_LEN)
        return APTX_ERR;

    for(i = 0; i < n; i++)
    {
        uint8_t* e = &d[ESL_DL_DEMAND_HDR_LEN + i * ESL_DL_DEMAND_ENTRY_LEN];

        if(APTX_NO_ERR != aptx_mac_dl_rcp_set_demand(LOAD_BE_32(&e[ESL_DL_DEMAND_ENTRY_OFFSET_ADDR]),
                                                     LOAD_BE_16(&e[ESL_DL_DEMAND_ENTRY_OFFSET_FRAMES]),
                                                     e[ESL_DL_DEMAND_ENTRY_OFFSET_RX_LAT],
                                                     LOAD_BE_32(&e[ESL_DL_DEMAND_ENTRY_OFFSET_SEEN])))
            result = APTX_ERR;
    }

    return result;
}

/* ESL_REQ_AP_DL_DATA: the ctrl ack tells the tool whether the frame is in the AP */
static int eslApRcpData(uint8_t* cmdBuf, int len)
{
    uint32_t dataLen = LOAD_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN]);
    uint8_t* d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
    uint32_t edCmdLen, addr = 0;
    E_MAC_DL_RCP_DATA_T step;

    if((dataLen < ESL_DL_DATA_HDR_LEN) || ((uint32_t)len < ESL_CMD_HEADER_LEN + dataLen))
        return APTX_ERR;

    step = aptx_mac_dl_rcp_data_begin(d[ESL_DL_DATA_OFFSET_ID], d[ESL_DL_DATA_OFFSET_INDEX], d[ESL_DL_DATA_OFFSET_COUNT],
                                      LOAD_BE_32(&d[ESL_DL_DATA_OFFSET_SEQ]), &addr);
    if(step == E_MAC_DL_RCP_DATA_DONE)
        return APTX_NO_ERR;
    if(step != E_MAC_DL_RCP_DATA_STORE)
        return APTX_ERR;

    edCmdLen = dataLen - ESL_DL_DATA_HDR_LEN;
    if((edCmdLen >= ESL_CMD_HEADER_LEN) && (edCmdLen <= NWK_PKT_MAX_PAYLOAD_LEN))
        aptx_nwk_send_data(addr, &d[ESL_DL_DATA_HDR_LEN], (uint8_t)edCmdLen);   /* builds the frame into the pool */

    return aptx_mac_dl_rcp_data_end();
}

void esl_ap_rcp_init(void)
{
    aptx_mac_dl_rcp_register(eslApRcpFetch, eslApRcpResult);
}
#endif


int esl_process_command(uint32_t srcAddr, uint8_t* cmdBuf, int len, ST_NWK_META_T* nwkMeta)
{
    int result = APTX_NO_ERR;     /* int, not int32_t: must match NWK_PACKET_RECV_CALLBACK */
    uint32_t targetAddr = LOAD_BE_32(&cmdBuf[ESL_CMD_HDR_OFFSET_TARGET]);
    uint16_t cmd = LOAD_BE_16(&cmdBuf[ESL_CMD_HDR_OFFSET_CMD]);
    uint32_t reqSeq = LOAD_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_SEQ]);

    //printf("src=%08x tgt=%08X\n", srcAddr, targetAddr);

    if((targetAddr == 0) || (targetAddr == platform_get_device_addr()) || (targetAddr == MAC_BCST_ADDR))
    {
        if((targetAddr == 0) && (srcAddr != 0)) //ED -> Server
        {
            if(cmd == ESL_EDRPT_INFO)
                eslApPrintEdInfo(srcAddr, cmdBuf, len);     /* local console copy, then relay */
            else if(cmd == ESL_EDRPT_REBOOTED)
                PLATFORM_PRINTF("ED %08lx: rebooting\n", (unsigned long)srcAddr);
            else if((cmd == ESL_EDRPT_IMAGE_UPDATED) && (len >= ESL_CMD_HEADER_LEN + ESL_IMG_STORED_LEN))
            {
                uint8_t* d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];

                PLATFORM_PRINTF("ED %08lx: image slot %u %s, %lu bytes crc %04x, erase %u ms program %u ms%s\n",
                                (unsigned long)srcAddr, d[ESL_IMG_STORED_OFFSET_INDEX],
                                (d[ESL_IMG_STORED_OFFSET_RESULT] == ESL_IMG_STORED_RESULT_OK) ? "stored" : "NOT stored",
                                (unsigned long)LOAD_BE_32(&d[ESL_IMG_STORED_OFFSET_DATA_LEN]),
                                LOAD_BE_16(&d[ESL_IMG_STORED_OFFSET_CRC]), LOAD_BE_16(&d[ESL_IMG_STORED_OFFSET_ERASE_MS]),
                                LOAD_BE_16(&d[ESL_IMG_STORED_OFFSET_PROGRAM_MS]),
                                (d[ESL_IMG_STORED_OFFSET_FLAGS] & ESL_IMG_STORED_FLAG_DISPLAYED) ? ", displayed" : "");
            }
            else if((cmd == ESL_EDRPT_IMAGE_DISPLAYED) && (len >= ESL_CMD_HEADER_LEN + ESL_IMG_DISPLAYED_LEN))
            {
                uint8_t* d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
                uint8_t r = d[ESL_IMG_DISPLAYED_OFFSET_RESULT];

                PLATFORM_PRINTF("ED %08lx: image slot %u %s\n", (unsigned long)srcAddr, d[ESL_IMG_DISPLAYED_OFFSET_INDEX],
                                (r == ESL_IMG_DISPLAYED_RESULT_OK) ? "displayed" :
                                (r == ESL_IMG_DISPLAYED_RESULT_EMPTY) ? "not displayed: slot empty" :
                                (r == ESL_IMG_DISPLAYED_RESULT_BUSY) ? "not displayed: busy" : "not displayed: display failed");
            }
            else if((cmd == ESL_EDRPT_IMAGE_CLEARED) && (len >= ESL_CMD_HEADER_LEN + ESL_IMG_CLEARED_LEN))
            {
                uint8_t* d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
                uint8_t r = d[ESL_IMG_CLEARED_OFFSET_RESULT];

                PLATFORM_PRINTF("ED %08lx: image slots %02x %s, valid now %02x, erase %u ms\n", (unsigned long)srcAddr,
                                d[ESL_IMG_CLEARED_OFFSET_MASK],
                                (r == ESL_IMG_CLEARED_RESULT_OK) ? "cleared" :
                                (r == ESL_IMG_CLEARED_RESULT_NONE) ? "not cleared: no such slot" :
                                (r == ESL_IMG_CLEARED_RESULT_BUSY) ? "not cleared: busy" : "not cleared: erase failed",
                                d[ESL_IMG_CLEARED_OFFSET_VALID], LOAD_BE_16(&d[ESL_IMG_CLEARED_OFFSET_ERASE_MS]));
            }
            else if((cmd == ESL_EDRPT_FW_STATUS) && (len >= ESL_CMD_HEADER_LEN + ESL_FW_STATUS_LEN))
            {
                uint8_t* d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
                uint8_t ev = d[ESL_FW_STATUS_OFFSET_EVENT];

                PLATFORM_PRINTF("ED %08lx: fw %s segment %u result %u, next %u, flash %u ms, images %02x\n", (unsigned long)srcAddr,
                                (ev == ESL_FW_EVT_STARTED) ? "start" : (ev == ESL_FW_EVT_SEGMENT) ? "segment" :
                                (ev == ESL_FW_EVT_COMPLETE) ? "complete" : (ev == ESL_FW_EVT_ABORTED) ? "aborted" : "status",
                                LOAD_BE_16(&d[ESL_FW_STATUS_OFFSET_SEG_INDEX]), d[ESL_FW_STATUS_OFFSET_RESULT],
                                LOAD_BE_16(&d[ESL_FW_STATUS_OFFSET_NEXT_SEG]), LOAD_BE_16(&d[ESL_FW_STATUS_OFFSET_FLASH_MS]),
                                d[ESL_FW_STATUS_OFFSET_IMG_VALID]);
            }

            eslApRelayFromEd(srcAddr, cmdBuf, len, nwkMeta);
        }
        else
        {
            switch(cmd)
            {
                case ESL_REQ_DEVICE_REPORT:
                    esl_ap_report_info(reqSeq);
                break;

#ifdef APTX_AP_MODE_RCP
                /* no device table and no data stream: the tool keeps them (spec 6.13) */
                case ESL_REQ_AP_READ_DEV_TABLE:
                case ESL_REQ_AP_SETUP_DATA_TRANSFER:
                case ESL_REQ_AP_WRITE_DATA:
                    result = APTX_ERR;
                break;

                case ESL_REQ_AP_DL_DEMAND:
                    result = (srcAddr == 0) ? eslApRcpDemand(cmdBuf, len) : APTX_ERR;
                break;

                case ESL_REQ_AP_DL_DATA:
                    result = (srcAddr == 0) ? eslApRcpData(cmdBuf, len) : APTX_ERR;
                break;
#else
                case ESL_REQ_AP_READ_DEV_TABLE:
                {
                    uint32_t dataLen = LOAD_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN]);
                    uint16_t startNid = (dataLen >= 2) ? LOAD_BE_16(&cmdBuf[ESL_CMD_HDR_OFFSET_DATA]) : 0;

                    esl_ap_report_dev_table(startNid, reqSeq);
                }
                break;

                case ESL_REQ_AP_DL_DEMAND:      /* RCP only (spec 6.13) */
                case ESL_REQ_AP_DL_DATA:
                    result = APTX_ERR;
                break;
#endif

                case ESL_REQ_AP_SET_IDLE_LEVEL:
                {
                    uint32_t dataLen = LOAD_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN]);
                    uint8_t level = (dataLen >= 1) ? cmdBuf[ESL_CMD_HDR_OFFSET_DATA] : ESL_IDLE_LEVEL_READ;
                    uint8_t result = ESL_IDLE_LEVEL_RESULT_OK;

                    if(level <= E_NWK_IDLE_LEVEL_MAX)
                    {
                        uint8_t active = (uint8_t)nwk_master_get_idle_level();

                        nwk_master_set_idle_level((E_NWK_IDLE_LEVEL_T)level);
                        PLATFORM_PRINTF("Idle level %u requested (active %u)\n", level, active);
                    }
                    else if(level != ESL_IDLE_LEVEL_READ)
                        result = ESL_IDLE_LEVEL_RESULT_INVALID;

                    esl_ap_report_idle_level(reqSeq, result);
                }
                break;

                case ESL_REQ_AP_REGISTER_CTRL:
                    if(srcAddr == 0)    /* only meaningful from the ctrl channel */
                    {
                        uint32_t dataLen = LOAD_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN]);
                        uint8_t on = ((dataLen >= 1) && (cmdBuf[ESL_CMD_HDR_OFFSET_DATA] == 0)) ? 0 : 1;

                        aptx_ctrl_set_registered(on);
#ifdef APTX_AP_MODE_RCP
                        aptx_mac_dl_rcp_reset();    /* a new tool (or none) knows nothing of the old demand */
#endif
                        PLATFORM_PRINTF("PC tool %s the ctrl channel\n", on ? "registered on" : "released");
                        if(on)
                            esl_ap_report_info(reqSeq);
                    }
                break;

                /* AP firmware update (spec 6.12): only from the PC tool's ctrl channel */
                case ESL_REQ_AP_FW_START:
                    if(srcAddr == 0)
                    {
                        uint32_t dataLen = LOAD_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN]);
                        uint8_t* d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
                        uint8_t fwResult = ESL_FW_RESULT_BAD_PARAM;

                        if(dataLen >= ESL_AP_FW_START_LEN)
                            fwResult = esl_ap_fw_start(LOAD_BE_32(&d[ESL_AP_FW_START_OFFSET_FW_LEN]),
                                                       LOAD_BE_16(&d[ESL_AP_FW_START_OFFSET_FW_CRC]),
                                                       LOAD_BE_32(&d[ESL_AP_FW_START_OFFSET_PRODUCT_ID]));
                        esl_ap_report_fw_status(reqSeq, ESL_REQ_AP_FW_START, fwResult);
                    }
                break;

                case ESL_REQ_AP_FW_DATA:            /* the ctrl ack carries the result: no reply per chunk */
                    if(srcAddr == 0)
                    {
                        uint32_t dataLen = LOAD_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN]);
                        uint8_t* d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
                        uint8_t fwResult = ESL_FW_RESULT_BAD_PARAM;

                        if(dataLen > ESL_AP_FW_DATA_HDR_LEN)
                            fwResult = esl_ap_fw_data(LOAD_BE_32(&d[ESL_AP_FW_DATA_OFFSET_OFFSET]),
                                                      &d[ESL_AP_FW_DATA_HDR_LEN], dataLen - ESL_AP_FW_DATA_HDR_LEN);
                        if(fwResult != ESL_FW_RESULT_OK)
                            result = APTX_ERR;
                    }
                break;

                case ESL_REQ_AP_FW_FINISH:
                    if(srcAddr == 0)
                    {
                        uint8_t fwResult = esl_ap_fw_finish();

                        esl_ap_report_fw_status(reqSeq, ESL_REQ_AP_FW_FINISH, fwResult);
                    }
                break;

                case ESL_REQ_AP_REBOOT:
                    if(srcAddr == 0)
                        esl_ap_reboot(500);
                break;

#ifndef APTX_AP_MODE_RCP
                case ESL_REQ_AP_SETUP_DATA_TRANSFER:
                {
                    uint32_t devAddr = LOAD_BE_32(&cmdBuf[ESL_CMD_HDR_OFFSET_DATA]);
                    int32_t streamLen = LOAD_BE_32(&cmdBuf[ESL_CMD_HDR_OFFSET_DATA+4]);
                    uint32_t streamID = LOAD_BE_16(&cmdBuf[ESL_CMD_HDR_OFFSET_DATA+8]);

                    if(APTX_NO_ERR == esl_ds_ap_setup_stream(devAddr, streamLen, streamID, streamReqDataCallback, finishStreamCallback))
                    {
                        esl_ap_accept_data_stream(devAddr, streamID, 1);
                    }
                    else
                    {
                        esl_ap_accept_data_stream(devAddr, streamID, 0);
                    }
                }
                break;

                case ESL_REQ_AP_WRITE_DATA:
                {
                    // cmd format: targetAddr(4) + totalLen(4) + streamID(2) + totalSeg(2) + segIndex(2)
                    #define DS_SEG_HEADER_LEN       14
                    uint8_t* pSegPtr = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
                    uint8_t segDataLen = len - ESL_CMD_HEADER_LEN;
                    
                    esl_ds_ap_stream_recv(pSegPtr, segDataLen);
                }
                break;
#endif

            }
        }
    }

    if((targetAddr != 0) && (targetAddr != platform_get_device_addr()))
    {
#ifdef APTX_AP_MODE_RCP
        result = APTX_ERR;          /* downlink only through ESL_REQ_AP_DL_DATA (spec 6.13) */
#else
        result = esl_ap_forwar_to_ed(targetAddr, cmdBuf, len);
        if((result == APTX_NO_ERR) &&
           ((cmd == ESL_REQ_ED_UPDATE_IMAGE) || (cmd == ESL_REQ_ED_TEST_DL) || (cmd == ESL_REQ_ED_FW_DATA)))
            eslApJobTrackChunk(targetAddr, cmd, cmdBuf, len);
#endif
    }

    return result;
}

static ST_ESL_AP_JOB_T* eslApJobFind(uint32_t addr)
{
    int i;

    for(i = 0; i < ESL_AP_MAX_JOBS; i++)
        if(eslApJobs[i].addr == addr)
            return &eslApJobs[i];

    return NULL;
}

/* Called for every image / test-data chunk queued to an ED. Chunk 0 (re)starts the job. */
static void eslApJobTrackChunk(uint32_t addr, uint16_t cmd, uint8_t* cmdBuf, int len)
{
    uint8_t* data = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
    ST_ESL_AP_JOB_T* job;
    uint16_t chunkIdx, chunkNum;
    uint8_t index = 0;

    if(cmd == ESL_REQ_ED_UPDATE_IMAGE)
    {
        if(len < ESL_CMD_HEADER_LEN + ESL_IMG_HDR_LEN)
            return;
        chunkIdx = LOAD_BE_16(&data[ESL_IMG_HDR_OFFSET_CHUNK_INDEX]);
        chunkNum = LOAD_BE_16(&data[ESL_IMG_HDR_OFFSET_CHUNK_NUM]);
        index = data[ESL_IMG_HDR_OFFSET_INDEX];
    }
    else if(cmd == ESL_REQ_ED_FW_DATA)
    {
        if(len < ESL_CMD_HEADER_LEN + ESL_FW_HDR_LEN)
            return;
        chunkIdx = LOAD_BE_16(&data[ESL_FW_HDR_OFFSET_CHUNK_INDEX]);
        chunkNum = LOAD_BE_16(&data[ESL_FW_HDR_OFFSET_CHUNK_NUM]);
        index = (uint8_t)LOAD_BE_16(&data[ESL_FW_HDR_OFFSET_SEG_INDEX]);
    }
    else
    {
        if(len < ESL_CMD_HEADER_LEN + ESL_TEST_DL_HDR_LEN)
            return;                 /* raw test data (no header): nothing to track */
        chunkIdx = LOAD_BE_16(&data[ESL_TEST_DL_HDR_OFFSET_CHUNK_INDEX]);
        chunkNum = LOAD_BE_16(&data[ESL_TEST_DL_HDR_OFFSET_CHUNK_NUM]);
    }

    job = eslApJobFind(addr);
    if(!job)
    {
        job = eslApJobFind(0);
        if(!job)
        {
            APTX_DEBUG("ESL job table full, %08lx not tracked\n", (unsigned long)addr);
            return;
        }
        memset(job, 0, sizeof(*job));
        job->addr = addr;
    }

    if(chunkIdx == 0)
        job->lastQueued = 0;
    job->cmd = cmd;
    job->index = index;
    if(chunkIdx + 1 == chunkNum)
        job->lastQueued = 1;
}

static void eslApJobReport(ST_ESL_AP_JOB_T* job, uint8_t result)
{
    uint8_t payload[ESL_JOB_DONE_LEN];
    uint8_t* cmdBuffer = allocateCmdBuffer(ESL_JOB_DONE_LEN);

    PLATFORM_PRINTF("ESL job %04x idx %u to %08lx %s\n", job->cmd, job->index, (unsigned long)job->addr,
                    (result == ESL_JOB_RESULT_OK) ? "done" : "aborted");

    if(cmdBuffer)
    {
        PUT_BE_32(&payload[ESL_JOB_DONE_OFFSET_ADDR], job->addr);
        PUT_BE_16(&payload[ESL_JOB_DONE_OFFSET_CMD], job->cmd);
        payload[ESL_JOB_DONE_OFFSET_INDEX] = job->index;
        payload[ESL_JOB_DONE_OFFSET_RESULT] = result;
        fillCommand(cmdBuffer, 0, ESL_APRPT_JOB_DONE, payload, ESL_JOB_DONE_LEN);
        eslApSendToTool(cmdBuffer, ESL_CMD_HEADER_LEN + ESL_JOB_DONE_LEN);
        free(cmdBuffer);
    }

    memset(job, 0, sizeof(*job));
}

/* The MAC delivered everything queued for addr: a job whose last chunk was
 * queued is complete. A drain between chunk bursts is not. */
void esl_ap_job_dl_idle(uint32_t addr)
{
    ST_ESL_AP_JOB_T* job = eslApJobFind(addr);

    if(job && job->lastQueued)
        eslApJobReport(job, ESL_JOB_RESULT_OK);
}

/* The AP gave the ED up (device lost): whatever job was running is aborted. */
void esl_ap_job_abort(uint32_t addr)
{
    ST_ESL_AP_JOB_T* job = eslApJobFind(addr);

    if(job)
        eslApJobReport(job, ESL_JOB_RESULT_ABORTED);
}

/* Frames this ED may have queued now: its equal share of the DL budget among
 * the EDs with pending requests (counting itself), clamped to one slot .. the
 * per-ED maximum. */
static int eslApPendingLimit(uint32_t devAddr)
{
    int active = aptx_mac_dl_get_device_num();
    int limit;

    if(aptx_mac_dl_get_req_num(devAddr) == 0)
        active++;                       /* this ED is about to join the queue */
    if(active < 1)
        active = 1;

    limit = ESL_AP_DL_BUDGET_FRAMES / active;
    if(limit > ESL_AP_MAX_PENDING_PER_ED)
        limit = ESL_AP_MAX_PENDING_PER_ED;
    if(limit < ESL_AP_MIN_PENDING_PER_ED)
        limit = ESL_AP_MIN_PENDING_PER_ED;

    return limit;
}

/* Queue one ESL command as a single DL packet to an ED. APTX_ERR when it does
 * not fit one packet or the DL queue cannot take it; the ctrl ack carries that
 * so the tool can retry. */
int32_t esl_ap_forwar_to_ed(uint32_t devAddr, uint8_t* cmd, int length)
{
    if(length > NWK_PKT_MAX_PAYLOAD_LEN)
    {
        APTX_DEBUG("ESL command too long for one frame (%d)\n", length);
        return APTX_ERR;
    }

    if((aptx_mac_dl_get_req_num(devAddr) >= eslApPendingLimit(devAddr))
       || (aptx_mac_dl_get_total_req_num() >= ESL_AP_DL_BUDGET_FRAMES))
        return APTX_ERR;        /* back-pressure for the tool: routine, so no log line */

    if(APTX_NO_ERR != aptx_nwk_send_data(devAddr, cmd, (uint8_t)length))
    {
        APTX_DEBUG("DL queue refused the command for %08lx\n", (unsigned long)devAddr);
        return APTX_ERR;
    }

    return APTX_NO_ERR;
}

/* Relay a message received from an ED to the PC tool with the target field
 * rewritten to the ED's address: ED messages arrive with target 0 (server) or the
 * AP's address, and header-only ones (ALIVE, REBOOTED) carry nothing else that
 * identifies the sender. The received buffer is left untouched. */
static void eslApRelayFromEd(uint32_t srcAddr, uint8_t* cmdBuf, int len, ST_NWK_META_T* nwkMeta)
{
    uint8_t relay[NWK_PKT_MAX_LEN];

    if((len < ESL_CMD_HEADER_LEN) || (len > (int)sizeof(relay)))
        return;

    memcpy(relay, cmdBuf, len);
    PUT_BE_32(&relay[ESL_CMD_HDR_OFFSET_TARGET], srcAddr);
    esl_ap_forward_to_server(relay, len, nwkMeta);
}

/* AP -> PC tool. Everything here goes through aptx_ctrl_send_esl(), which only
 * delivers while a tool is registered (ESL_REQ_AP_REGISTER_CTRL). */
static void eslApSendToTool(uint8_t* cmd, int length)
{
    if(APTX_NO_ERR != aptx_ctrl_send_esl(cmd, (uint16_t)length))
        APTX_DEBUG("ctrl: %04x not delivered (no tool registered)\n", LOAD_BE_16(&cmd[ESL_CMD_HDR_OFFSET_CMD]));
}

/* Relay an ED message to the tool. With RF metadata, 6 bytes follow the ESL
 * command: channel (1), rssi (1, signed), frequency (4, BE); an RCP AP adds
 * the AP time the frame was received (4, tu, BE) and its RX latency (1), which
 * the tool needs for its DL demand (spec 6.13). The receiver finds them from
 * the ESL length field. */
void esl_ap_forward_to_server(uint8_t* cmd, int length, ST_NWK_META_T* nwkMeta)
{
#ifdef APTX_AP_MODE_RCP
    #define ESL_FWD_META_LEN    11
#else
    #define ESL_FWD_META_LEN    6
#endif
    uint8_t buf[PKT_MAX_PAYLOAD_LEN];
    int total = length;

    if((length <= 0) || (length + ESL_FWD_META_LEN > (int)sizeof(buf)))
        return;

    memcpy(buf, cmd, length);
    if(nwkMeta)
    {
        buf[length] = nwkMeta->channel;
        buf[length + 1] = (uint8_t)nwkMeta->rssi;
        PUT_BE_32(&buf[length + 2], nwkMeta->frequency);
#ifdef APTX_AP_MODE_RCP
        PUT_BE_32(&buf[length + 6], nwkMeta->timestamp);
        buf[length + 10] = nwkMeta->rxLatency;
#endif
        total += ESL_FWD_META_LEN;
    }

    eslApSendToTool(buf, total);
}

/* ESL_APRPT_INFO: AP address (4), AP mode (1), product ID (4). Answer to
 * ESL_REQ_DEVICE_REPORT and to the registration request; carries the request's
 * sequence number. */
void esl_ap_report_info(uint32_t reqSeq)
{
    uint8_t* cmdBuffer = allocateCmdBuffer(ESL_AP_INFO_LEN);

    if(!cmdBuffer)
        return;

    PUT_BE_32(&cmdBuffer[ESL_CMD_HDR_OFFSET_DATA + ESL_AP_INFO_OFFSET_ADDR], platform_get_device_addr());
    cmdBuffer[ESL_CMD_HDR_OFFSET_DATA + ESL_AP_INFO_OFFSET_MODE] = APTX_AP_MODE;
    PUT_BE_32(&cmdBuffer[ESL_CMD_HDR_OFFSET_DATA + ESL_AP_INFO_OFFSET_PRODUCT_ID], APTX_AP_PROD_ID);
    fillReply(cmdBuffer, ESL_APRPT_INFO, ESL_AP_INFO_LEN, reqSeq);
    eslApSendToTool(cmdBuffer, ESL_CMD_HEADER_LEN + ESL_AP_INFO_LEN);
    free(cmdBuffer);
}

/* ESL_APRPT_IDLE_LEVEL: active level, requested level, result (spec 4.9). reqSeq is the
 * request's sequence number for a reply; ESL_IDLE_LEVEL_NOTICE_SEQ sends it as the AP's own
 * report (the active level changed at a key beacon). */
void esl_ap_report_idle_level(uint32_t reqSeq, uint8_t result)
{
    uint8_t* cmdBuffer = allocateCmdBuffer(ESL_IDLE_LEVEL_LEN);
    uint8_t* d;

    if(!cmdBuffer)
        return;

    d = &cmdBuffer[ESL_CMD_HDR_OFFSET_DATA];
    d[ESL_IDLE_LEVEL_OFFSET_ACTIVE] = (uint8_t)nwk_master_get_idle_level();
    d[ESL_IDLE_LEVEL_OFFSET_REQUESTED] = (uint8_t)nwk_master_get_requested_idle_level();
    d[ESL_IDLE_LEVEL_OFFSET_RESULT] = result;
    if(reqSeq == ESL_IDLE_LEVEL_NOTICE_SEQ)
        fillCommand(cmdBuffer, 0, ESL_APRPT_IDLE_LEVEL, NULL, ESL_IDLE_LEVEL_LEN);
    else
        fillReply(cmdBuffer, ESL_APRPT_IDLE_LEVEL, ESL_IDLE_LEVEL_LEN, reqSeq);
    eslApSendToTool(cmdBuffer, ESL_CMD_HEADER_LEN + ESL_IDLE_LEVEL_LEN);
    free(cmdBuffer);
}

/* ESL_APRPT_FW_STATUS: the request answered (2), result (1), next offset (4); a reply (spec 6.12). */
void esl_ap_report_fw_status(uint32_t reqSeq, uint16_t reqCmd, uint8_t fwResult)
{
    uint8_t* cmdBuffer = allocateCmdBuffer(ESL_AP_FW_STATUS_LEN);
    uint8_t* d;

    if(!cmdBuffer)
        return;

    d = &cmdBuffer[ESL_CMD_HDR_OFFSET_DATA];
    PUT_BE_16(&d[ESL_AP_FW_STATUS_OFFSET_CMD], reqCmd);
    d[ESL_AP_FW_STATUS_OFFSET_RESULT] = fwResult;
    PUT_BE_32(&d[ESL_AP_FW_STATUS_OFFSET_NEXT], esl_ap_fw_next_offset());
    fillReply(cmdBuffer, ESL_APRPT_FW_STATUS, ESL_AP_FW_STATUS_LEN, reqSeq);
    eslApSendToTool(cmdBuffer, ESL_CMD_HEADER_LEN + ESL_AP_FW_STATUS_LEN);
    free(cmdBuffer);
}

/* ESL_APRPT_DEV_TABLE: one page of the device table (spec 6.8).
 *   total (2) | first NID (2) | count (1) | next NID (2, 0xFFFF = end) | count x entry (10) */
void esl_ap_report_dev_table(uint16_t startNid, uint32_t reqSeq)
{
    #define DEV_TABLE_RPT_HDR_LEN       7
    #define DEV_TABLE_RPT_MAX_ENTRIES   ((ESL_CMD_MAX_DATA_LEN - DEV_TABLE_RPT_HDR_LEN) / APTX_DEV_TABLE_ENTRY_LEN)
    uint8_t* cmdBuffer = allocateCmdBuffer(DEV_TABLE_RPT_HDR_LEN + DEV_TABLE_RPT_MAX_ENTRIES * APTX_DEV_TABLE_ENTRY_LEN);
    uint8_t* data;
    uint16_t nextNid = 0xFFFF;
    uint8_t count;
    uint32_t dataLen;

    if(!cmdBuffer)
        return;

    data = &cmdBuffer[ESL_CMD_HDR_OFFSET_DATA];
    count = aptx_dev_table_export(startNid, DEV_TABLE_RPT_MAX_ENTRIES, &data[DEV_TABLE_RPT_HDR_LEN], &nextNid);

    PUT_BE_16(&data[0], (uint16_t)aptx_dev_table_get_device_num());
    PUT_BE_16(&data[2], startNid);
    data[4] = count;
    PUT_BE_16(&data[5], nextNid);

    dataLen = DEV_TABLE_RPT_HDR_LEN + (uint32_t)count * APTX_DEV_TABLE_ENTRY_LEN;
    fillReply(cmdBuffer, ESL_APRPT_DEV_TABLE, dataLen, reqSeq);
    eslApSendToTool(cmdBuffer, ESL_CMD_HEADER_LEN + dataLen);
    free(cmdBuffer);
}

void esl_ap_report_new_device(uint32_t devAddr, void* devInfo, int infoSize)
{
    uint8_t* cmdBuffer = allocateCmdBuffer(infoSize);

    (void)devAddr;
    if(!cmdBuffer)
        return;

    fillCommand(cmdBuffer, 0, ESL_APRPT_ED_CONNECTED, devInfo, infoSize);
    eslApSendToTool(cmdBuffer, ESL_CMD_HEADER_LEN + infoSize);
    free(cmdBuffer);
}

/* ESL_APRPT_ED_LOST_CONN: ED address (4). Sent when the network marks the ED
 * inactive (a DL stream to it was aborted after the ACK retries). */
void esl_ap_report_lost_device(uint32_t devAddr)
{
    #define LOST_INFO_SIZE      4
    uint8_t payload[LOST_INFO_SIZE];
    uint8_t* cmdBuffer = allocateCmdBuffer(LOST_INFO_SIZE);

    if(!cmdBuffer)
        return;

    PUT_BE_32(&payload[0], devAddr);
    fillCommand(cmdBuffer, 0, ESL_APRPT_ED_LOST_CONN, payload, LOST_INFO_SIZE);
    eslApSendToTool(cmdBuffer, ESL_CMD_HEADER_LEN + LOST_INFO_SIZE);
    free(cmdBuffer);
}

//cmd format: devAddr(4)+streamID(2)+accept(1)
void esl_ap_accept_data_stream(uint32_t devAddr, uint16_t streamID, char accept)
{
    #define CMD_ACCEPT_DATA_STREAM_LEN      7
    uint8_t payload[CMD_ACCEPT_DATA_STREAM_LEN];
    uint8_t* cmdBuffer = allocateCmdBuffer(CMD_ACCEPT_DATA_STREAM_LEN);

    if(!cmdBuffer)
        return;

    PUT_BE_32(&payload[0], devAddr);
    PUT_BE_16(&payload[4], streamID);
    payload[6] = accept ? 1 : 0;

    fillCommand(cmdBuffer, 0, ESL_APRPT_ACCEPT_DATA_TRANSFER, payload, CMD_ACCEPT_DATA_STREAM_LEN);
    eslApSendToTool(cmdBuffer, ESL_CMD_HEADER_LEN + CMD_ACCEPT_DATA_STREAM_LEN);
    free(cmdBuffer);
}

//cmd format: devAddr(4)+streamID(2)+length(4)
void esl_ap_request_stream_data(uint32_t devAddr, uint16_t streamID, int32_t length)
{
    #define CMD_REQUEST_DATA_LEN            10
    uint8_t payload[CMD_REQUEST_DATA_LEN];
    uint8_t* cmdBuffer = allocateCmdBuffer(CMD_REQUEST_DATA_LEN);

    if(!cmdBuffer)
        return;

    PUT_BE_32(&payload[0], devAddr);
    PUT_BE_16(&payload[4], streamID);
    PUT_BE_32(&payload[6], (uint32_t)length);

    fillCommand(cmdBuffer, 0, ESL_APRPT_REQUEST_DATA, payload, CMD_REQUEST_DATA_LEN);
    eslApSendToTool(cmdBuffer, ESL_CMD_HEADER_LEN + CMD_REQUEST_DATA_LEN);
    free(cmdBuffer);
}

//cmd format: devAddr(4) + streamID(2) + finish(1)
void esl_ap_finish_stream(uint32_t devAddr, uint16_t streamID, uint8_t finished)
{
    #define CMD_FINISH_STREAM_LEN       7
    uint8_t payload[CMD_FINISH_STREAM_LEN];
    uint8_t* cmdBuffer = allocateCmdBuffer(CMD_FINISH_STREAM_LEN);

    if(!cmdBuffer)
        return;

    PUT_BE_32(&payload[0], devAddr);
    PUT_BE_16(&payload[4], streamID);
    payload[6] = finished;

    fillCommand(cmdBuffer, 0, ESL_APRPT_FINISH_DATA_TRANSFER, payload, CMD_FINISH_STREAM_LEN);
    eslApSendToTool(cmdBuffer, ESL_CMD_HEADER_LEN + CMD_FINISH_STREAM_LEN);
    free(cmdBuffer);
}

/* Ask one ED (or every ED with MAC_BCST_ADDR) for ESL_EDRPT_INFO; the reply is
 * printed by eslApPrintEdInfo() when it arrives. */
void esl_atoe_query_device_info(uint32_t devAddr)
{
    fillCommand(cmdTempBuffer, devAddr, ESL_REQ_DEVICE_REPORT, NULL, 0);
    aptx_nwk_send_data(devAddr, cmdTempBuffer, ESL_CMD_HEADER_LEN);
}

/* Ask one ED to reset; it answers ESL_EDRPT_REBOOTED first and resets 2 s later. */
void esl_atoe_reboot(uint32_t devAddr)
{
    fillCommand(cmdTempBuffer, devAddr, ESL_REQ_ED_REBOOT, NULL, 0);
    aptx_nwk_send_data(devAddr, cmdTempBuffer, ESL_CMD_HEADER_LEN);
}

void esl_atoe_test_dl(uint32_t devAddr)
{
    int dataLen = ESL_CMD_MAX_DATA_LEN;
    int i;
    
    PUT_BE_32(&cmdTempBuffer[ESL_CMD_HDR_OFFSET_TARGET], devAddr);
    PUT_BE_16(&cmdTempBuffer[ESL_CMD_HDR_OFFSET_CMD], ESL_REQ_ED_TEST_DL);
    PUT_BE_24(&cmdTempBuffer[ESL_CMD_HDR_OFFSET_LEN], dataLen);
    PUT_BE_24(&cmdTempBuffer[ESL_CMD_HDR_OFFSET_SEQ], (commandSeqNo & 0xffffff));
    commandSeqNo++;

    for(i = 0; i < dataLen; i++)
        cmdTempBuffer[ESL_CMD_HDR_OFFSET_DATA + i] = i & 0xff;
    
    aptx_nwk_send_data(devAddr, cmdTempBuffer, dataLen + ESL_CMD_HEADER_LEN);
}

