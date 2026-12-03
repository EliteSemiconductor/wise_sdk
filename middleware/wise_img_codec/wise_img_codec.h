/*
 * Copyright (C) 2026 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file wise_img_codec.h
 * @brief Image compression middleware APIs (run-length coding).
 *
 * @ingroup WISE_MIDDLEWARE
 *
 * This header belongs to the Middleware layer of the WISE SDK and provides
 * middleware-level interfaces built on top of the Core APIs.
 *
 * The codec works on bytes and knows nothing about pixel formats, so it fits
 * any packed frame buffer (for example the planes handed to wise_epd). EPD
 * images are long runs of the same byte (white background, solid areas), which
 * run-length coding shrinks well; data that does not repeat grows by at most
 * one byte in 128 (::WISE_IMG_CODEC_RLE_MAX_LEN).
 *
 * Stream format (PackBits). The stream is a sequence of packets, each starting
 * with a control byte @c n:
 * | Control byte  | Packet                                              |
 * |---------------|-----------------------------------------------------|
 * | 0x00 ... 0x7F | literal: the next n + 1 bytes (1 ... 128) are copied |
 * | 0x81 ... 0xFF | run: the next byte is repeated 257 - n times (2 ... 128) |
 * | 0x80          | no-op: skipped by the decoder, never written by the encoder |
 *
 * Whole buffers:
 * @code
 * #include "wise_img_codec.h"
 *
 * uint8_t packed[WISE_IMG_CODEC_RLE_MAX_LEN(sizeof(frame))];
 * uint32_t packedLen, frameLen;
 *
 * wise_img_codec_rle_encode(frame, sizeof(frame), packed, sizeof(packed), &packedLen);
 * wise_img_codec_rle_decode(packed, packedLen, frame, sizeof(frame), &frameLen);
 * @endcode
 *
 * Chunks (a stream that arrives in pieces, or output written block by block):
 * @code
 * WISE_IMG_CODEC_RLE_DEC_T dec;
 * uint32_t used, made;
 *
 * wise_img_codec_rle_dec_init(&dec);
 * // for every received chunk: decode it into a block buffer, flush full blocks;
 * // the loop ends once the chunk is used up and a run it started is written out
 * do {
 *     wise_img_codec_rle_dec_feed(&dec, chunk, chunkLen, block + fill, sizeof(block) - fill, &used, &made);
 *     chunk += used;
 *     chunkLen -= used;
 *     fill += made;
 *     if (fill == sizeof(block)) {
 *         write_block(block);
 *         fill = 0;
 *     }
 * } while (chunkLen || made);
 * // after the last chunk: write the partial block; wise_img_codec_rle_dec_done(&dec) must be true
 * @endcode
 */

#ifndef __WISE_IMG_CODEC_H
#define __WISE_IMG_CODEC_H

#include <stdint.h>

#include "wise_core.h"

/**
 * @name Image codec status codes
 * Returned by the codec APIs in addition to ::WISE_SUCCESS.
 * @{
 */
#define WISE_IMG_CODEC_ERR_PARAM (-2)    /**< Invalid argument (NULL pointer). */
#define WISE_IMG_CODEC_ERR_NO_SPACE (-3) /**< The output buffer is too small. */
#define WISE_IMG_CODEC_ERR_DATA (-4)     /**< The compressed stream ends inside a packet. */
/** @} */

/**
 * @brief Largest encoded size of @p len input bytes: the input plus one
 *        control byte per 128 bytes.
 */
#define WISE_IMG_CODEC_RLE_MAX_LEN(len) ((uint32_t)(len) + (((uint32_t)(len) + 127u) / 128u))

/**
 * @brief State of a chunked run-length decode.
 *
 * Set up with ::wise_img_codec_rle_dec_init; the members are private to the codec.
 */
typedef struct {
    uint8_t state; /**< Next expected input: control byte, run value, literal or run bytes. */
    uint8_t value; /**< Byte being repeated by the current run packet. */
    uint8_t count; /**< Bytes still to output in the current packet. */
} WISE_IMG_CODEC_RLE_DEC_T;

/**
 * @brief Compress a buffer with run-length coding.
 *
 * Runs of three or more equal bytes (two at the start of a packet) become run
 * packets, everything else literal packets.
 *
 * @param[in]  src     Input data.
 * @param[in]  srcLen  Input length in bytes; 0 gives an empty stream.
 * @param[out] dst     Output buffer for the compressed stream.
 * @param[in]  dstSize Size of @p dst; ::WISE_IMG_CODEC_RLE_MAX_LEN(@p srcLen) always fits.
 * @param[out] dstLen  Length of the compressed stream.
 *
 * @retval WISE_SUCCESS                 @p dstLen holds the compressed length.
 * @retval WISE_IMG_CODEC_ERR_PARAM     @p dst or @p dstLen is NULL, or @p src is NULL with @p srcLen > 0.
 * @retval WISE_IMG_CODEC_ERR_NO_SPACE  @p dst is too small; its content is undefined.
 */
WISE_STATUS wise_img_codec_rle_encode(const uint8_t *src, uint32_t srcLen, uint8_t *dst, uint32_t dstSize, uint32_t *dstLen);

/**
 * @brief Decompress a complete run-length stream.
 *
 * @param[in]  src     Compressed stream.
 * @param[in]  srcLen  Stream length in bytes.
 * @param[out] dst     Output buffer.
 * @param[in]  dstSize Size of @p dst.
 * @param[out] dstLen  Number of bytes decoded.
 *
 * @retval WISE_SUCCESS                 The whole stream was decoded.
 * @retval WISE_IMG_CODEC_ERR_PARAM     @p dstLen is NULL, @p src is NULL with @p srcLen > 0, or @p dst is NULL with @p dstSize > 0.
 * @retval WISE_IMG_CODEC_ERR_NO_SPACE  The decoded data does not fit in @p dst; @p dstLen = @p dstSize.
 * @retval WISE_IMG_CODEC_ERR_DATA      The stream ends inside a packet; @p dstLen bytes were decoded.
 */
WISE_STATUS wise_img_codec_rle_decode(const uint8_t *src, uint32_t srcLen, uint8_t *dst, uint32_t dstSize, uint32_t *dstLen);

/**
 * @brief Start a chunked decode.
 *
 * @param[out] dec Decoder state.
 *
 * @retval WISE_SUCCESS              Ready for ::wise_img_codec_rle_dec_feed.
 * @retval WISE_IMG_CODEC_ERR_PARAM  @p dec is NULL.
 */
WISE_STATUS wise_img_codec_rle_dec_init(WISE_IMG_CODEC_RLE_DEC_T *dec);

/**
 * @brief Decode the next piece of a stream.
 *
 * Decodes until the input is used up or the output is full, whichever comes
 * first; packets may be split anywhere across calls on either side. A run
 * packet is one or two input bytes but up to 128 output bytes, so the input can
 * be used up while a run is still being written: call again with fresh output
 * space until the input is used up and a call writes nothing more.
 *
 * @param[in,out] dec     Decoder state from ::wise_img_codec_rle_dec_init.
 * @param[in]     src     Next piece of the compressed stream.
 * @param[in]     srcLen  Length of @p src; 0 only drains a pending run.
 * @param[out]    dst     Output space.
 * @param[in]     dstSize Size of @p dst; 0 only consumes control bytes.
 * @param[out]    srcUsed Input bytes consumed.
 * @param[out]    dstLen  Bytes written to @p dst.
 *
 * @retval WISE_SUCCESS              @p srcUsed and @p dstLen are valid.
 * @retval WISE_IMG_CODEC_ERR_PARAM  A required pointer is NULL.
 */
WISE_STATUS wise_img_codec_rle_dec_feed(WISE_IMG_CODEC_RLE_DEC_T *dec, const uint8_t *src, uint32_t srcLen, uint8_t *dst, uint32_t dstSize,
                                        uint32_t *srcUsed, uint32_t *dstLen);

/**
 * @brief Tell whether the stream decoded so far ends on a packet boundary.
 *
 * @param[in] dec Decoder state.
 *
 * @return 1 when no packet is open (the stream is complete if no more input
 *         follows), 0 when a packet still waits for input or output space, or
 *         when @p dec is NULL.
 */
uint8_t wise_img_codec_rle_dec_done(const WISE_IMG_CODEC_RLE_DEC_T *dec);

#endif
