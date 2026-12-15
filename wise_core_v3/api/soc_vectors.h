/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

/**
 * @file soc_vectors.h
 * @brief External interrupt vectors of the ER8130 (subg_soc_9006).
 *
 * SOC_IRQ_VECTORS(X, R) lists the EXT_IRQ_COUNT external interrupts in vector
 * order: X(handler) for an interrupt, R for a reserved slot. The start-up code
 * (arm_core/cm3/startup_cm3.c) expands it into the weak default handlers and the
 * vector table, so the table is built with the application and its toolchain,
 * not in the platform library. An application handles an interrupt by defining
 * the handler named here.
 */

#ifndef __SOC_VECTORS_H
#define __SOC_VECTORS_H

/* clang-format off */
#define SOC_IRQ_VECTORS(X, R)                       \
    R                          /* 16+ 0 Reserved */ \
    X(EXTPMU_IRQHandler)       /* 16+ 1 EXTPMU   */ \
    X(PCRMU_IRQHandler)        /* 16+ 2 PCRMU    */ \
    X(NFC_IRQHandler)          /* 16+ 3 NFC      */ \
    X(RTC_IRQHandler)          /* 16+ 4 RTC      */ \
    X(WDT_IRQHandler)          /* 16+ 5 WDT      */ \
    X(GPIO_IRQHandler)         /* 16+ 6 GPIO     */ \
    X(SPI0_IRQHandler)         /* 16+ 7 SPI0     */ \
    X(PWM_IRQHandler)          /* 16+ 8 PWM      */ \
    X(PWM_SLOW_IRQHandler)     /* 16+ 9 PWM_SLOW */ \
    X(GPTMR0_IRQHandler)       /* 16+10 GPTMR0   */ \
    X(GPTMR1_IRQHandler)       /* 16+11 GPTMR1   */ \
    X(UART0_IRQHandler)        /* 16+12 UART0    */ \
    X(UART1_IRQHandler)        /* 16+13 UART1    */ \
    X(GPTMR2_IRQHandler)       /* 16+14 GPTMR2   */ \
    X(GPTMR3_IRQHandler)       /* 16+15 GPTMR3   */ \
    X(GPTMR4_IRQHandler)       /* 16+16 GPTMR4   */ \
    X(GPTMR5_IRQHandler)       /* 16+17 GPTMR5   */ \
    X(I2C0_IRQHandler)         /* 16+18 I2C0     */ \
    X(SPI1_IRQHandler)         /* 16+19 SPI1     */ \
    X(UART2_IRQHandler)        /* 16+20 UART2    */ \
    X(I2C1_IRQHandler)         /* 16+21 I2C1     */ \
    X(WUTMR_IRQHandler)        /* 16+22 WUTMR    */ \
    X(MAC_IRQHandler)          /* 16+23 MAC      */ \
    X(DMA_IRQHandler)          /* 16+24 DMA      */ \
    X(AES_IRQHandler)          /* 16+25 AES      */ \
    X(SHA_IRQHandler)          /* 16+26 SHA      */ \
    X(TRNG_IRQHandler)         /* 16+27 TRNG     */ \
    X(FLCTL_IRQHandler)        /* 16+28 FLCTL    */ \
    R                          /* 16+29 Reserved */ \
    X(EFUSE_IRQHandler)        /* 16+30 EFUSE    */ \
    R                          /* 16+31 Reserved */ \
    X(ASARADC_IRQHandler)      /* 16+32 ASARADC  */
/* clang-format on */

#endif /* __SOC_VECTORS_H */
