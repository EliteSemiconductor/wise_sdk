/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

#include <stddef.h>
#include <string.h>

#include "wise_img_codec.h"

#define RLE_MAX_PACKET (128u) /* bytes covered by one literal or run packet */
#define RLE_MIN_RUN (3u)      /* shorter runs stay in a literal packet */
#define RLE_CTRL_NOP (0x80u)

/* Control byte: 0x00..0x7F literal of n + 1 bytes, 0x81..0xFF run of 257 - n. */
#define RLE_LIT_CTRL(len) ((uint8_t)((len) - 1u))
#define RLE_RUN_CTRL(len) ((uint8_t)(257u - (len)))

enum {
    E_RLE_DEC_CTRL = 0, /* next input byte is a control byte */
    E_RLE_DEC_VALUE,    /* next input byte is the value of a run */
    E_RLE_DEC_LITERAL,  /* copying count literal bytes */
    E_RLE_DEC_RUN,      /* writing count copies of value */
};

static uint32_t _rle_run_len(const uint8_t *src, uint32_t len)
{
    uint32_t n   = 1;
    uint32_t max = (len < RLE_MAX_PACKET) ? len : RLE_MAX_PACKET;

    while ((n < max) && (src[n] == src[0])) {
        n++;
    }

    return n;
}

WISE_STATUS wise_img_codec_rle_encode(const uint8_t *src, uint32_t srcLen, uint8_t *dst, uint32_t dstSize, uint32_t *dstLen)
{
    uint32_t in     = 0;
    uint32_t out    = 0;
    uint32_t litPos = 0; /* start of the pending literal in src */
    uint32_t litLen = 0;

    if ((dst == NULL) || (dstLen == NULL) || ((src == NULL) && (srcLen > 0))) {
        return WISE_IMG_CODEC_ERR_PARAM;
    }

    while (in <= srcLen) {
        uint32_t run  = (in < srcLen) ? _rle_run_len(&src[in], srcLen - in) : 0;
        uint8_t isRun = (run >= RLE_MIN_RUN) || ((run == 2) && (litLen == 0));

        /* Close the pending literal before a run, when it is full, or at the end. */
        if ((litLen > 0) && (isRun || (litLen == RLE_MAX_PACKET) || (in == srcLen))) {
            if ((dstSize - out) < (litLen + 1)) {
                return WISE_IMG_CODEC_ERR_NO_SPACE;
            }
            dst[out++] = RLE_LIT_CTRL(litLen);
            memcpy(&dst[out], &src[litPos], litLen);
            out    += litLen;
            litLen  = 0;
        }

        if (in == srcLen) {
            break;
        }

        if (isRun) {
            if ((dstSize - out) < 2) {
                return WISE_IMG_CODEC_ERR_NO_SPACE;
            }
            dst[out++]  = RLE_RUN_CTRL(run);
            dst[out++]  = src[in];
            in         += run;
        } else {
            if (litLen == 0) {
                litPos = in;
            }
            litLen++;
            in++;
        }
    }

    *dstLen = out;
    return WISE_SUCCESS;
}

WISE_STATUS wise_img_codec_rle_dec_init(WISE_IMG_CODEC_RLE_DEC_T *dec)
{
    if (dec == NULL) {
        return WISE_IMG_CODEC_ERR_PARAM;
    }

    dec->state = E_RLE_DEC_CTRL;
    dec->value = 0;
    dec->count = 0;

    return WISE_SUCCESS;
}

WISE_STATUS wise_img_codec_rle_dec_feed(WISE_IMG_CODEC_RLE_DEC_T *dec, const uint8_t *src, uint32_t srcLen, uint8_t *dst, uint32_t dstSize,
                                        uint32_t *srcUsed, uint32_t *dstLen)
{
    uint32_t in  = 0;
    uint32_t out = 0;

    if ((dec == NULL) || (srcUsed == NULL) || (dstLen == NULL) || ((src == NULL) && (srcLen > 0)) || ((dst == NULL) && (dstSize > 0))) {
        return WISE_IMG_CODEC_ERR_PARAM;
    }

    for (;;) {
        uint32_t n;

        if (dec->state == E_RLE_DEC_RUN) {
            /* Drain the run first, so returning with the input used up means no output is pending. */
            n = dstSize - out;
            if (n == 0) {
                break;
            }
            if (n > dec->count) {
                n = dec->count;
            }
            memset(&dst[out], dec->value, n);
            out        += n;
            dec->count -= (uint8_t)n;
            if (dec->count == 0) {
                dec->state = E_RLE_DEC_CTRL;
            }
            continue;
        }

        if (in == srcLen) {
            break;
        }

        if (dec->state == E_RLE_DEC_CTRL) {
            uint8_t ctrl = src[in++];

            if (ctrl < RLE_CTRL_NOP) {
                dec->count = (uint8_t)(ctrl + 1u);
                dec->state = E_RLE_DEC_LITERAL;
            } else if (ctrl > RLE_CTRL_NOP) {
                dec->count = (uint8_t)(257u - ctrl);
                dec->state = E_RLE_DEC_VALUE;
            }
        } else if (dec->state == E_RLE_DEC_VALUE) {
            dec->value = src[in++];
            dec->state = E_RLE_DEC_RUN;
        } else { /* E_RLE_DEC_LITERAL */
            n = dstSize - out;
            if (n == 0) {
                break;
            }
            if (n > (srcLen - in)) {
                n = srcLen - in;
            }
            if (n > dec->count) {
                n = dec->count;
            }
            memcpy(&dst[out], &src[in], n);
            in         += n;
            out        += n;
            dec->count -= (uint8_t)n;
            if (dec->count == 0) {
                dec->state = E_RLE_DEC_CTRL;
            }
        }
    }

    *srcUsed = in;
    *dstLen  = out;
    return WISE_SUCCESS;
}

uint8_t wise_img_codec_rle_dec_done(const WISE_IMG_CODEC_RLE_DEC_T *dec)
{
    return (dec != NULL) && (dec->state == E_RLE_DEC_CTRL);
}

WISE_STATUS wise_img_codec_rle_decode(const uint8_t *src, uint32_t srcLen, uint8_t *dst, uint32_t dstSize, uint32_t *dstLen)
{
    WISE_IMG_CODEC_RLE_DEC_T dec;
    WISE_STATUS status;
    uint32_t used = 0;

    if (dstLen == NULL) {
        return WISE_IMG_CODEC_ERR_PARAM;
    }

    wise_img_codec_rle_dec_init(&dec);
    status = wise_img_codec_rle_dec_feed(&dec, src, srcLen, dst, dstSize, &used, dstLen);
    if (status != WISE_SUCCESS) {
        return status;
    }

    if ((used < srcLen) || (dec.state == E_RLE_DEC_RUN)) {
        return WISE_IMG_CODEC_ERR_NO_SPACE;
    }

    if (!wise_img_codec_rle_dec_done(&dec)) {
        return WISE_IMG_CODEC_ERR_DATA;
    }

    return WISE_SUCCESS;
}
