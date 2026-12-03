/*
 * Raw RF send / receive test for the Apteryx CLI, ported from
 * app/rf_packet_format ("rf tx/ttx/ttxs", "rf rx") onto platform_intf so the
 * same code runs on every Apteryx port (ER8130 ED, EFR32 AP/ED).
 *
 *   send [count] [interval_ms]        send <count> test frames, one every <interval_ms>
 *                                     (runs as a task, CLI stays usable; "send stop" aborts)
 *   send [count] [interval_ms] sleep  same, but blocking and sleeping between frames
 *                                     (the old "rf ttxs": sleep current measurement)
 *   recv on | off                     dump every received frame: time, length, rssi,
 *                                     channel, frame index, hex bytes
 *
 * Meant for the CLI config mode (protocol not started): "recv on" takes over
 * the RF rx callback and "recv off" hands it back to the MAC. Frames are
 * queued from the rx callback (may be ISR context) and printed by a task.
 *
 * Test frame payload, same as rf_packet_format testTxPacket() after its PHR:
 *   [0] 0x00   [1] frame index   [2..RF_TEST_PAYLOAD_LEN) 0xFE
 * The 2-byte PHR (bit-reversed length, length) is added on tx and stripped on
 * rx by platform_rf, so "len" and the dump here are payload only.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "cli.h"
#include "apteryx.h"
#include "platform_intf/platform_intf_console.h"

#define RF_TEST_PAYLOAD_LEN         34                      /* bytes after the PHR, as in testTxPacket() */
#define RF_TEST_FILL                0xFE
#define RF_TEST_RX_LOG_NUM          4
#define RF_TEST_DEFAULT_COUNT       1
#define RF_TEST_DEFAULT_INTERVAL_MS 10

CREATE_FRAME_QUEUE(rf_test_rx, RF_TEST_RX_LOG_NUM);

/* bit-reverse one byte (rf_packet_format: bit_reverse(v, 1)) */
static int8_t rfTestTaskId = PLATFORM_INVALID_INDEX;
static uint8_t rfRecvOn = 0;
static uint8_t rfTxIndex = 0;
static uint8_t rfTxFrame[RF_TEST_PAYLOAD_LEN];

/* periodic (non-blocking) send */
static uint32_t rfTxRemain = 0;
static uint32_t rfTxIntervalTu = 0;
static uint32_t rfTxLastTu = 0;

static void rfTestRxRecv(uint32_t timeStamp, uint16_t channel, int8_t rssi, uint32_t freq, uint8_t* pFrame, uint8_t frameLen)
{
    ST_FRAME_META_T meta = {0};

    meta.timestamp = timeStamp;
    meta.channel = (uint8_t)channel;
    meta.rssi = rssi;
    meta.frequency = freq;
    meta.frameLen = frameLen;

    aptx_frame_queue_push(FRAME_QUEUE_REF(rf_test_rx), pFrame, frameLen, meta);
}

static void rfTestDumpOne(void)
{
    static ST_FRAME_T frame;
    uint32_t ms;

    if(APTX_NO_ERR != aptx_frame_queue_pop(FRAME_QUEUE_REF(rf_test_rx), frame.buffer, &frame.frameMeta))
        return;

    ms = PLATFORM_TU_TO_MS(frame.frameMeta.timestamp);
    PLATFORM_PRINTF("[%lu.%03lu] rx len=%u rssi=%d ch=%u idx=%u\n",
                    (unsigned long)(ms / 1000), (unsigned long)(ms % 1000),
                    frame.frameMeta.frameLen, (int)frame.frameMeta.rssi, frame.frameMeta.channel,
                    (frame.frameMeta.frameLen > 1) ? frame.buffer[1] : 0);
    PLATFORM_DUMP_BUFFER(frame.buffer, frame.frameMeta.frameLen);
}

static int32_t rfTestTxOne(void)
{
    uint8_t channel = system_config_get_channel();
    int32_t result;

    memset(rfTxFrame, RF_TEST_FILL, sizeof(rfTxFrame));
    rfTxFrame[0] = 0x00;
    rfTxFrame[1] = rfTxIndex;

    PLATFORM_PRINTF("tx idx=%u\n", rfTxIndex);
    rfTxIndex++;

    result = platform_rf_tx_frame(channel, rfTxFrame, RF_TEST_PAYLOAD_LEN, NULL);
    if(result != APTX_NO_ERR)
        PLATFORM_PRINTF("tx failed\n");

    return result;
}

static void rfTestTask(void* pData)
{
    (void)pData;

    if(rfRecvOn)
        rfTestDumpOne();

    if(rfTxRemain)
    {
        uint32_t now = platform_get_tu();

        if((rfTxLastTu == 0) || (platform_time_diff(rfTxLastTu, now) >= rfTxIntervalTu))
        {
            rfTestTxOne();
            rfTxLastTu = platform_get_tu();
            rfTxRemain--;
            if(rfTxRemain == 0)
                PLATFORM_PRINTF("send finished\n");
        }
    }

    if(!rfRecvOn && !rfTxRemain)
        platform_task_set_idle(rfTestTaskId);
}

static int32_t rfTestEnsureTask(void)
{
    if(rfTestTaskId == PLATFORM_INVALID_INDEX)
    {
        rfTestTaskId = platform_task_create(rfTestTask, NULL, "rfTest", E_PLATFORM_TASK_PRI_NORMAL);
        if(rfTestTaskId == PLATFORM_INVALID_INDEX)
        {
            PLATFORM_PRINTF("no task slot\n");
            return APTX_ERR;
        }
    }

    platform_task_set_active(rfTestTaskId);
    return APTX_NO_ERR;
}

void command_rfRecv(struct command_format* format)
{
    if(format->paramNum != 1)
        goto help;

    if(0 == strcmp((char*)format->params[0], "on"))
    {
        uint8_t ch = system_config_get_channel();
        uint32_t freq = 0;

        if(rfRecvOn)
        {
            PLATFORM_PRINTF("rx already on\n");
            return;
        }

        if(APTX_NO_ERR != rfTestEnsureTask())
            return;

        aptx_frame_queue_reset(FRAME_QUEUE_REF(rf_test_rx));
        platform_rf_set_rx_callback(rfTestRxRecv);
        platform_rf_start_rx(ch);
        rfRecvOn = 1;

        platform_rf_get_frequence(ch, &freq);
        PLATFORM_PRINTF("rx on channel %u freq=%lu Hz\n", ch, (unsigned long)freq);
    }
    else if(0 == strcmp((char*)format->params[0], "off"))
    {
        if(!rfRecvOn)
        {
            PLATFORM_PRINTF("rx is not on\n");
            return;
        }

        platform_rf_stop_rx();
        platform_rf_set_rx_callback(aptx_mac_frame_receive);     /* hand the radio back to the MAC */
        rfRecvOn = 0;

        while(aptx_frame_queue_query(FRAME_QUEUE_REF(rf_test_rx)))
            rfTestDumpOne();

        PLATFORM_PRINTF("rx off\n");
    }
    else
        goto help;

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   recv [on/off]\n");
}

void command_rfSend(struct command_format* format)
{
    uint32_t count = RF_TEST_DEFAULT_COUNT;
    uint32_t intervalMs = RF_TEST_DEFAULT_INTERVAL_MS;
    uint8_t sleepMode = 0;

    if(format->paramNum >= 1)
    {
        if(0 == strcmp((char*)format->params[0], "stop"))
        {
            if(rfTxRemain)
            {
                rfTxRemain = 0;
                PLATFORM_PRINTF("send stopped\n");
            }
            else
                PLATFORM_PRINTF("no send running\n");
            return;
        }

        count = strtoul((char*)format->params[0], NULL, 10);
        if(count == 0)
            count = RF_TEST_DEFAULT_COUNT;
    }
    if(format->paramNum >= 2)
    {
        intervalMs = strtoul((char*)format->params[1], NULL, 10);
        if(intervalMs == 0)
            intervalMs = RF_TEST_DEFAULT_INTERVAL_MS;
    }
    if(format->paramNum >= 3)
    {
        if(0 == strcmp((char*)format->params[2], "sleep"))
            sleepMode = 1;
        else
            goto help;
    }

    if(rfTxRemain)
    {
        PLATFORM_PRINTF("send already running, use \"send stop\"\n");
        return;
    }

    if(count == 1)
    {
        rfTestTxOne();
    }
    else if(sleepMode)
    {
        /* blocking: frame, sleep, frame, ... (power measurement pattern) */
        PLATFORM_PRINTF("send %lu frames, sleep %lu ms between\n", (unsigned long)count, (unsigned long)intervalMs);
        while(count--)
        {
            rfTestTxOne();
            platform_enter_sleep(intervalMs * 1000);
        }
        PLATFORM_PRINTF("send finished\n");
    }
    else
    {
        if(APTX_NO_ERR != rfTestEnsureTask())
            return;

        PLATFORM_PRINTF("send %lu frames every %lu ms\n", (unsigned long)count, (unsigned long)intervalMs);
        rfTxIntervalTu = PLATFORM_MS_TO_TU(intervalMs);
        rfTxLastTu = 0;
        rfTxRemain = count;
    }

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   send [count] [interval_ms] [sleep]\n");
    PLATFORM_PRINTF("   send stop\n");
}
