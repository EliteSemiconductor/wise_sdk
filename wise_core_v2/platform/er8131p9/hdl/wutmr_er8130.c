/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

#include "hdl/wutmr_er8130.h"

#define WUTMR_RESET_HOLD_MS (10u)
#define WUTMR_XTAL_FREQ_HZ (40000000u)
#define WUTMR_LOOP_CYCLES (4u)
#define WUTMR_DELAY_LOOP_CNT ((WUTMR_RESET_HOLD_MS * (WUTMR_XTAL_FREQ_HZ / 1000u)) / WUTMR_LOOP_CYCLES)

/* Reset the counter once it has used 98.9 % of its 32-bit range, before it can overflow. The time this takes
 * depends on the LFOSC rate set at run time: 36 h at 32768 Hz, 72 h at 16384 Hz (default board), 144 h at
 * 8192 Hz, leaving 24.5 / 49 / 98 minutes before the overflow. */
#define WUTMR_RESET_THRESHOLD_CNT (0xFD200000u)

/* Counts the HW counter had reached at each overflow reset: wutmr_get_cnt_er8130() adds them back, so callers
 * see one counter that keeps running (and wraps at 32 bits) instead of one that jumps back to 0. The time the
 * counter is held in reset (about 10 ms per reset) is not counted. */
static volatile uint32_t wutmrCntBase;

static inline void _wutmr_reset_delay(void)
{
    volatile uint32_t i;
    for (i = 0; i < WUTMR_DELAY_LOOP_CNT; i++) {
        __asm volatile("nop");
    }
}

static inline uint8_t _wutmr_need_reset_for_overflow(uint32_t cur0, uint32_t add_cnt)
{
    if (cur0 >= WUTMR_RESET_THRESHOLD_CNT) {
        return 1u;
    }
    if ((0xFFFFFFFFu - cur0) <= add_cnt) {
        return 1u;
    }
    return 0u;
}

static inline uint8_t _wutmr_is_wakup_event(void)
{
    return (uint8_t)(WUTMR->STS & WUTMR_WUTMR_EVT_WAKEUP_MASK);
}

static inline uint8_t _wutmr_is_wakup_response(void)
{
    return (uint8_t)(WUTMR->STS & WUTMR_WUTMR_RSP_WAKEUP_MASK);
}

static inline uint8_t _wutmr_get_sync(void)
{
    return (uint8_t)(WUTMR->CUR2 & WUTMR_WUTMR_SYNC_MASK);
}

void wutmr_reset_er8130(void)
{
    WUTMR->CTL_REG |= WUTMR_WUTMR_CTL_RST_MASK;
    _wutmr_reset_delay(); // at least 10ms
    WUTMR->CTL_REG &= ~WUTMR_WUTMR_CTL_RST_MASK;
}

static uint32_t _wutmr_get_hw_cnt(void)
{
    uint8_t status;

    status = _wutmr_get_sync();
    while (status == _wutmr_get_sync())
        ;

    return WUTMR->CUR0;
}

void wutmr_set_cnt_er8130(uint32_t wu_cnt)
{
    uint8_t status;
    uint32_t cur0;

    cur0 = _wutmr_get_hw_cnt();
    if (_wutmr_need_reset_for_overflow(cur0, wu_cnt)) {
        wutmrCntBase += cur0;
        wutmr_reset_er8130();
    }

    WUTMR->CTL_REG = 0;
    while (_wutmr_is_wakup_event() || _wutmr_is_wakup_response())
        ;
    status = _wutmr_get_sync();
    while (status == _wutmr_get_sync())
        ;
    WUTMR->PER_REG = wu_cnt;
}

uint32_t wutmr_get_cnt_er8130(void)
{
    uint32_t base;
    uint32_t cnt;

    /* wutmr_set_cnt_er8130() may reset the counter from an interrupt in between: read again if the base moved */
    do {
        base = wutmrCntBase;
        cnt  = _wutmr_get_hw_cnt();
    } while (base != wutmrCntBase);

    return base + cnt;
}

void wutmr_set_enable_er8130(uint8_t period_en)
{
    WUTMR->CTL_REG = 0;
    WUTMR->CTL_REG = ((period_en << WUTMR_WUTMR_REP_EN_POS) & WUTMR_WUTMR_REP_EN_MASK) | WUTMR_WUTMR_EN_MASK;
}

void wutmr_set_disable_er8130(void)
{
    WUTMR->CTL_REG = 0;
}

uint32_t wutmr_get_int_status_er8130(void)
{
    return (WUTMR->INT_ST & WUTMR_INT_ST_WUTMR_MASK);
}

void wutmr_clear_int_status_er8130(void)
{
    WUTMR->INT_ST |= WUTMR_INT_ST_WUTMR_MASK;
}

void wutmr_set_int_enable_er8130(void)
{
    WUTMR->INT_EN = WUTMR_INT_EN_WUTMR_MASK;
    NVIC_EnableIRQ((IRQn_Type)WUTMR_IRQn);
}

void wutmr_set_int_disable_er8130(void)
{
    WUTMR->INT_EN = 0;
    NVIC_DisableIRQ((IRQn_Type)WUTMR_IRQn);
}
