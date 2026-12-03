/*
 * ED bulk buffer, see esl_ed_bulk_buffer.h.
 */

#include <stddef.h>

#include "apteryx.h"
#include "esl_ed_bulk_buffer.h"

static uint8_t bulkBuf[ESL_ED_BULK_BUF_SIZE];
static const char* bulkOwner = NULL;

uint8_t* esl_ed_bulk_buf_acquire(const char* owner, uint32_t len)
{
    if(len > sizeof(bulkBuf))
    {
        APTX_INFO("BULK: %lu bytes for %s exceed the %lu-byte buffer\n", (unsigned long)len,
                  owner ? owner : "?", (unsigned long)sizeof(bulkBuf));
        return NULL;
    }
    if(bulkOwner)
    {
        APTX_INFO("BULK: busy with %s, %s refused\n", bulkOwner, owner ? owner : "?");
        return NULL;
    }

    bulkOwner = owner ? owner : "?";
    return bulkBuf;
}

void esl_ed_bulk_buf_release(const uint8_t* buf)
{
    if(buf == bulkBuf)
        bulkOwner = NULL;
}

uint32_t esl_ed_bulk_buf_size(void)
{
    return sizeof(bulkBuf);
}

const char* esl_ed_bulk_buf_owner(void)
{
    return bulkOwner;
}
