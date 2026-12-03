/*
 * ED bulk buffer: one static RAM buffer for any large data the ED receives
 * and has to hold before it can act on it (today: an image collected chunk by
 * chunk before it is written to flash, see esl_ed_image_store). Only one user
 * at a time: acquire() hands the buffer to an owner, release() gives it back.
 *
 * The size is fixed at build time; the app config (apteryx_app_config.h) may
 * override ESL_ED_BULK_BUF_SIZE. A transfer larger than the buffer is refused
 * by whoever wanted to stage it.
 */

#ifndef __ESL_ED_BULK_BUFFER_H
#define __ESL_ED_BULK_BUFFER_H

#include <stdint.h>

#ifndef ESL_ED_BULK_BUF_SIZE
#define ESL_ED_BULK_BUF_SIZE        16384   /* holds a 152x296 BWRY frame (11,248 bytes) with room to spare */
#endif

/* The buffer for `len` bytes, owned by `owner` (a short name for the log) until
 * release(). NULL when len exceeds the buffer or another owner holds it. */
uint8_t* esl_ed_bulk_buf_acquire(const char* owner, uint32_t len);
void esl_ed_bulk_buf_release(const uint8_t* buf);

uint32_t esl_ed_bulk_buf_size(void);
const char* esl_ed_bulk_buf_owner(void);    /* NULL when free */

#endif
