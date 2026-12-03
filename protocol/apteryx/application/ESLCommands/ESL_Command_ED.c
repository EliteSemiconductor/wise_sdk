#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "apteryx.h"
#include "application/ESL_ED/esl_ed_image_store.h"
#include "application/ESL_ED/esl_ed_bulk_buffer.h"
#include "application/ESL_ED/esl_ed_fw_update.h"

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

/* EPD panel reported in ESL_EDRPT_INFO. The application config of a build
 * with a panel defines these (ER8130 ED: from EPD_PANEL in the board header);
 * anything else reports "no panel". */
#ifndef APTX_ED_EPD_PANEL_ID
#define APTX_ED_EPD_PANEL_ID    0
#define APTX_ED_EPD_FORMAT      0
#define APTX_ED_EPD_WIDTH       0
#define APTX_ED_EPD_HEIGHT      0
#endif

static int32_t cmdFinCallback(void* data);
static void edRebootUlEvent(uint8_t module, uint32_t event, uint32_t param);
static void edRebootProc(void* pData);

/* ESL_REQ_ED_REBOOT: the reply goes out in a later UL slot; the reset is armed
 * only once the MAC reports that UL finished (or gave up), so the AP sees the
 * reply before the node disappears. */
#define ED_REBOOT_DELAY_MS      2000
#define ED_IMG_COMMIT_DELAY_MS  200     /* after the last chunk: let its ACK go out before leaving the network */

/* An image finished in RAM: written to flash with the network stopped (the
 * flash stalls the CPU), then the MAC re-synchronises and the result goes to
 * the server once the AP is heard again. */
static struct
{
    uint8_t  commitScheduled;
    int8_t   commitSchId;
    uint8_t  refresh;
    uint8_t  reportPending;
    uint8_t  index;
    uint8_t  result;
    uint8_t  flags;
    uint32_t dataLen;
    uint16_t crc;
    uint16_t eraseMs;
    uint16_t programMs;
} imgCommit;

static void edImageCommitProc(void* pData);
static void edImageSyncedEvent(uint8_t module, uint32_t event, uint32_t param);

/* ESL_REQ_ED_DISPLAY_IMAGE: the EPD refresh blocks for tens of seconds, so like
 * the image commit it runs with the network stopped, 200 ms after the request
 * (its ACK goes out first); the result goes to the server after the re-sync. */
static struct
{
    uint8_t scheduled;
    int8_t  schId;
    uint8_t index;
    uint8_t result;
    uint8_t reportPending;
} imgDisplay;

static void edImageDisplayProc(void* pData);
static void edImageDisplayReport(void);

/* ESL_REQ_ED_CLEAR_IMAGE: erasing slots stalls the CPU like an image commit, so it
 * runs with the network stopped 200 ms after the request (its ACK goes out first);
 * the result goes to the server after the re-sync. */
static struct
{
    uint8_t  scheduled;
    int8_t   schId;
    uint8_t  mask;          /* as requested */
    uint8_t  result;
    uint8_t  reportPending;
    uint16_t eraseMs;
} imgClear;

static void edImageClearProc(void* pData);
static void edImageClearReport(void);

/* Firmware update (spec 6.11, esl_ed_fw_update.c): a complete segment is written
 * like an image, with the network stopped 200 ms after its last chunk, and the
 * result goes to the server after the re-sync. A session that gets no data for
 * ED_FW_IDLE_TIMEOUT_MS is closed so the bulk buffer is not held forever. */
#define ED_FW_IDLE_TIMEOUT_MS   180000
#define ED_FW_WATCH_MS          30000
static struct
{
    uint8_t  commitScheduled;
    int8_t   commitSchId;
    int8_t   watchSchId;
    uint8_t  reportPending;
    uint8_t  event;
    uint8_t  result;
    uint16_t segIndex;
    uint16_t flashMs;
} fwCtl;

static void edFwReport(uint8_t event, uint8_t result, uint16_t segIndex, uint16_t flashMs);
static void edFwCommitProc(void* pData);
static void edFwWatchProc(void* pData);
static uint8_t edFwBusy(void);

static uint8_t rebootPending = 0;
static int8_t rebootSchId = PLATFORM_INVALID_INDEX;
static uint8_t* allocateCmdBuffer(int dataSize);
static void fillCommand(uint8_t* cmdBuf, uint32_t targetAddr, uint16_t cmd, uint8_t* data, uint32_t dataLen);

static int32_t cmdFinCallback(void* data)
{
    if(data)
        free(data);

    return 0;
}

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
    PUT_BE_32(&cmdBuf[ESL_CMD_HDR_OFFSET_TARGET], targetAddr);
    PUT_BE_16(&cmdBuf[ESL_CMD_HDR_OFFSET_CMD], cmd);
    PUT_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN], dataLen);
    PUT_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_SEQ], (commandSeqNo & 0xffffff));

    if(data && (dataLen != 0))
    {
        memcpy(&cmdBuf[ESL_CMD_HDR_OFFSET_DATA], data, dataLen);
    }

    commandSeqNo++;
}



void esl_process_command(uint32_t srcAddr, uint8_t* cmdBuf, int len)
{
    uint32_t targetAddr = LOAD_BE_32(&cmdBuf[ESL_CMD_HDR_OFFSET_TARGET]);
    uint16_t cmd = LOAD_BE_16(&cmdBuf[ESL_CMD_HDR_OFFSET_CMD]);
    uint32_t dataLen = LOAD_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN]);
    uint32_t seqNo = LOAD_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_SEQ]);
    
    if((targetAddr != 0xffffffff) && (targetAddr != platform_get_device_addr()))
    {
        APTX_INFO("Inavlid target address\n");
        return;
    }

    switch(cmd)
    {
        case ESL_REQ_DEVICE_REPORT:
            APTX_DEBUG("ESL_REQ_DEVICE_REPORT\n");
            esl_cmd_ed_report_device_info();
        break;

        case ESL_REQ_ED_TEST_DL:
            if(dataLen >= ESL_TEST_DL_HDR_LEN)
            {
                /* chunk from the PC tool (spec 6.10): one line, no dump */
                uint8_t* d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
                uint32_t total = LOAD_BE_32(&d[ESL_TEST_DL_HDR_OFFSET_TOTAL_LEN]);
                uint32_t offset = LOAD_BE_32(&d[ESL_TEST_DL_HDR_OFFSET_CHUNK_OFFSET]);
                uint16_t chunkIdx = LOAD_BE_16(&d[ESL_TEST_DL_HDR_OFFSET_CHUNK_INDEX]);
                uint16_t chunkNum = LOAD_BE_16(&d[ESL_TEST_DL_HDR_OFFSET_CHUNK_NUM]);

                if((chunkIdx < chunkNum) && (offset + (dataLen - ESL_TEST_DL_HDR_LEN) <= total))
                {
                    APTX_DEBUG("TEST_DL %u/%u off %lu len %u of %lu\n", chunkIdx + 1, chunkNum,
                               (unsigned long)offset, dataLen - ESL_TEST_DL_HDR_LEN, (unsigned long)total);
                    break;
                }
            }
            APTX_DEBUG("ESL_REQ_ED_TEST_DL len=%d seq=%d\n", dataLen, seqNo);
            PLATFORM_DUMP_BUFFER(&cmdBuf[0], len);
        break;

        case ESL_REQ_ED_UPDATE_IMAGE:
            esl_cmd_ed_image_chunk(&cmdBuf[ESL_CMD_HDR_OFFSET_DATA], dataLen, seqNo);
        break;

        case ESL_REQ_ED_REBOOT:
            esl_cmd_ed_reboot_request();
        break;

        case ESL_REQ_ED_DISPLAY_IMAGE:
            if(dataLen >= ESL_IMG_DISPLAY_REQ_LEN)
                esl_cmd_ed_display_image(cmdBuf[ESL_CMD_HDR_OFFSET_DATA]);
        break;

        case ESL_REQ_ED_FW_START:
            esl_cmd_ed_fw_start(&cmdBuf[ESL_CMD_HDR_OFFSET_DATA], dataLen);
        break;

        case ESL_REQ_ED_CLEAR_IMAGE:
            if(dataLen >= ESL_IMG_CLEAR_REQ_LEN)
                esl_cmd_ed_clear_image(cmdBuf[ESL_CMD_HDR_OFFSET_DATA]);
        break;

        case ESL_REQ_ED_FW_DATA:
            esl_cmd_ed_fw_data(&cmdBuf[ESL_CMD_HDR_OFFSET_DATA], dataLen);
        break;

        default:
        break;
    }

    //aptx_nwk_send_data(uint32_t addr, uint8_t* pData, uint8_t len);
}

void esl_cmd_ed_report_device_info()
{
    #define ED_DEVICE_INFO_LEN      34      /* the data written below, spec 6.3 */
    uint8_t* cmdBuf = allocateCmdBuffer(ED_DEVICE_INFO_LEN);
    uint8_t* dataPtr;
    uint32_t tempVal = 0;
    uint32_t infoLen;

    if(!cmdBuf)
        return;

    dataPtr = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
    fillCommand(cmdBuf, 0, ESL_EDRPT_INFO, NULL, 0);

    tempVal = platform_get_device_addr();
    PUT_BE_32(dataPtr, tempVal);
    dataPtr += 4;

    tempVal = aptx_ed_get_fw_version();
    PUT_BE_32(dataPtr, tempVal); //version
    dataPtr += 4;

    tempVal = aptx_ed_get_product_id();
    PUT_BE_32(dataPtr, tempVal); //device type
    dataPtr += 4;

    tempVal = platform_get_battry_voltage();
    PUT_BE_32(dataPtr, tempVal); //battery voltage
    dataPtr += 4;

    tempVal = platform_rf_get_last_rssi();
    PUT_BE_16(dataPtr, tempVal); //rssi
    dataPtr += 2;

    tempVal = aptx_mac_slave_get_master_addr();
    PUT_BE_32(dataPtr, tempVal); //parent
    dataPtr += 4;

    *dataPtr++ = (uint8_t)APTX_ED_EPD_PANEL_ID;   //EPD panel, WISE_EPD_PANEL_*, 0 = none
    *dataPtr++ = (uint8_t)APTX_ED_EPD_FORMAT;     //EPD pixel format, WISE_EPD_PIXEL_FMT_T
    PUT_BE_16(dataPtr, APTX_ED_EPD_WIDTH);        //EPD width, pixels
    dataPtr += 2;
    PUT_BE_16(dataPtr, APTX_ED_EPD_HEIGHT);       //EPD height, pixels
    dataPtr += 2;

    *dataPtr++ = esl_img_store_count();           //image slots in flash (0 = no store), spec 6.9

    tempVal = esl_ed_bulk_buf_size();             //bulk buffer bytes: the largest transfer the ED can stage
    PUT_BE_32(dataPtr, tempVal);
    dataPtr += 4;

    *dataPtr++ = esl_img_store_valid_mask();      //bit i = image slot i holds a valid image (byte 28 = slot count)

    infoLen = (uint32_t)(dataPtr - &cmdBuf[ESL_CMD_HDR_OFFSET_DATA]);   /* 34 bytes, see spec 6.3 */
    PUT_BE_24(&cmdBuf[ESL_CMD_HDR_OFFSET_LEN], infoLen);

    aptx_nwk_send_data(0, cmdBuf, ESL_CMD_HEADER_LEN + infoLen);
    free(cmdBuf);
}

void esl_cmd_ed_init()
{
    rebootPending = 0;
    rebootSchId = PLATFORM_INVALID_INDEX;
    aptx_event_register_handler(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_UL_DONE | APTX_EVT_MAC_UL_DROPPED, edRebootUlEvent);
    aptx_event_register_handler(APTX_EVT_MODULE_MAC, APTX_EVT_MAC_SYNCED, edImageSyncedEvent);
    memset(&imgCommit, 0, sizeof(imgCommit));
    imgCommit.commitSchId = PLATFORM_INVALID_INDEX;
    memset(&imgDisplay, 0, sizeof(imgDisplay));
    imgDisplay.schId = PLATFORM_INVALID_INDEX;
    memset(&imgClear, 0, sizeof(imgClear));
    imgClear.schId = PLATFORM_INVALID_INDEX;
    memset(&fwCtl, 0, sizeof(fwCtl));
    fwCtl.commitSchId = PLATFORM_INVALID_INDEX;
    fwCtl.watchSchId = PLATFORM_INVALID_INDEX;
    esl_img_store_init(APTX_ED_EPD_FORMAT, APTX_ED_EPD_WIDTH, APTX_ED_EPD_HEIGHT);
}

/* The commit itself: leave the network, flash, show, come back. */
static void edImageCommitProc(void* pData)
{
    uint32_t eraseMs = 0, programMs = 0;
    int8_t index = esl_img_store_pending_index();
    int32_t result;

    (void)pData;
    imgCommit.commitSchId = PLATFORM_INVALID_INDEX;
    imgCommit.commitScheduled = 0;
    if(index < 0)
        return;

    APTX_INFO("IMG: leaving the network to write slot %d\n", index);
    aptx_nwk_stop();
    platform_pm_sleep_lock();

    result = esl_img_store_commit_pending(&eraseMs, &programMs);
    imgCommit.index = (uint8_t)index;
    imgCommit.result = (result == APTX_NO_ERR) ? ESL_IMG_STORED_RESULT_OK : ESL_IMG_STORED_RESULT_FAILED;
    imgCommit.eraseMs = (uint16_t)eraseMs;
    imgCommit.programMs = (uint16_t)programMs;
    imgCommit.flags = 0;
    imgCommit.dataLen = 0;
    imgCommit.crc = 0;
    if(result == APTX_NO_ERR)
    {
        ESL_IMG_INFO_T info;

        if(APTX_NO_ERR == esl_img_store_get_info((uint8_t)index, &info))
        {
            imgCommit.dataLen = info.dataLen;
            imgCommit.crc = info.dataCrc;
        }
        if(imgCommit.refresh)
        {
            if(APTX_NO_ERR == esl_img_store_display((uint8_t)index))
                imgCommit.flags |= ESL_IMG_STORED_FLAG_DISPLAYED;
            APTX_INFO("IMG: slot %d shown on the EPD%s\n", index,
                      (imgCommit.flags & ESL_IMG_STORED_FLAG_DISPLAYED) ? "" : " FAILED");
        }
    }
    imgCommit.refresh = 0;
    imgCommit.reportPending = 1;

    platform_pm_sleep_unlock();
    APTX_INFO("IMG: slot %d %s, back to the network\n", index, (result == APTX_NO_ERR) ? "written" : "NOT written");
    aptx_nwk_start();
}

/* Synchronised again after the commit: tell the server what happened. */
static void edImageSyncedEvent(uint8_t module, uint32_t event, uint32_t param)
{
    uint8_t* cmdBuf;
    uint8_t* d;

    (void)module; (void)event; (void)param;
    if(imgDisplay.reportPending)
        edImageDisplayReport();
    if(imgClear.reportPending)
        edImageClearReport();
    if(fwCtl.reportPending)
    {
        fwCtl.reportPending = 0;
        edFwReport(fwCtl.event, fwCtl.result, fwCtl.segIndex, fwCtl.flashMs);
    }
    if(!imgCommit.reportPending)
        return;
    imgCommit.reportPending = 0;

    cmdBuf = allocateCmdBuffer(ESL_IMG_STORED_LEN);
    if(!cmdBuf)
        return;
    d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
    d[ESL_IMG_STORED_OFFSET_INDEX] = imgCommit.index;
    d[ESL_IMG_STORED_OFFSET_RESULT] = imgCommit.result;
    PUT_BE_32(&d[ESL_IMG_STORED_OFFSET_DATA_LEN], imgCommit.dataLen);
    PUT_BE_16(&d[ESL_IMG_STORED_OFFSET_CRC], imgCommit.crc);
    PUT_BE_16(&d[ESL_IMG_STORED_OFFSET_ERASE_MS], imgCommit.eraseMs);
    PUT_BE_16(&d[ESL_IMG_STORED_OFFSET_PROGRAM_MS], imgCommit.programMs);
    d[ESL_IMG_STORED_OFFSET_FLAGS] = imgCommit.flags;
    fillCommand(cmdBuf, 0, ESL_EDRPT_IMAGE_UPDATED, NULL, ESL_IMG_STORED_LEN);

    if(APTX_NO_ERR == aptx_nwk_send_data(0, cmdBuf, ESL_CMD_HEADER_LEN + ESL_IMG_STORED_LEN))
        APTX_INFO("IMG: stored report for slot %u queued\n", imgCommit.index);
    else
        APTX_INFO("IMG: stored report for slot %u not queued\n", imgCommit.index);
    free(cmdBuf);
}

static void edImageDisplayReport(void)
{
    uint8_t* cmdBuf = allocateCmdBuffer(ESL_IMG_DISPLAYED_LEN);

    imgDisplay.reportPending = 0;
    if(!cmdBuf)
        return;
    cmdBuf[ESL_CMD_HDR_OFFSET_DATA + ESL_IMG_DISPLAYED_OFFSET_INDEX] = imgDisplay.index;
    cmdBuf[ESL_CMD_HDR_OFFSET_DATA + ESL_IMG_DISPLAYED_OFFSET_RESULT] = imgDisplay.result;
    fillCommand(cmdBuf, 0, ESL_EDRPT_IMAGE_DISPLAYED, NULL, ESL_IMG_DISPLAYED_LEN);
    if(APTX_NO_ERR == aptx_nwk_send_data(0, cmdBuf, ESL_CMD_HEADER_LEN + ESL_IMG_DISPLAYED_LEN))
        APTX_INFO("IMG: display report for slot %u (result %u) queued\n", imgDisplay.index, imgDisplay.result);
    else
        APTX_INFO("IMG: display report for slot %u not queued\n", imgDisplay.index);
    free(cmdBuf);
}

/* The display itself: leave the network, refresh the panel, come back. */
static void edImageDisplayProc(void* pData)
{
    int32_t result;

    (void)pData;
    imgDisplay.schId = PLATFORM_INVALID_INDEX;
    imgDisplay.scheduled = 0;

    APTX_INFO("IMG: leaving the network to show slot %u\n", imgDisplay.index);
    aptx_nwk_stop();
    platform_pm_sleep_lock();
    result = esl_img_store_display(imgDisplay.index);
    platform_pm_sleep_unlock();
    imgDisplay.result = (result == APTX_NO_ERR) ? ESL_IMG_DISPLAYED_RESULT_OK : ESL_IMG_DISPLAYED_RESULT_FAILED;
    imgDisplay.reportPending = 1;
    APTX_INFO("IMG: slot %u %s, back to the network\n", imgDisplay.index,
              (result == APTX_NO_ERR) ? "shown" : "NOT shown");
    aptx_nwk_start();
}

/* ESL_REQ_ED_DISPLAY_IMAGE: check the slot now; an empty slot or a busy ED is
 * answered at once (no need to leave the network), otherwise the display is
 * scheduled and answered after the re-sync. */
void esl_cmd_ed_display_image(uint8_t index)
{
    ESL_IMG_INFO_T info;

    if(imgDisplay.scheduled || imgDisplay.reportPending || imgCommit.commitScheduled || imgCommit.reportPending ||
       imgClear.scheduled || imgClear.reportPending || (esl_img_store_pending_index() >= 0) || edFwBusy())
    {
        APTX_INFO("IMG: display of slot %u refused, busy\n", index);
        imgDisplay.index = index;
        imgDisplay.result = ESL_IMG_DISPLAYED_RESULT_BUSY;
        edImageDisplayReport();
        return;
    }
    if((APTX_NO_ERR != esl_img_store_get_info(index, &info)) || !info.valid)
    {
        APTX_INFO("IMG: display of slot %u refused, no image there\n", index);
        imgDisplay.index = index;
        imgDisplay.result = ESL_IMG_DISPLAYED_RESULT_EMPTY;
        edImageDisplayReport();
        return;
    }

    imgDisplay.index = index;
    imgDisplay.schId = platform_schlr_add_single(PLATFORM_MS_TO_TU(ED_IMG_COMMIT_DELAY_MS), edImageDisplayProc, NULL);
    if(imgDisplay.schId == PLATFORM_INVALID_INDEX)
    {
        APTX_INFO("IMG: no scheduler slot for the display of slot %u\n", index);
        imgDisplay.result = ESL_IMG_DISPLAYED_RESULT_BUSY;
        edImageDisplayReport();
        return;
    }
    imgDisplay.scheduled = 1;
    APTX_INFO("IMG: display of slot %u scheduled\n", index);
}

static void edImageClearReport(void)
{
    uint8_t* cmdBuf = allocateCmdBuffer(ESL_IMG_CLEARED_LEN);
    uint8_t* d;

    imgClear.reportPending = 0;
    if(!cmdBuf)
        return;
    d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
    d[ESL_IMG_CLEARED_OFFSET_MASK] = imgClear.mask;
    d[ESL_IMG_CLEARED_OFFSET_RESULT] = imgClear.result;
    d[ESL_IMG_CLEARED_OFFSET_VALID] = esl_img_store_valid_mask();
    PUT_BE_16(&d[ESL_IMG_CLEARED_OFFSET_ERASE_MS], imgClear.eraseMs);
    fillCommand(cmdBuf, 0, ESL_EDRPT_IMAGE_CLEARED, NULL, ESL_IMG_CLEARED_LEN);
    if(APTX_NO_ERR == aptx_nwk_send_data(0, cmdBuf, ESL_CMD_HEADER_LEN + ESL_IMG_CLEARED_LEN))
        APTX_INFO("IMG: clear report for mask %02x (result %u) queued\n", imgClear.mask, imgClear.result);
    else
        APTX_INFO("IMG: clear report for mask %02x not queued\n", imgClear.mask);
    free(cmdBuf);
}

/* The erase itself: leave the network, erase the selected slots, come back. */
static void edImageClearProc(void* pData)
{
    uint8_t n = esl_img_store_count();
    uint8_t i;
    uint32_t t0;
    int32_t result = APTX_NO_ERR;

    (void)pData;
    imgClear.schId = PLATFORM_INVALID_INDEX;
    imgClear.scheduled = 0;

    APTX_INFO("IMG: leaving the network to clear slots %02x\n", imgClear.mask);
    aptx_nwk_stop();
    platform_pm_sleep_lock();
    t0 = platform_get_tu();
    for(i = 0; (i < n) && (result == APTX_NO_ERR); i++)
    {
        if(imgClear.mask & (1u << i))
            result = esl_img_store_erase(i);
    }
    imgClear.eraseMs = (uint16_t)PLATFORM_TU_TO_MS(platform_time_diff(t0, platform_get_tu()));
    platform_pm_sleep_unlock();
    imgClear.result = (result == APTX_NO_ERR) ? ESL_IMG_CLEARED_RESULT_OK : ESL_IMG_CLEARED_RESULT_FAILED;
    imgClear.reportPending = 1;
    APTX_INFO("IMG: slots %02x %s in %u ms, back to the network\n", imgClear.mask,
              (result == APTX_NO_ERR) ? "erased" : "NOT all erased", imgClear.eraseMs);
    aptx_nwk_start();
}

/* ESL_REQ_ED_CLEAR_IMAGE: a mask that selects none of this ED's slots or a busy ED
 * is answered at once (no need to leave the network); otherwise the erase is
 * scheduled and answered after the re-sync. */
void esl_cmd_ed_clear_image(uint8_t mask)
{
    uint8_t n = esl_img_store_count();
    uint8_t slots = (n >= 8) ? 0xFF : (uint8_t)((1u << n) - 1u);

    imgClear.mask = mask;
    imgClear.eraseMs = 0;
    if(imgClear.scheduled || imgClear.reportPending || imgDisplay.scheduled || imgDisplay.reportPending ||
       imgCommit.commitScheduled || imgCommit.reportPending || (esl_img_store_pending_index() >= 0) || edFwBusy())
    {
        APTX_INFO("IMG: clear of slots %02x refused, busy\n", mask);
        imgClear.result = ESL_IMG_CLEARED_RESULT_BUSY;
        edImageClearReport();
        return;
    }
    if((mask & slots) == 0)
    {
        APTX_INFO("IMG: clear of slots %02x: no such slot (%u slots)\n", mask, n);
        imgClear.result = ESL_IMG_CLEARED_RESULT_NONE;
        edImageClearReport();
        return;
    }

    imgClear.schId = platform_schlr_add_single(PLATFORM_MS_TO_TU(ED_IMG_COMMIT_DELAY_MS), edImageClearProc, NULL);
    if(imgClear.schId == PLATFORM_INVALID_INDEX)
    {
        APTX_INFO("IMG: no scheduler slot for the clear of slots %02x\n", mask);
        imgClear.result = ESL_IMG_CLEARED_RESULT_BUSY;
        edImageClearReport();
        return;
    }
    imgClear.scheduled = 1;
    APTX_INFO("IMG: clear of slots %02x scheduled\n", mask);
}

void esl_cmd_ed_reboot_request()
{
    uint8_t* cmdBuf;

    if(rebootPending)
    {
        APTX_INFO("Reboot already pending\n");
        return;
    }

    cmdBuf = allocateCmdBuffer(0); //header only
    if(!cmdBuf)
        return;

    fillCommand(cmdBuf, 0, ESL_EDRPT_REBOOTED, NULL, 0);

    if(APTX_NO_ERR == aptx_nwk_send_data(0, cmdBuf, ESL_CMD_HEADER_LEN))
    {
        rebootPending = 1;
        APTX_INFO("Reboot requested, reply queued\n");
    }
    else
    {
        APTX_INFO("Reboot requested, reply not queued\n");
    }

    free(cmdBuf);
}

static void edRebootUlEvent(uint8_t module, uint32_t event, uint32_t param)
{
    (void)module;
    (void)param;

    if(!rebootPending || (rebootSchId != PLATFORM_INVALID_INDEX))
        return;

    if(aptx_mac_slave_ul_pending() != 0) //our reply is still behind other UL frames
        return;

    APTX_INFO("Reboot reply %s, reset in %d s\n", (event & APTX_EVT_MAC_UL_DONE)? "acked": "dropped", ED_REBOOT_DELAY_MS / 1000);
    rebootSchId = platform_schlr_add_single(PLATFORM_MS_TO_TU(ED_REBOOT_DELAY_MS), edRebootProc, NULL);
    if(rebootSchId == PLATFORM_INVALID_INDEX)
    {
        APTX_INFO("No scheduler slot, reset now\n");
        platform_soft_reset();
    }
}

static void edRebootProc(void* pData)
{
    (void)pData;
    platform_soft_reset();
}

/* XOR buf with the PRBS9 sequence of cli_cmd_per_test.c (x^9+x^5+1, seed 0x1FF,
 * LSB first: FF C1 FB E8 ...). Applying it twice restores the data, so the same
 * routine scrambles on the sender and descrambles here. */
static void eslEdPrbs9Xor(uint8_t* buf, uint32_t len)
{
    uint16_t lfsr = 0x1FF;
    uint32_t i;
    int b;

    for(i = 0; i < len; i++)
    {
        uint8_t v = 0;

        for(b = 0; b < 8; b++)
        {
            uint8_t fb = (uint8_t)((lfsr ^ (lfsr >> 4)) & 1);

            v |= (uint8_t)((lfsr & 1) << b);
            lfsr = (uint16_t)((lfsr >> 1) | (fb << 8));
        }

        buf[i] ^= v;
    }
}

/* ESL_REQ_ED_UPDATE_IMAGE: for now only report what arrived; storing the
 * chunks and refreshing the panel come later. */
void esl_cmd_ed_image_chunk(uint8_t* data, uint32_t dataLen, uint32_t seqNo)
{
    uint32_t chunkLen;
    uint16_t chunkIdx, chunkNum;
    uint32_t totalLen, offset;
    uint8_t flags, index;
    int32_t result;

    if(dataLen < ESL_IMG_HDR_LEN)
    {
        APTX_INFO("IMG: short header (%lu)\n", (unsigned long)dataLen);
        return;
    }
    if(edFwBusy())
    {
        /* the firmware update owns the stage (shared with the image slots) until the reboot */
        if(LOAD_BE_16(&data[ESL_IMG_HDR_OFFSET_CHUNK_INDEX]) == 0)
            APTX_INFO("IMG: refused, firmware update in progress\n");
        return;
    }

    chunkLen = dataLen - ESL_IMG_HDR_LEN;
    totalLen = LOAD_BE_32(&data[ESL_IMG_HDR_OFFSET_TOTAL_LEN]);
    offset = LOAD_BE_32(&data[ESL_IMG_HDR_OFFSET_CHUNK_OFFSET]);
    chunkIdx = LOAD_BE_16(&data[ESL_IMG_HDR_OFFSET_CHUNK_INDEX]);
    chunkNum = LOAD_BE_16(&data[ESL_IMG_HDR_OFFSET_CHUNK_NUM]);
    flags = data[ESL_IMG_HDR_OFFSET_FLAGS];

    if(flags & ESL_IMG_FLAG_SCRAMBLED)
        eslEdPrbs9Xor(&data[ESL_IMG_HDR_LEN], chunkLen);   /* back to the real image bytes */

    if(chunkIdx == 0)
    {
        APTX_INFO("IMG idx %u fmt %u %ux%u comp %u flags %02x total %lu\n",
              data[ESL_IMG_HDR_OFFSET_INDEX], data[ESL_IMG_HDR_OFFSET_FORMAT],
              LOAD_BE_16(&data[ESL_IMG_HDR_OFFSET_WIDTH]), LOAD_BE_16(&data[ESL_IMG_HDR_OFFSET_HEIGHT]),
              data[ESL_IMG_HDR_OFFSET_COMPRESS], data[ESL_IMG_HDR_OFFSET_FLAGS],
              (unsigned long)totalLen);
    }

    APTX_INFO("chunk %u/%u off %lu len %lu%s\n", chunkIdx + 1, chunkNum, (unsigned long)offset, (unsigned long)chunkLen,
              (chunkIdx + 1 == chunkNum) ? " (last)" : "");

    /*
    APTX_INFO("IMG idx %u fmt %u %ux%u comp %u flags %02x total %lu: chunk %u/%u off %lu len %lu%s\n",
              data[ESL_IMG_HDR_OFFSET_INDEX], data[ESL_IMG_HDR_OFFSET_FORMAT],
              LOAD_BE_16(&data[ESL_IMG_HDR_OFFSET_WIDTH]), LOAD_BE_16(&data[ESL_IMG_HDR_OFFSET_HEIGHT]),
              data[ESL_IMG_HDR_OFFSET_COMPRESS], data[ESL_IMG_HDR_OFFSET_FLAGS],
              (unsigned long)totalLen, chunkIdx + 1, chunkNum, (unsigned long)offset, (unsigned long)chunkLen,
              (chunkIdx + 1 == chunkNum) ? " (last)" : "");

    if(chunkLen)
    {
        uint32_t show = (chunkLen < 8) ? chunkLen : 8;
        uint32_t i;

        APTX_INFO("   data:");
        for(i = 0; i < show; i++)
            APTX_INFO(" %02x", data[ESL_IMG_HDR_LEN + i]);
        APTX_INFO("%s\n", (chunkLen > show) ? " ..." : "");
    }
    */
    
    /* store: chunk 0 opens the transfer, the chunks are collected in RAM, the
     * last one schedules the commit (flash write with the network stopped) */
    index = data[ESL_IMG_HDR_OFFSET_INDEX];
    if(chunkIdx == 0)
    {
        if(APTX_NO_ERR != esl_img_store_begin(index, data[ESL_IMG_HDR_OFFSET_FORMAT],
                                              LOAD_BE_16(&data[ESL_IMG_HDR_OFFSET_WIDTH]),
                                              LOAD_BE_16(&data[ESL_IMG_HDR_OFFSET_HEIGHT]),
                                              data[ESL_IMG_HDR_OFFSET_COMPRESS], flags, totalLen))
            return;
    }

    result = esl_img_store_write(index, offset, &data[ESL_IMG_HDR_LEN], chunkLen);
    if((result == APTX_NO_ERR) && (chunkIdx + 1 == chunkNum))
    {
        result = esl_img_store_finish(index, seqNo);
        if((result == APTX_NO_ERR) && !imgCommit.commitScheduled && !imgDisplay.scheduled && !imgClear.scheduled)
        {
            imgCommit.refresh = (flags & ESL_IMG_FLAG_REFRESH_EPD) ? 1 : 0;
            imgCommit.commitSchId = platform_schlr_add_single(PLATFORM_MS_TO_TU(ED_IMG_COMMIT_DELAY_MS), edImageCommitProc, NULL);
            if(imgCommit.commitSchId != PLATFORM_INVALID_INDEX)
                imgCommit.commitScheduled = 1;
            else
                APTX_INFO("IMG: no scheduler slot for the commit, image stays in RAM\n");
        }
    }
}

/* ---------------- firmware update (spec 6.11) ---------------- */

/* A session, a pending segment write or report, or a staged firmware: the stage
 * (shared with the image slots) belongs to the firmware update. */
static uint8_t edFwBusy(void)
{
    return esl_fw_session_open() || esl_fw_staged() || fwCtl.commitScheduled || fwCtl.reportPending;
}

static void edFwReport(uint8_t event, uint8_t result, uint16_t segIndex, uint16_t flashMs)
{
    uint8_t* cmdBuf = allocateCmdBuffer(ESL_FW_STATUS_LEN);
    uint8_t* d;
    uint16_t nextSeg;

    if(!cmdBuf)
        return;
    if(esl_fw_session_open())
        nextSeg = esl_fw_next_segment();
    else
        nextSeg = ((event == ESL_FW_EVT_COMPLETE) || ((event == ESL_FW_EVT_SEGMENT) && esl_fw_staged())) ? (uint16_t)(segIndex + 1) : 0;

    d = &cmdBuf[ESL_CMD_HDR_OFFSET_DATA];
    d[ESL_FW_STATUS_OFFSET_EVENT] = event;
    d[ESL_FW_STATUS_OFFSET_RESULT] = result;
    PUT_BE_16(&d[ESL_FW_STATUS_OFFSET_SEG_INDEX], segIndex);
    PUT_BE_16(&d[ESL_FW_STATUS_OFFSET_NEXT_SEG], nextSeg);
    PUT_BE_16(&d[ESL_FW_STATUS_OFFSET_FLASH_MS], flashMs);
    d[ESL_FW_STATUS_OFFSET_IMG_VALID] = esl_img_store_valid_mask();     /* slots the firmware has not reached */
    fillCommand(cmdBuf, 0, ESL_EDRPT_FW_STATUS, NULL, ESL_FW_STATUS_LEN);

    if(APTX_NO_ERR == aptx_nwk_send_data(0, cmdBuf, ESL_CMD_HEADER_LEN + ESL_FW_STATUS_LEN))
        APTX_INFO("FW: status event %u result %u segment %u queued\n", event, result, segIndex);
    else
        APTX_INFO("FW: status event %u result %u segment %u not queued\n", event, result, segIndex);
    free(cmdBuf);
}

static void edFwArmWatch(void)
{
    if(fwCtl.watchSchId == PLATFORM_INVALID_INDEX)
        fwCtl.watchSchId = platform_schlr_add_single(PLATFORM_MS_TO_TU(ED_FW_WATCH_MS), edFwWatchProc, NULL);
}

static void edFwWatchProc(void* pData)
{
    (void)pData;
    fwCtl.watchSchId = PLATFORM_INVALID_INDEX;
    if(!esl_fw_session_open())
        return;
    if(!fwCtl.commitScheduled && (esl_fw_idle_ms() >= ED_FW_IDLE_TIMEOUT_MS))
    {
        uint16_t seg = esl_fw_next_segment();

        APTX_INFO("FW: no data for %u s, session closed\n", ED_FW_IDLE_TIMEOUT_MS / 1000);
        esl_fw_close();
        edFwReport(ESL_FW_EVT_ABORTED, ESL_FW_RESULT_OK, seg, 0);
        return;
    }
    edFwArmWatch();
}

/* ESL_REQ_ED_FW_START: open (or, with fwLen 0, close) the session; answered at once. */
void esl_cmd_ed_fw_start(uint8_t* data, uint32_t dataLen)
{
    uint32_t fwLen;
    uint8_t result;

    if(dataLen < ESL_FW_START_LEN)
    {
        edFwReport(ESL_FW_EVT_STARTED, ESL_FW_RESULT_BAD_PARAM, 0, 0);
        return;
    }
    if(fwCtl.commitScheduled || imgDisplay.scheduled || imgCommit.commitScheduled || imgClear.scheduled ||
       (esl_img_store_pending_index() >= 0))
    {
        APTX_INFO("FW: start refused, a flash write or display is pending\n");
        edFwReport(ESL_FW_EVT_STARTED, ESL_FW_RESULT_BUSY, 0, 0);
        return;
    }

    fwLen = LOAD_BE_32(&data[ESL_FW_START_OFFSET_FW_LEN]);
    result = esl_fw_start(fwLen, LOAD_BE_16(&data[ESL_FW_START_OFFSET_FW_CRC]),
                          LOAD_BE_32(&data[ESL_FW_START_OFFSET_PRODUCT_ID]), LOAD_BE_32(&data[ESL_FW_START_OFFSET_SEG_SIZE]));
    if(fwLen == 0)
    {
        APTX_INFO("FW: session closed by the server\n");
        edFwReport(ESL_FW_EVT_ABORTED, ESL_FW_RESULT_OK, 0, 0);
        return;
    }
    edFwReport(ESL_FW_EVT_STARTED, result, 0, 0);
    if(result == ESL_FW_RESULT_OK)
        edFwArmWatch();
}

/* ESL_REQ_ED_FW_DATA: collect the chunk; a complete segment is written 200 ms
 * later (its ACK goes out first) with the network stopped. */
void esl_cmd_ed_fw_data(uint8_t* data, uint32_t dataLen)
{
    uint16_t segIndex, chunkIdx;
    uint32_t chunkLen;
    uint8_t result;

    if(dataLen < ESL_FW_HDR_LEN)
        return;

    chunkLen = dataLen - ESL_FW_HDR_LEN;
    segIndex = LOAD_BE_16(&data[ESL_FW_HDR_OFFSET_SEG_INDEX]);
    chunkIdx = LOAD_BE_16(&data[ESL_FW_HDR_OFFSET_CHUNK_INDEX]);
    if(data[ESL_FW_HDR_OFFSET_FLAGS] & ESL_IMG_FLAG_SCRAMBLED)
        eslEdPrbs9Xor(&data[ESL_FW_HDR_LEN], chunkLen);

    switch(esl_fw_chunk(segIndex, LOAD_BE_16(&data[ESL_FW_HDR_OFFSET_SEG_CRC]), chunkIdx,
                        LOAD_BE_16(&data[ESL_FW_HDR_OFFSET_CHUNK_NUM]), LOAD_BE_32(&data[ESL_FW_HDR_OFFSET_CHUNK_OFFSET]),
                        &data[ESL_FW_HDR_LEN], chunkLen, &result))
    {
        case ESL_FW_CHUNK_SEG_READY:
            if(fwCtl.commitScheduled)
                break;
            fwCtl.commitSchId = platform_schlr_add_single(PLATFORM_MS_TO_TU(ED_IMG_COMMIT_DELAY_MS), edFwCommitProc, NULL);
            if(fwCtl.commitSchId != PLATFORM_INVALID_INDEX)
                fwCtl.commitScheduled = 1;
            else
                APTX_INFO("FW: no scheduler slot for the segment write\n");     /* the server resends it after its timeout */
        break;

        case ESL_FW_CHUNK_SEG_DONE:
            edFwReport(esl_fw_staged() ? ESL_FW_EVT_COMPLETE : ESL_FW_EVT_SEGMENT, ESL_FW_RESULT_OK, segIndex, 0);
        break;

        case ESL_FW_CHUNK_ERROR:
            edFwReport(ESL_FW_EVT_SEGMENT, result, segIndex, 0);
        break;

        default:
        break;
    }
}

/* The segment write itself: leave the network, flash, come back. */
static void edFwCommitProc(void* pData)
{
    uint16_t seg;
    uint32_t ms;
    uint8_t complete, result;

    (void)pData;
    fwCtl.commitSchId = PLATFORM_INVALID_INDEX;
    fwCtl.commitScheduled = 0;
    if(!esl_fw_commit_ready())
        return;

    APTX_INFO("FW: leaving the network to write segment %u\n", esl_fw_next_segment() + 1);
    aptx_nwk_stop();
    platform_pm_sleep_lock();
    result = esl_fw_commit(&seg, &ms, &complete);
    platform_pm_sleep_unlock();

    fwCtl.event = complete ? ESL_FW_EVT_COMPLETE : ESL_FW_EVT_SEGMENT;
    fwCtl.result = result;
    fwCtl.segIndex = seg;
    fwCtl.flashMs = (ms > 0xFFFF) ? 0xFFFF : (uint16_t)ms;
    fwCtl.reportPending = 1;
    APTX_INFO("FW: back to the network\n");
    aptx_nwk_start();
}
