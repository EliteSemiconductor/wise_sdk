/*
 * ED image store: images received with ESL_REQ_ED_UPDATE_IMAGE (spec 6.9) are
 * kept in the flash area the platform provides (ER8130: the ESFU partition of
 * wise_file_system, see platform_intf_storage.h). The area is cut into equal
 * slots, one per image index, each starting on an erase-sector boundary and
 * stacked down from the top of the area (slot 0 ends where the area ends):
 *
 *   slot i = [64-byte header][image bytes]...padding to a multiple of the
 *   erase size; slot size = ROUND_UP(64 + frame bytes of the panel, erase size)
 *   number of slots = min(ESL_IMG_STORE_MAX_IMAGES, area size / slot size)
 *   slot i offset = area size - (i + 1) * slot size
 *
 * The chunks of a transfer are collected in the ED bulk buffer
 * (esl_ed_bulk_buffer, ESL_ED_BULK_BUF_SIZE); an image larger than that buffer
 * is refused. An ESL_IMG_COMPRESS_RLE transfer (middleware/wise_img_codec) is
 * decoded chunk by chunk into the buffer as it arrives, so the buffer and the
 * slot always hold the plain image. Nothing touches the flash while the radio is busy. After the last
 * chunk the caller commits: erase the slot, program the image, write the
 * header last, so a slot whose header is erased (or fails its CRC) holds no
 * image. Flash erase and program stall the CPU for long enough to break the
 * slot timing, so the ESL layer leaves the network for the commit and
 * re-synchronises afterwards. The area is also the firmware update stage
 * (esl_ed_fw_update), written from offset 0 up: a firmware only overwrites the
 * slots it reaches, highest index first, and since a slot's header is its
 * lowest part, a slot it reaches at all loses its header and reads empty. The
 * store rediscovers what is there at init by reading the headers.
 */

#ifndef __ESL_ED_IMAGE_STORE_H
#define __ESL_ED_IMAGE_STORE_H

#include <stdint.h>

#define ESL_IMG_STORE_MAX_IMAGES    8
#define ESL_IMG_SLOT_HDR_LEN        64

typedef struct
{
    uint8_t  valid;         /* header present and consistent */
    uint8_t  format;        /* WISE_EPD_PIXEL_FMT_T value as sent in the chunk header */
    uint8_t  compress;      /* ESL_IMG_COMPRESS_* of the stored bytes: always NONE (RLE transfers are decoded on receipt) */
    uint8_t  flags;         /* ESL_IMG_FLAG_* of the transfer (informational) */
    uint16_t width;
    uint16_t height;
    uint32_t dataLen;       /* image bytes stored after the header */
    uint16_t dataCrc;       /* CRC-16 (platform_calc_crc16) of the image bytes */
    uint32_t seq;           /* ESL sequence number of the last chunk */
    uint32_t offset;        /* slot offset inside the image area */
} ESL_IMG_INFO_T;

typedef int32_t (*ESL_IMG_DISPLAY_CB)(uint8_t index);

/* Size the slots for the panel and read the headers already in flash.
 * format/width/height 0 (no panel) or no storage area -> 0 slots. Calling it
 * again for the same panel is a no-op. The _default variant uses the build's
 * APTX_ED_EPD_* panel; every other function initialises the store on first use
 * the same way, so the CLI works without the network ever being started. */
int32_t esl_img_store_init(uint8_t format, uint16_t width, uint16_t height);
int32_t esl_img_store_init_default(void);

uint8_t esl_img_store_count(void);              /* slots (max images) */
uint8_t esl_img_store_valid_mask(void);         /* bit i set = slot i holds a valid image */
void esl_img_store_forget_below(uint32_t end);  /* firmware update wrote [0, end) of the area: drop the slots starting there */
uint32_t esl_img_store_slot_size(void);
uint32_t esl_img_store_image_bytes(void);       /* frame bytes of the panel */
int32_t esl_img_store_get_info(uint8_t index, ESL_IMG_INFO_T* outInfo);

/* Transfer: begin() opens the receive state (RAM only), write() takes the
 * chunks in order (offset must continue where the previous one ended; for an
 * RLE transfer, offsets and totalLen count the compressed stream),
 * finish() checks completeness and leaves the image pending for commit().
 * commit_pending() does the flash work: erase, program, header; it reports
 * the erase and program times. begin() refuses while a commit is pending. */
int32_t esl_img_store_begin(uint8_t index, uint8_t format, uint16_t width, uint16_t height,
                            uint8_t compress, uint8_t flags, uint32_t totalLen);
int32_t esl_img_store_write(uint8_t index, uint32_t offset, const uint8_t* data, uint32_t len);
int32_t esl_img_store_finish(uint8_t index, uint32_t seq);
int8_t esl_img_store_pending_index(void);       /* slot waiting for commit, -1 = none */
int32_t esl_img_store_commit_pending(uint32_t* outEraseMs, uint32_t* outProgramMs);
void esl_img_store_abort(void);

int32_t esl_img_store_read(uint8_t index, uint32_t offset, uint8_t* buffer, uint32_t len);
int32_t esl_img_store_verify(uint8_t index);    /* APTX_NO_ERR when the stored bytes match the header CRC */
int32_t esl_img_store_erase(uint8_t index);

/* The application (which owns the EPD driver) registers how to show a stored image. */
void esl_img_store_set_display_cb(ESL_IMG_DISPLAY_CB cb);
int32_t esl_img_store_display(uint8_t index);

#endif
