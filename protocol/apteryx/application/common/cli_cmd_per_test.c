/*
 * PER (packet error rate) test for the Apteryx CLI, ported from
 * app/rf_packet_format (shell_cmd_rf_fmt.c, "rf per") onto platform_intf so
 * the same code runs on every Apteryx port (ER8130 ED, EFR32 AP/ED).
 *
 *   per tx [count] [interval_ms] [len]   send <count> test frames of <len> payload
 *                                        bytes (default 24), one every <interval_ms>
 *   per rx [count] [idle_ms] [len]       count received test frames of <len> bytes,
 *                                        report PER, average RSSI and how many
 *                                        frames the radio rejected meanwhile; ends
 *                                        on <count>, <idle_ms> without a frame after
 *                                        the first one (default 10 s, 0 = never),
 *                                        or "per stop"
 *   per stop                             abort a running test
 *
 * The CLI stays usable while a test runs (e.g. r32/w32 to poke the radio while
 * receiving); the progress markers interleave with the console echo.
 *
 * <len> on both sides must match; the receiver ignores frames of any other
 * length. Sweeping <len> (24 ... 254) gives PER against frame length.
 *
 * Meant for the CLI config mode (protocol not started): the receiver takes
 * over the RF rx callback and hands it back to the MAC when it finishes.
 * Both roles run as a platform task so the main loop keeps turning; nothing
 * is printed from the rx callback (it may run in ISR context).
 *
 * Test frame payload (<len> bytes): [0..3] 32-bit frame sequence, big-endian,
 * counting up from 0; [4..] PRBS9 (x^9 + x^5 + 1, seed all ones, LSB first per
 * byte, restarted for every frame: FF C1 FB E8 4C 90 72 8B ...), the same
 * sequence as the Bluetooth test packet payload. The receiver checks the whole
 * payload byte by byte, so a frame that passed the radio CRC with a wrong byte
 * counts as a payload error, and uses the sequence to count gaps. The 2-byte
 * PHR is added and stripped by platform_rf, so this file never sees it.
 * (This format is not compatible with rf_packet_format's "rf per".)
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "cli.h"
#include "apteryx.h"

#define PER_TEST_DATA_LEN           24                      /* default payload length */
#define PER_SEQ_LEN                 4                       /* 32-bit frame sequence at the start of the payload */
#define PER_TEST_MIN_LEN            PER_SEQ_LEN
#define PER_TEST_MAX_LEN            PLATFORM_RF_MAX_PAYLOAD_LEN
#define PER_DEFAULT_RX_IDLE_MS      10000
#define PER_DEFAULT_COUNT           10
#define PER_DEFAULT_INTERVAL_MS     5

typedef enum
{
    E_PER_IDLE = 0,
    E_PER_TX,
    E_PER_RX,
} E_PER_ROLE_T;

typedef struct
{
    E_PER_ROLE_T role;
    int8_t taskId;
    uint8_t channel;
    uint32_t testCount;
    uint32_t frameLen;          /* payload bytes per test frame (both roles) */
    uint32_t intervalTu;        /* tx: gap between frames */
    uint32_t idleTimeoutTu;     /* rx: give up after this long without a frame, 0 = never */
    uint32_t startTu;
    uint32_t rxErrStart;        /* rx: platform_rf_get_rx_err_count() when the run began */

    /* tx */
    uint32_t sentCount;
    uint32_t lastTxTu;

    /* rx, written from the rx callback */
    volatile uint32_t rxGood;
    volatile uint32_t rxGap;         /* frames whose sequence skipped ahead */
    volatile uint32_t rxBad;         /* magic ok, payload pattern wrong */
    volatile int32_t rssiSum;
    volatile uint32_t lastRxTu;
    volatile uint32_t expectSeq;
    volatile uint32_t pendingGood;   /* markers not yet printed by the task */
    volatile uint32_t pendingGap;
} ST_PER_TEST_T;

static ST_PER_TEST_T perTest = { .role = E_PER_IDLE, .taskId = PLATFORM_INVALID_INDEX };
static uint8_t perFrame[PER_TEST_MAX_LEN];
static uint8_t perPrbs[PER_TEST_MAX_LEN];       /* PRBS9 bytes for payload [PER_SEQ_LEN..], filled by perStart() */

/* PRBS9 generator: x^9 + x^5 + 1, 9-bit LFSR seeded with all ones, one output
 * bit per shift, packed LSB first into bytes (FF C1 FB E8 4C 90 72 8B ...). */
static void perFillPrbs9(uint8_t* buf, uint32_t len)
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

        buf[i] = v;
    }
}

static void perRxRecv(uint32_t timeStamp, uint16_t channel, int8_t rssi, uint32_t freq, uint8_t* pFrame, uint8_t frameLen)
{
    uint32_t seq;
    uint32_t i;

    (void)channel; (void)freq;

    if(frameLen != perTest.frameLen)
        return;                                 /* not a PER test frame of this run */

    /* Any PER frame, even with a corrupt payload, proves the sender is alive:
     * restart the idle timer here. timeStamp is the platform's rx time (tu). */
    perTest.lastRxTu = timeStamp;

    seq = ((uint32_t)pFrame[0] << 24) | ((uint32_t)pFrame[1] << 16) | ((uint32_t)pFrame[2] << 8) | pFrame[3];

    for(i = PER_SEQ_LEN; i < perTest.frameLen; i++)
    {
        if(pFrame[i] != perPrbs[i - PER_SEQ_LEN])
        {
            perTest.rxBad++;
            return;
        }
    }

    perTest.rxGood++;
    perTest.pendingGood++;
    perTest.rssiSum += rssi;

    if((perTest.rxGood > 1) && (seq != perTest.expectSeq))
        perTest.pendingGap++, perTest.rxGap++;

    perTest.expectSeq = seq + 1;
}

static void perStop(void)
{
    if(perTest.role == E_PER_RX)
    {
        platform_rf_stop_rx();
        platform_rf_set_rx_callback(aptx_mac_frame_receive);     /* hand the radio back to the MAC */
    }

    perTest.role = E_PER_IDLE;
    if(perTest.taskId != PLATFORM_INVALID_INDEX)
        platform_task_set_idle(perTest.taskId);
}

static void perReportRx(void)
{
    uint32_t good = perTest.rxGood;
    uint32_t count = perTest.testCount;
    uint32_t lost = (good < count) ? (count - good) : 0;
    uint32_t per = count ? (lost * 10000) / count : 0;       /* in 0.01 % */
    uint32_t rxErr = platform_rf_get_rx_err_count() - perTest.rxErrStart;

    PLATFORM_PRINTF("\nPER test result (len=%lu):\n", (unsigned long)perTest.frameLen);
    PLATFORM_PRINTF("    %lu/%lu frames received, %lu sequence gaps, %lu payload errors\n",
                    (unsigned long)good, (unsigned long)count, (unsigned long)perTest.rxGap, (unsigned long)perTest.rxBad);
    PLATFORM_PRINTF("    %lu frames rejected by the radio (CRC/length) during the run\n", (unsigned long)rxErr);
    if(good)
        PLATFORM_PRINTF("    Average rssi: %d dBm\n", (int)(perTest.rssiSum / (int32_t)good));
    PLATFORM_PRINTF("    PER: %lu.%02lu%%\n", (unsigned long)(per / 100), (unsigned long)(per % 100));
}

static void perTxOne(void)
{
    uint32_t seq = perTest.sentCount;

    perFrame[0] = (uint8_t)(seq >> 24);
    perFrame[1] = (uint8_t)(seq >> 16);
    perFrame[2] = (uint8_t)(seq >> 8);
    perFrame[3] = (uint8_t)seq;
    memcpy(&perFrame[PER_SEQ_LEN], perPrbs, perTest.frameLen - PER_SEQ_LEN);

    if(APTX_NO_ERR == platform_rf_tx_frame(perTest.channel, perFrame, (uint8_t)perTest.frameLen, NULL))
        PLATFORM_PRINTF(">");
    else
        PLATFORM_PRINTF("!");

    perTest.sentCount++;
    perTest.lastTxTu = platform_get_tu();
}

static void perTask(void* pData)
{
    uint32_t now = platform_get_tu();

    (void)pData;

    switch(perTest.role)
    {
        case E_PER_TX:
            if(perTest.sentCount >= perTest.testCount)
            {
                PLATFORM_PRINTF("\nfinished: %lu frames sent\n", (unsigned long)perTest.sentCount);
                perStop();
            }
            else if((perTest.sentCount == 0) || (platform_time_diff(perTest.lastTxTu, now) >= perTest.intervalTu))
            {
                perTxOne();
            }
        break;

        case E_PER_RX:
            while(perTest.pendingGood)
            {
                PLATFORM_PRINTF(perTest.pendingGap ? "X" : "<");
                if(perTest.pendingGap)
                    perTest.pendingGap--;
                perTest.pendingGood--;
            }

            if(perTest.rxGood >= perTest.testCount)
            {
                perReportRx();
                perStop();
            }
            else
            {
                /* Idle timeout from the CLI (0 = wait for <count> or "per stop"),
                 * armed by the first received frame and restarted by every frame since.
                 * lastRxTu is written from the rx callback (ISR) and may be newer
                 * than a clock value sampled earlier in this pass; an unsigned
                 * difference would then wrap and look like a huge gap, so re-read
                 * the clock and compare signed. */
                int32_t idleTu = (int32_t)(platform_get_tu() - perTest.lastRxTu);

                if((perTest.idleTimeoutTu != 0) && ((perTest.rxGood + perTest.rxBad) > 0) &&
                   (idleTu >= (int32_t)perTest.idleTimeoutTu))
                {
                    PLATFORM_PRINTF("\nrx time out (%lu ms without a frame)\n", (unsigned long)PLATFORM_TU_TO_MS(perTest.idleTimeoutTu));
                    perReportRx();
                    perStop();
                }
            }
        break;

        default:
            platform_task_set_idle(perTest.taskId);
        break;
    }
}

static int perStart(E_PER_ROLE_T role, uint32_t testCount, uint32_t intervalMs, uint32_t idleTimeoutMs, uint32_t frameLen)
{
    if(perTest.role != E_PER_IDLE)
    {
        PLATFORM_PRINTF("PER test already running, use \"per stop\"\n");
        return APTX_ERR;
    }

    if(perTest.taskId == PLATFORM_INVALID_INDEX)
    {
        perTest.taskId = platform_task_create(perTask, NULL, "perTest", E_PLATFORM_TASK_PRI_NORMAL);
        if(perTest.taskId == PLATFORM_INVALID_INDEX)
        {
            PLATFORM_PRINTF("no task slot\n");
            return APTX_ERR;
        }
    }

    perTest.channel = system_config_get_channel();
    perTest.testCount = testCount;
    perTest.frameLen = frameLen;
    perFillPrbs9(perPrbs, frameLen - PER_SEQ_LEN);
    perTest.intervalTu = PLATFORM_MS_TO_TU(intervalMs);
    perTest.idleTimeoutTu = PLATFORM_MS_TO_TU(idleTimeoutMs);
    perTest.startTu = platform_get_tu();
    perTest.rxErrStart = platform_rf_get_rx_err_count();
    perTest.sentCount = 0;
    perTest.lastTxTu = 0;
    perTest.rxGood = 0;
    perTest.rxGap = 0;
    perTest.rxBad = 0;
    perTest.rssiSum = 0;
    perTest.lastRxTu = 0;
    perTest.expectSeq = 0;
    perTest.pendingGood = 0;
    perTest.pendingGap = 0;
    perTest.role = role;

    if(role == E_PER_RX)
    {
        platform_rf_set_rx_callback(perRxRecv);
        platform_rf_start_rx(perTest.channel);
        if(idleTimeoutMs)
            PLATFORM_PRINTF("Start PER test receiver ch=%u count=%lu len=%lu idle_timeout=%lu ms (\"per stop\" to terminate)\n",
                            perTest.channel, (unsigned long)testCount, (unsigned long)frameLen, (unsigned long)idleTimeoutMs);
        else
            PLATFORM_PRINTF("Start PER test receiver ch=%u count=%lu len=%lu, no idle timeout (\"per stop\" to terminate)\n",
                            perTest.channel, (unsigned long)testCount, (unsigned long)frameLen);
    }
    else
    {
        PLATFORM_PRINTF("Start PER test sender ch=%u count=%lu len=%lu interval=%lu ms\n",
                        perTest.channel, (unsigned long)testCount, (unsigned long)frameLen, (unsigned long)intervalMs);
    }

    platform_task_set_active(perTest.taskId);
    return APTX_NO_ERR;
}

void command_perTest(struct command_format* format)
{
    uint32_t testCount = PER_DEFAULT_COUNT;
    uint32_t intervalMs = PER_DEFAULT_INTERVAL_MS;
    uint32_t idleTimeoutMs = PER_DEFAULT_RX_IDLE_MS;
    uint32_t frameLen = PER_TEST_DATA_LEN;

    if(format->paramNum < 1)
        goto help;

    if(0 == strcmp((char*)format->params[0], "stop"))
    {
        if(perTest.role == E_PER_IDLE)
            PLATFORM_PRINTF("no PER test running\n");
        else
        {
            if(perTest.role == E_PER_RX)
                perReportRx();
            perStop();
            PLATFORM_PRINTF("PER test stopped\n");
        }
        return;
    }

    if(format->paramNum >= 2)
    {
        testCount = strtoul((char*)format->params[1], NULL, 10);
        if(testCount == 0)
            testCount = PER_DEFAULT_COUNT;
    }
    if(format->paramNum >= 3)
    {
        /* third parameter: tx -> interval between frames (0 keeps the default),
         * rx -> idle timeout in ms (0 = no timeout) */
        uint32_t v = strtoul((char*)format->params[2], NULL, 10);

        if(v != 0)
            intervalMs = v;
        idleTimeoutMs = v;
    }
    if(format->paramNum >= 4)
    {
        frameLen = strtoul((char*)format->params[3], NULL, 10);
        if((frameLen < PER_TEST_MIN_LEN) || (frameLen > PER_TEST_MAX_LEN))
        {
            PLATFORM_PRINTF("len must be %u..%u\n", PER_TEST_MIN_LEN, PER_TEST_MAX_LEN);
            return;
        }
    }

    if(0 == strcmp((char*)format->params[0], "tx"))
        perStart(E_PER_TX, testCount, intervalMs, idleTimeoutMs, frameLen);
    else if(0 == strcmp((char*)format->params[0], "rx"))
        perStart(E_PER_RX, testCount, intervalMs, idleTimeoutMs, frameLen);
    else
        goto help;

    return;

help:
    PLATFORM_PRINTF("Usage:\n");
    PLATFORM_PRINTF("   per tx [count] [interval_ms] [len]\n");
    PLATFORM_PRINTF("   per rx [count] [idle_timeout_ms] [len]   (timeout default %u ms, 0 = none)\n", PER_DEFAULT_RX_IDLE_MS);
    PLATFORM_PRINTF("   per stop\n");
    PLATFORM_PRINTF("   len: payload bytes per frame, %u..%u, default %u; same value on both sides\n",
                    PER_TEST_MIN_LEN, PER_TEST_MAX_LEN, PER_TEST_DATA_LEN);
    PLATFORM_PRINTF("   payload: [0..3] frame sequence (big-endian), [4..] PRBS9, checked byte by byte\n");
}
