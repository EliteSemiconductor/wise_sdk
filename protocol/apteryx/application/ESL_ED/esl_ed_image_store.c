/*
 * ED image store, see esl_ed_image_store.h. Flash access goes through the
 * platform_storage_image_* primitives of platform_intf_storage.h.
 */

#include <string.h>

#include "apteryx.h"
#include "platform_intf/platform_intf.h"
#include "platform_intf/platform_intf_os.h"
#include "platform_intf/platform_intf_storage.h"
#include "esl_ed_image_store.h"
#include "esl_ed_bulk_buffer.h"
#include "wise_img_codec.h"

#define IMG_HDR_MAGIC               0x4553494DUL    /* 'ESIM' */
#define IMG_HDR_VERSION             1

/* header layout (big endian), bytes 0..23 are covered by hdrCrc */
#define IMG_HDR_OFFSET_MAGIC        0   /* 4 */
#define IMG_HDR_OFFSET_VERSION      4   /* 1 */
#define IMG_HDR_OFFSET_INDEX        5   /* 1 */
#define IMG_HDR_OFFSET_FORMAT       6   /* 1 */
#define IMG_HDR_OFFSET_COMPRESS     7   /* 1 */
#define IMG_HDR_OFFSET_WIDTH        8   /* 2 */
#define IMG_HDR_OFFSET_HEIGHT       10  /* 2 */
#define IMG_HDR_OFFSET_FLAGS        12  /* 1 */
#define IMG_HDR_OFFSET_RESERVED     13  /* 1 */
#define IMG_HDR_OFFSET_DATA_LEN     14  /* 4 */
#define IMG_HDR_OFFSET_DATA_CRC     18  /* 2 */
#define IMG_HDR_OFFSET_SEQ          20  /* 4 */
#define IMG_HDR_OFFSET_HDR_CRC      24  /* 2 */
#define IMG_HDR_CRC_LEN             24

#define IMG_ROW_BYTES(w, fmt)       ((((uint32_t)(w) * (((fmt) == 0) ? 1u : 2u)) + 7u) / 8u)  /* = WISE_EPD_ROW_BYTES */
#define IMG_READ_CHUNK              128

/* Panel of this build (apteryx_app_config.h of an ED with a panel defines these);
 * used when the store is first touched before esl_img_store_init() was called,
 * e.g. by the CLI in a build that never starts the network. */
#ifndef APTX_ED_EPD_FORMAT
#define APTX_ED_EPD_FORMAT      0
#define APTX_ED_EPD_WIDTH       0
#define APTX_ED_EPD_HEIGHT      0
#endif

/* RAM staging: the shared ED bulk buffer (esl_ed_bulk_buffer), held from
 * begin() until the image is committed or dropped */
#define IMG_BULK_OWNER          "image"

typedef struct
{
    uint8_t  active;        /* chunks are being collected */
    uint8_t  pending;       /* complete in RAM, waiting for commit */
    uint8_t  index;
    uint8_t  format;
    uint8_t  compress;
    uint8_t  flags;
    uint16_t width;
    uint16_t height;
    uint32_t totalLen;      /* bytes of the transfer (the compressed stream when compress != NONE) */
    uint32_t nextOffset;    /* transfer bytes received so far */
    uint32_t dataLen;       /* image bytes in buf (decoded) */
    uint32_t bufCap;        /* image bytes buf may hold: min(slot data area, bulk buffer) */
    uint32_t seq;
    uint16_t crc;           /* CRC-16 of the image bytes in buf */
    uint8_t* buf;           /* the bulk buffer while active or pending */
    WISE_IMG_CODEC_RLE_DEC_T dec;   /* ESL_IMG_COMPRESS_RLE: decoder state between chunks */
} IMG_RX_T;

static struct
{
    uint8_t  ready;
    uint8_t  initDone;      /* esl_img_store_init() ran (successfully or not) */
    uint8_t  slotNum;
    uint32_t areaSize;
    uint32_t eraseSize;
    uint32_t slotSize;
    uint32_t imageBytes;
    uint8_t  format;
    uint16_t width;
    uint16_t height;
    ESL_IMG_INFO_T table[ESL_IMG_STORE_MAX_IMAGES];
} store;

static IMG_RX_T rx;
static ESL_IMG_DISPLAY_CB displayCb = NULL;

/* End the transfer (collected or pending) and give the bulk buffer back. */
static void rxDrop(void)
{
    if(rx.buf)
        esl_ed_bulk_buf_release(rx.buf);
    rx.buf = NULL;
    rx.active = 0;
    rx.pending = 0;
}

/* Slots stack down from the top of the area (slot 0 = the last slotSize bytes),
 * so a firmware update, which fills the area from offset 0 up, reaches slot 0
 * last. */
static uint32_t slotOffset(uint8_t index)
{
    return store.areaSize - ((uint32_t)index + 1) * store.slotSize;
}

static int32_t readHeader(uint8_t index, ESL_IMG_INFO_T* info)
{
    uint8_t hdr[ESL_IMG_SLOT_HDR_LEN];
    uint32_t off = slotOffset(index);

    memset(info, 0, sizeof(*info));
    info->offset = off;

    if(APTX_NO_ERR != platform_storage_image_read(off, hdr, ESL_IMG_SLOT_HDR_LEN))
        return APTX_ERR;

    if(LOAD_BE_32(&hdr[IMG_HDR_OFFSET_MAGIC]) != IMG_HDR_MAGIC)
        return APTX_ERR;                                /* erased or foreign data */
    if(hdr[IMG_HDR_OFFSET_VERSION] != IMG_HDR_VERSION)
        return APTX_ERR;
    if(LOAD_BE_16(&hdr[IMG_HDR_OFFSET_HDR_CRC]) != platform_calc_crc16(hdr, IMG_HDR_CRC_LEN, 0))
        return APTX_ERR;
    if(hdr[IMG_HDR_OFFSET_INDEX] != index)
        return APTX_ERR;

    info->format = hdr[IMG_HDR_OFFSET_FORMAT];
    info->compress = hdr[IMG_HDR_OFFSET_COMPRESS];
    info->width = LOAD_BE_16(&hdr[IMG_HDR_OFFSET_WIDTH]);
    info->height = LOAD_BE_16(&hdr[IMG_HDR_OFFSET_HEIGHT]);
    info->flags = hdr[IMG_HDR_OFFSET_FLAGS];
    info->dataLen = LOAD_BE_32(&hdr[IMG_HDR_OFFSET_DATA_LEN]);
    info->dataCrc = LOAD_BE_16(&hdr[IMG_HDR_OFFSET_DATA_CRC]);
    info->seq = LOAD_BE_32(&hdr[IMG_HDR_OFFSET_SEQ]);

    if(info->dataLen > (store.slotSize - ESL_IMG_SLOT_HDR_LEN))
        return APTX_ERR;

    info->valid = 1;
    return APTX_NO_ERR;
}

/* First use before an explicit init: size the store for the build's panel. */
static void ensureInit(void)
{
    if(!store.initDone)
        esl_img_store_init(APTX_ED_EPD_FORMAT, APTX_ED_EPD_WIDTH, APTX_ED_EPD_HEIGHT);
}

int32_t esl_img_store_init_default(void)
{
    return esl_img_store_init(APTX_ED_EPD_FORMAT, APTX_ED_EPD_WIDTH, APTX_ED_EPD_HEIGHT);
}

int32_t esl_img_store_init(uint8_t format, uint16_t width, uint16_t height)
{
    uint8_t i;

    if(store.initDone && store.ready && (store.format == format) && (store.width == width) && (store.height == height))
        return APTX_NO_ERR;                 /* already sized for this panel: keep the table and any open transfer */

    memset(&store, 0, sizeof(store));
    rxDrop();
    memset(&rx, 0, sizeof(rx));
    store.initDone = 1;

    store.format = format;
    store.width = width;
    store.height = height;
    store.imageBytes = IMG_ROW_BYTES(width, format) * height;

    if(store.imageBytes == 0)
    {
        APTX_INFO("IMG store: no panel, disabled\n");
        return APTX_ERR;
    }
    if((APTX_NO_ERR != platform_storage_image_area(&store.areaSize, &store.eraseSize)) || (store.eraseSize == 0))
    {
        APTX_INFO("IMG store: no storage area (ESFU partition not found), disabled\n");
        return APTX_ERR;
    }

    store.slotSize = ROUND_UP(ESL_IMG_SLOT_HDR_LEN + store.imageBytes, store.eraseSize) * store.eraseSize;
    store.slotNum = (uint8_t)(store.areaSize / store.slotSize);
    if(store.slotNum > ESL_IMG_STORE_MAX_IMAGES)
        store.slotNum = ESL_IMG_STORE_MAX_IMAGES;
    store.ready = 1;

    for(i = 0; i < store.slotNum; i++)
        readHeader(i, &store.table[i]);

    APTX_INFO("IMG store: %u slots of %lu bytes (image %lu bytes, area %lu, sector %lu)\n",
              store.slotNum, (unsigned long)store.slotSize, (unsigned long)store.imageBytes,
              (unsigned long)store.areaSize, (unsigned long)store.eraseSize);
    if(store.imageBytes > esl_ed_bulk_buf_size())
        APTX_INFO("IMG store: a %lu-byte frame does not fit the %lu-byte bulk buffer (ESL_ED_BULK_BUF_SIZE): "
                  "image transfers will be refused\n", (unsigned long)store.imageBytes,
                  (unsigned long)esl_ed_bulk_buf_size());
    return APTX_NO_ERR;
}

uint8_t esl_img_store_count(void)
{
    ensureInit();
    return store.ready ? store.slotNum : 0;
}

uint8_t esl_img_store_valid_mask(void)
{
    uint8_t mask = 0;
    uint8_t i;

    ensureInit();
    for(i = 0; store.ready && (i < store.slotNum); i++)     /* slotNum <= ESL_IMG_STORE_MAX_IMAGES (8) */
        if(store.table[i].valid)
            mask |= (uint8_t)(1u << i);
    return mask;
}

void esl_img_store_forget_below(uint32_t end)
{
    uint8_t i;

    ensureInit();
    for(i = 0; store.ready && (i < store.slotNum); i++)
    {
        if(store.table[i].valid && (slotOffset(i) < end))
        {
            store.table[i].valid = 0;               /* its header (lowest part of the slot) is gone */
            APTX_INFO("IMG: slot %u overwritten by the firmware update\n", i);
        }
    }
}

uint32_t esl_img_store_slot_size(void)
{
    ensureInit();
    return store.ready ? store.slotSize : 0;
}

uint32_t esl_img_store_image_bytes(void)
{
    ensureInit();
    return store.imageBytes;
}

int32_t esl_img_store_get_info(uint8_t index, ESL_IMG_INFO_T* outInfo)
{
    ensureInit();
    if(!store.ready || (index >= store.slotNum) || !outInfo)
        return APTX_ERR;

    *outInfo = store.table[index];
    return APTX_NO_ERR;
}

int32_t esl_img_store_begin(uint8_t index, uint8_t format, uint16_t width, uint16_t height,
                            uint8_t compress, uint8_t flags, uint32_t totalLen)
{
    uint32_t cap;

    ensureInit();
    if(!store.ready || (index >= store.slotNum))
    {
        APTX_INFO("IMG: index %u out of range (%u slots)\n", index, store.slotNum);
        return APTX_ERR;
    }
    if((compress != ESL_IMG_COMPRESS_NONE) && (compress != ESL_IMG_COMPRESS_RLE))
    {
        APTX_INFO("IMG: compression %u not supported\n", compress);
        return APTX_ERR;
    }
    cap = store.slotSize - ESL_IMG_SLOT_HDR_LEN;
    if(cap > esl_ed_bulk_buf_size())
        cap = esl_ed_bulk_buf_size();
    /* an RLE stream may be longer than the image it decodes to; its decoded size is checked chunk by chunk */
    if((totalLen == 0) || ((compress == ESL_IMG_COMPRESS_NONE) && (totalLen > cap)))
    {
        APTX_INFO("IMG: %lu bytes do not fit (slot %lu, bulk buffer %lu)\n", (unsigned long)totalLen,
                  (unsigned long)(store.slotSize - ESL_IMG_SLOT_HDR_LEN), (unsigned long)esl_ed_bulk_buf_size());
        return APTX_ERR;
    }
    if(rx.pending)
    {
        APTX_INFO("IMG: slot %u still waiting to be written, transfer to %u refused\n", rx.index, index);
        return APTX_ERR;
    }

    /* RAM only: the flash is not touched until commit */
    {
        uint8_t* buf;

        if(rx.active)
        {
            APTX_INFO("IMG: transfer to slot %u superseded\n", rx.index);
            buf = rx.buf;                               /* keep the buffer we already hold */
        }
        else
        {
            buf = esl_ed_bulk_buf_acquire(IMG_BULK_OWNER, (compress == ESL_IMG_COMPRESS_NONE) ? totalLen : cap);
            if(!buf)
                return APTX_ERR;                        /* busy with another bulk transfer */
        }
        memset(&rx, 0, sizeof(rx));
        rx.buf = buf;
    }
    rx.active = 1;
    rx.index = index;
    rx.format = format;
    rx.compress = compress;
    rx.flags = flags;
    rx.width = width;
    rx.height = height;
    rx.totalLen = totalLen;
    rx.bufCap = cap;
    wise_img_codec_rle_dec_init(&rx.dec);
    return APTX_NO_ERR;
}

int32_t esl_img_store_write(uint8_t index, uint32_t offset, const uint8_t* data, uint32_t len)
{
    if(!rx.active || (index != rx.index))
        return APTX_ERR;                                /* no transfer open for this slot (missed chunk 0) */
    if(offset != rx.nextOffset)
    {
        APTX_INFO("IMG: chunk offset %lu, expected %lu: transfer dropped\n",
                  (unsigned long)offset, (unsigned long)rx.nextOffset);
        rxDrop();
        return APTX_ERR;
    }
    if((offset + len) > rx.totalLen)
    {
        APTX_INFO("IMG: chunk past the end (%lu + %lu > %lu)\n", (unsigned long)offset, (unsigned long)len,
                  (unsigned long)rx.totalLen);
        rxDrop();
        return APTX_ERR;
    }
    if(len == 0)
        return APTX_NO_ERR;

    if(rx.compress == ESL_IMG_COMPRESS_RLE)
    {
        uint32_t used = 0;
        uint32_t made = 0;

        /* one call takes the whole chunk unless the image outgrows the buffer */
        wise_img_codec_rle_dec_feed(&rx.dec, data, len, &rx.buf[rx.dataLen], rx.bufCap - rx.dataLen, &used, &made);
        rx.crc = platform_calc_crc16(&rx.buf[rx.dataLen], made, rx.crc);
        rx.dataLen += made;
        /* a full buffer with a packet still open needs at least one more byte */
        if((used < len) || ((rx.dataLen == rx.bufCap) && !wise_img_codec_rle_dec_done(&rx.dec)))
        {
            APTX_INFO("IMG: RLE image decodes past %lu bytes: transfer dropped\n", (unsigned long)rx.bufCap);
            rxDrop();
            return APTX_ERR;
        }
    }
    else
    {
        memcpy(&rx.buf[offset], data, len);
        rx.crc = platform_calc_crc16((uint8_t*)data, len, rx.crc);
        rx.dataLen = offset + len;
    }
    rx.nextOffset = offset + len;
    return APTX_NO_ERR;
}

int32_t esl_img_store_finish(uint8_t index, uint32_t seq)
{
    if(!rx.active || (index != rx.index))
        return APTX_ERR;

    if(rx.nextOffset != rx.totalLen)
    {
        APTX_INFO("IMG: incomplete (%lu of %lu bytes), slot %u left empty\n",
                  (unsigned long)rx.nextOffset, (unsigned long)rx.totalLen, index);
        rxDrop();
        return APTX_ERR;
    }
    if((rx.compress == ESL_IMG_COMPRESS_RLE) && (!wise_img_codec_rle_dec_done(&rx.dec) || (rx.dataLen == 0)))
    {
        APTX_INFO("IMG: RLE stream incomplete after %lu image bytes, slot %u left empty\n", (unsigned long)rx.dataLen, index);
        rxDrop();
        return APTX_ERR;
    }

    rx.active = 0;          /* the buffer stays ours until the commit */
    rx.seq = seq;
    rx.pending = 1;
    APTX_INFO("IMG: slot %u complete in RAM, %lu bytes (%lu received), crc %04x, waiting for commit\n",
              index, (unsigned long)rx.dataLen, (unsigned long)rx.totalLen, rx.crc);
    return APTX_NO_ERR;
}

int8_t esl_img_store_pending_index(void)
{
    return rx.pending ? (int8_t)rx.index : -1;
}

/* Flash work for the image waiting in RAM: erase the slot, program the bytes,
 * write the header. Blocks for the whole duration (hundreds of ms); the caller
 * makes sure the radio does not need the CPU meanwhile. */
int32_t esl_img_store_commit_pending(uint32_t* outEraseMs, uint32_t* outProgramMs)
{
    uint8_t hdr[ESL_IMG_SLOT_HDR_LEN];
    ESL_IMG_INFO_T* info;
    uint8_t index;
    uint32_t t0, t1, t2;
    uint32_t seq;

    if(outEraseMs)
        *outEraseMs = 0;
    if(outProgramMs)
        *outProgramMs = 0;
    if(!rx.pending)
        return APTX_ERR;

    index = rx.index;
    seq = rx.seq;
    rx.pending = 0;
    store.table[index].valid = 0;               /* the old image goes away now */

    t0 = platform_get_tu();
    if(APTX_NO_ERR != platform_storage_image_erase(slotOffset(index), store.slotSize))
    {
        APTX_INFO("IMG: erase of slot %u failed\n", index);
        rxDrop();
        return APTX_ERR;
    }
    t1 = platform_get_tu();
    if(APTX_NO_ERR != platform_storage_image_write(slotOffset(index) + ESL_IMG_SLOT_HDR_LEN, rx.buf, rx.dataLen))
    {
        APTX_INFO("IMG: flash write of slot %u failed\n", index);
        rxDrop();
        return APTX_ERR;
    }
    rxDrop();                                   /* the image is in flash: the bulk buffer is free again */

    memset(hdr, 0xFF, sizeof(hdr));
    PUT_BE_32(&hdr[IMG_HDR_OFFSET_MAGIC], IMG_HDR_MAGIC);
    hdr[IMG_HDR_OFFSET_VERSION] = IMG_HDR_VERSION;
    hdr[IMG_HDR_OFFSET_INDEX] = index;
    hdr[IMG_HDR_OFFSET_FORMAT] = rx.format;
    hdr[IMG_HDR_OFFSET_COMPRESS] = ESL_IMG_COMPRESS_NONE;    /* the slot holds the decoded image */
    PUT_BE_16(&hdr[IMG_HDR_OFFSET_WIDTH], rx.width);
    PUT_BE_16(&hdr[IMG_HDR_OFFSET_HEIGHT], rx.height);
    hdr[IMG_HDR_OFFSET_FLAGS] = rx.flags;
    hdr[IMG_HDR_OFFSET_RESERVED] = 0;
    PUT_BE_32(&hdr[IMG_HDR_OFFSET_DATA_LEN], rx.dataLen);
    PUT_BE_16(&hdr[IMG_HDR_OFFSET_DATA_CRC], rx.crc);
    PUT_BE_32(&hdr[IMG_HDR_OFFSET_SEQ], seq);
    PUT_BE_16(&hdr[IMG_HDR_OFFSET_HDR_CRC], platform_calc_crc16(hdr, IMG_HDR_CRC_LEN, 0));

    if(APTX_NO_ERR != platform_storage_image_write(slotOffset(index), hdr, ESL_IMG_SLOT_HDR_LEN))
    {
        APTX_INFO("IMG: header write failed, slot %u\n", index);
        return APTX_ERR;
    }
    t2 = platform_get_tu();
    if(outEraseMs)
        *outEraseMs = PLATFORM_TU_TO_MS(platform_time_diff(t0, t1));
    if(outProgramMs)
        *outProgramMs = PLATFORM_TU_TO_MS(platform_time_diff(t1, t2));

    info = &store.table[index];
    memset(info, 0, sizeof(*info));
    info->valid = 1;
    info->format = rx.format;
    info->compress = ESL_IMG_COMPRESS_NONE;
    info->flags = rx.flags;
    info->width = rx.width;
    info->height = rx.height;
    info->dataLen = rx.dataLen;
    info->dataCrc = rx.crc;
    info->seq = seq;
    info->offset = slotOffset(index);

    APTX_INFO("IMG: slot %u stored, %lu bytes, crc %04x, erase %lu ms, program %lu ms\n", index,
              (unsigned long)rx.dataLen, rx.crc, (unsigned long)PLATFORM_TU_TO_MS(platform_time_diff(t0, t1)),
              (unsigned long)PLATFORM_TU_TO_MS(platform_time_diff(t1, t2)));
    return APTX_NO_ERR;
}

void esl_img_store_abort(void)
{
    rxDrop();
}

int32_t esl_img_store_read(uint8_t index, uint32_t offset, uint8_t* buffer, uint32_t len)
{
    ESL_IMG_INFO_T* info;

    ensureInit();
    if(!store.ready || (index >= store.slotNum) || !buffer)
        return APTX_ERR;
    info = &store.table[index];
    if(!info->valid || ((offset + len) > info->dataLen))
        return APTX_ERR;

    return platform_storage_image_read(slotOffset(index) + ESL_IMG_SLOT_HDR_LEN + offset, buffer, len);
}

int32_t esl_img_store_verify(uint8_t index)
{
    uint8_t buf[IMG_READ_CHUNK];
    ESL_IMG_INFO_T* info;
    uint32_t done = 0;
    uint16_t crc = 0;

    ensureInit();
    if(!store.ready || (index >= store.slotNum))
        return APTX_ERR;
    info = &store.table[index];
    if(!info->valid)
        return APTX_ERR;

    while(done < info->dataLen)
    {
        uint32_t n = info->dataLen - done;

        if(n > IMG_READ_CHUNK)
            n = IMG_READ_CHUNK;
        if(APTX_NO_ERR != platform_storage_image_read(slotOffset(index) + ESL_IMG_SLOT_HDR_LEN + done, buf, n))
            return APTX_ERR;
        crc = platform_calc_crc16(buf, n, crc);
        done += n;
    }

    return (crc == info->dataCrc) ? APTX_NO_ERR : APTX_ERR;
}

int32_t esl_img_store_erase(uint8_t index)
{
    ensureInit();
    if(!store.ready || (index >= store.slotNum))
        return APTX_ERR;
    if((rx.active || rx.pending) && (rx.index == index))
        rxDrop();

    store.table[index].valid = 0;
    return platform_storage_image_erase(slotOffset(index), store.slotSize);
}

void esl_img_store_set_display_cb(ESL_IMG_DISPLAY_CB cb)
{
    displayCb = cb;
}

int32_t esl_img_store_display(uint8_t index)
{
    ensureInit();
    if(!store.ready || (index >= store.slotNum) || !store.table[index].valid)
        return APTX_ERR;
    if(!displayCb)
    {
        APTX_INFO("IMG: no display handler registered\n");
        return APTX_ERR;
    }

    return displayCb(index);
}
