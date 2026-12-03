/*
 * ED firmware update (spec 6.11): receives a new firmware binary in segments
 * and writes it to the firmware update stage (platform_intf_storage.h), from
 * where the AppLoader installs it on the next boot.
 *
 * A session (esl_fw_start) holds the bulk buffer until it ends. The chunks of
 * one segment are collected there in order; when the segment is complete and
 * matches its CRC the caller writes it to flash with esl_fw_commit(), with the
 * network stopped (the flash stalls the CPU). After the last segment the
 * whole-firmware CRC is checked and the stage is validated: the session is then
 * "staged" until the reboot. Nothing here talks to the network; the command
 * layer (ESL_Command_ED.c) schedules the commit and sends ESL_EDRPT_FW_STATUS.
 */

#ifndef __ESL_ED_FW_UPDATE_H
#define __ESL_ED_FW_UPDATE_H

#include <stdint.h>

/* What esl_fw_chunk() did with a chunk */
typedef enum
{
    ESL_FW_CHUNK_TAKEN = 0,     /* stored in the buffer, the segment is not complete yet */
    ESL_FW_CHUNK_IGNORED,       /* duplicate or not for the expected segment; nothing to report */
    ESL_FW_CHUNK_SEG_READY,     /* last chunk of the expected segment, CRC ok: call esl_fw_commit() */
    ESL_FW_CHUNK_SEG_DONE,      /* last chunk of a segment stored before (the server missed the report) */
    ESL_FW_CHUNK_ERROR,         /* last chunk, but the segment cannot be taken: *outResult says why */
} ESL_FW_CHUNK_T;

/* ESL_REQ_ED_FW_START: returns ESL_FW_RESULT_*. A start while a session is open
 * (or staged) replaces it. */
uint8_t esl_fw_start(uint32_t fwLen, uint16_t fwCrc, uint32_t productId, uint32_t segSize);
void esl_fw_close(void);                /* end the session, release the buffer; the stage stays invalid */

uint8_t esl_fw_session_open(void);      /* segments still expected */
uint8_t esl_fw_staged(void);            /* every segment stored and the stage valid: waiting for the reboot */
uint8_t esl_fw_commit_ready(void);      /* a complete segment waits for esl_fw_commit() */
uint16_t esl_fw_next_segment(void);
uint16_t esl_fw_segment_count(void);
uint32_t esl_fw_idle_ms(void);          /* since the session last made progress */

ESL_FW_CHUNK_T esl_fw_chunk(uint16_t segIndex, uint16_t segCrc, uint16_t chunkIdx, uint16_t chunkNum,
                            uint32_t offset, const uint8_t* data, uint32_t len, uint8_t* outResult);

/* Write the ready segment (erase, program, read back). Returns ESL_FW_RESULT_*;
 * *outSeg is the segment, *outMs the flash time, *outComplete 1 when that was
 * the last segment and the stage is now valid. Call with the network stopped. */
uint8_t esl_fw_commit(uint16_t* outSeg, uint32_t* outMs, uint8_t* outComplete);

#endif
