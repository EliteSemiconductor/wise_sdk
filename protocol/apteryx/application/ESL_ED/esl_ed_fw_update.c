/*
 * ED firmware update, see esl_ed_fw_update.h.
 */

#include <string.h>

#include "apteryx.h"
#include "platform_intf/platform_intf.h"
#include "platform_intf/platform_intf_os.h"
#include "platform_intf/platform_intf_storage.h"
#include "esl_ed_fw_update.h"
#include "esl_ed_bulk_buffer.h"
#include "esl_ed_image_store.h"

#define FW_BULK_OWNER       "fw"
#define FW_CRC_SEED         0xFFFF      /* CRC-16/KERMIT as wise_file_system checks the partition */
#define FW_READ_CHUNK       128

static struct
{
    uint8_t  open;          /* session running: segments expected */
    uint8_t  staged;        /* all segments stored, stage valid: waiting for the reboot */
    uint8_t* buf;           /* the bulk buffer while open */
    uint32_t fwLen;
    uint16_t fwCrc;
    uint32_t segSize;
    uint16_t segCount;
    uint16_t nextSeg;       /* the segment being collected / expected */
    uint16_t fwCrcRun;      /* CRC of the segments stored so far */
    uint32_t eraseSize;
    uint32_t lastActivity;  /* tu */
    /* the segment being collected */
    uint32_t segLen;
    uint32_t expected;      /* next chunk offset */
    uint16_t segCrc;
    uint8_t  broken;        /* a chunk was missing: wait for the segment again from chunk 0 */
    uint8_t  ready;         /* complete and CRC ok, waiting for esl_fw_commit() */
} fw;

static uint32_t fwSegLen(uint16_t seg)
{
    uint32_t off = (uint32_t)seg * fw.segSize;

    return ((fw.fwLen - off) < fw.segSize) ? (fw.fwLen - off) : fw.segSize;
}

static void fwRestartSegment(void)
{
    fw.segLen = fwSegLen(fw.nextSeg);
    fw.expected = 0;
    fw.broken = 0;
    fw.ready = 0;
}

void esl_fw_close(void)
{
    if(fw.buf)
        esl_ed_bulk_buf_release(fw.buf);
    memset(&fw, 0, sizeof(fw));
}

uint8_t esl_fw_start(uint32_t fwLen, uint16_t fwCrc, uint32_t productId, uint32_t segSize)
{
    uint32_t areaSize = 0, eraseSize = 0;
    uint8_t* buf;

    esl_fw_close();                     /* a new start always replaces the old session */
    if(fwLen == 0)
        return ESL_FW_RESULT_OK;        /* just the close */

    if(APTX_NO_ERR != platform_storage_image_area(&areaSize, &eraseSize))
        return ESL_FW_RESULT_NO_STORAGE;
    if(productId != aptx_ed_get_product_id())
    {
        APTX_INFO("FW: product %08lx refused, this ED is %08lx\n", (unsigned long)productId,
                  (unsigned long)aptx_ed_get_product_id());
        return ESL_FW_RESULT_PRODUCT;
    }
    if((fwLen > areaSize) || (segSize == 0) || (segSize % eraseSize) || (segSize > esl_ed_bulk_buf_size()) ||
       (((fwLen + segSize - 1) / segSize) > 0xFFFF))
    {
        APTX_INFO("FW: %lu bytes in %lu-byte segments do not fit (stage %lu, buffer %lu)\n", (unsigned long)fwLen,
                  (unsigned long)segSize, (unsigned long)areaSize, (unsigned long)esl_ed_bulk_buf_size());
        return ESL_FW_RESULT_BAD_PARAM;
    }

    buf = esl_ed_bulk_buf_acquire(FW_BULK_OWNER, segSize);
    if(!buf)
        return ESL_FW_RESULT_BUSY;

    fw.open = 1;
    fw.buf = buf;
    fw.fwLen = fwLen;
    fw.fwCrc = fwCrc;
    fw.segSize = segSize;
    fw.segCount = (uint16_t)((fwLen + segSize - 1) / segSize);
    fw.nextSeg = 0;
    fw.fwCrcRun = FW_CRC_SEED;
    fw.eraseSize = eraseSize;
    fw.lastActivity = platform_get_tu();
    fwRestartSegment();
    APTX_INFO("FW: session open, %lu bytes crc %04x, %u segments of %lu\n", (unsigned long)fwLen, fwCrc,
              fw.segCount, (unsigned long)segSize);
    return ESL_FW_RESULT_OK;
}

uint8_t esl_fw_session_open(void)
{
    return fw.open;
}

uint8_t esl_fw_staged(void)
{
    return fw.staged;
}

uint8_t esl_fw_commit_ready(void)
{
    return fw.open && fw.ready;
}

uint16_t esl_fw_next_segment(void)
{
    return fw.nextSeg;
}

uint16_t esl_fw_segment_count(void)
{
    return fw.segCount;
}

uint32_t esl_fw_idle_ms(void)
{
    if(!fw.open)
        return 0;
    return PLATFORM_TU_TO_MS(platform_time_diff(fw.lastActivity, platform_get_tu()));
}

ESL_FW_CHUNK_T esl_fw_chunk(uint16_t segIndex, uint16_t segCrc, uint16_t chunkIdx, uint16_t chunkNum,
                            uint32_t offset, const uint8_t* data, uint32_t len, uint8_t* outResult)
{
    uint8_t last = (chunkNum != 0) && (chunkIdx + 1 == chunkNum);

    *outResult = ESL_FW_RESULT_OK;

    if(fw.staged || (fw.open && (segIndex < fw.nextSeg)))
        return last ? ESL_FW_CHUNK_SEG_DONE : ESL_FW_CHUNK_IGNORED;     /* stored before: only the report was lost */

    if(!fw.open)
    {
        *outResult = ESL_FW_RESULT_NO_SESSION;
        return last ? ESL_FW_CHUNK_ERROR : ESL_FW_CHUNK_IGNORED;
    }

    if((segIndex != fw.nextSeg) || fw.ready)
    {
        /* a later segment (one went missing), or the expected one again while its commit is pending */
        if(fw.ready)
            return ESL_FW_CHUNK_IGNORED;
        *outResult = ESL_FW_RESULT_SEQUENCE;
        return last ? ESL_FW_CHUNK_ERROR : ESL_FW_CHUNK_IGNORED;
    }

    fw.lastActivity = platform_get_tu();
    if(chunkIdx == 0)
    {
        fwRestartSegment();             /* the segment (again) from its start */
        fw.segCrc = segCrc;
    }

    if(!fw.broken)
    {
        if((offset < fw.expected) && (offset + len <= fw.expected))
            return ESL_FW_CHUNK_IGNORED;    /* duplicate */
        if((offset != fw.expected) || (offset + len > fw.segLen))
            fw.broken = 1;
        else
        {
            memcpy(&fw.buf[offset], data, len);
            fw.expected += len;
        }
    }

    if(!last)
        return ESL_FW_CHUNK_TAKEN;

    if(fw.broken || (fw.expected != fw.segLen))
    {
        APTX_INFO("FW: segment %u incomplete (%lu of %lu bytes)\n", segIndex, (unsigned long)fw.expected,
                  (unsigned long)fw.segLen);
        fwRestartSegment();
        *outResult = ESL_FW_RESULT_SEQUENCE;
        return ESL_FW_CHUNK_ERROR;
    }
    if(platform_calc_crc16(fw.buf, fw.segLen, FW_CRC_SEED) != fw.segCrc)
    {
        APTX_INFO("FW: segment %u crc mismatch\n", segIndex);
        fwRestartSegment();
        *outResult = ESL_FW_RESULT_SEG_CRC;
        return ESL_FW_CHUNK_ERROR;
    }

    fw.ready = 1;
    APTX_INFO("FW: segment %u/%u complete in RAM, %lu bytes\n", segIndex + 1, fw.segCount, (unsigned long)fw.segLen);
    return ESL_FW_CHUNK_SEG_READY;
}

/* CRC of the stage's bytes [offset, offset + len) as written */
static int32_t fwReadBackCrc(uint32_t offset, uint32_t len, uint16_t* outCrc)
{
    uint8_t tmp[FW_READ_CHUNK];
    uint16_t crc = FW_CRC_SEED;

    while(len)
    {
        uint32_t n = (len > sizeof(tmp)) ? sizeof(tmp) : len;

        if(APTX_NO_ERR != platform_storage_image_read(offset, tmp, n))
            return APTX_ERR;
        crc = platform_calc_crc16(tmp, n, crc);
        offset += n;
        len -= n;
    }
    *outCrc = crc;
    return APTX_NO_ERR;
}

uint8_t esl_fw_commit(uint16_t* outSeg, uint32_t* outMs, uint8_t* outComplete)
{
    uint32_t off, eraseLen, t0;
    uint16_t crc = 0;
    uint8_t result = ESL_FW_RESULT_OK;

    *outSeg = fw.nextSeg;
    *outMs = 0;
    *outComplete = 0;
    if(!fw.open || !fw.ready)
        return ESL_FW_RESULT_NO_SESSION;

    off = (uint32_t)fw.nextSeg * fw.segSize;
    eraseLen = ((fw.segLen + fw.eraseSize - 1) / fw.eraseSize) * fw.eraseSize;
    t0 = platform_get_tu();

    /* before the first byte lands, the AppLoader must stop seeing an old valid stage */
    if((fw.nextSeg == 0) && (APTX_NO_ERR != platform_storage_fw_stage_invalidate()))
        result = ESL_FW_RESULT_FLASH;
    if((result == ESL_FW_RESULT_OK) &&
       ((APTX_NO_ERR != platform_storage_image_erase(off, eraseLen)) ||
        (APTX_NO_ERR != platform_storage_image_write(off, fw.buf, fw.segLen)) ||
        (APTX_NO_ERR != fwReadBackCrc(off, fw.segLen, &crc)) || (crc != fw.segCrc)))
        result = ESL_FW_RESULT_FLASH;
    *outMs = PLATFORM_TU_TO_MS(platform_time_diff(t0, platform_get_tu()));
    fw.lastActivity = platform_get_tu();

    /* image slots share the area from the top down: the ones this segment reached are gone
     * (also after a failed write, the erase may have happened) */
    esl_img_store_forget_below(off + eraseLen);

    if(result != ESL_FW_RESULT_OK)
    {
        APTX_INFO("FW: segment %u NOT written\n", fw.nextSeg);
        fwRestartSegment();             /* the server sends it again */
        return result;
    }

    fw.fwCrcRun = platform_calc_crc16(fw.buf, fw.segLen, fw.fwCrcRun);
    APTX_INFO("FW: segment %u/%u written at %05lx in %lu ms\n", fw.nextSeg + 1, fw.segCount, (unsigned long)off,
              (unsigned long)*outMs);
    fw.nextSeg++;
    if(fw.nextSeg < fw.segCount)
    {
        fwRestartSegment();
        return ESL_FW_RESULT_OK;
    }

    /* last segment: whole-firmware check, then the stage becomes valid for the AppLoader */
    *outComplete = 1;
    if(fw.fwCrcRun != fw.fwCrc)
    {
        APTX_INFO("FW: firmware crc %04x, expected %04x\n", fw.fwCrcRun, fw.fwCrc);
        result = ESL_FW_RESULT_FW_CRC;
    }
    else if(APTX_NO_ERR != platform_storage_fw_stage_validate(fw.fwLen, fw.fwCrc))
    {
        APTX_INFO("FW: stage not validated\n");
        result = ESL_FW_RESULT_FLASH;
    }

    esl_fw_close();
    if(result == ESL_FW_RESULT_OK)
    {
        fw.staged = 1;                  /* kept until the reboot: no more image writes into the stage */
        APTX_INFO("FW: firmware staged, installed at the next boot\n");
    }
    return result;
}
