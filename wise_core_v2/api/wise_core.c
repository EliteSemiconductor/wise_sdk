/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

#include "wise_core.h"
#include "wise_sys_api.h"
#include "wise_tick_api.h"
#include "wise_wutmr_api.h"
#include "wise_flash_api.h"
#include "git_version.h"

// SDK major version: increased when major architecture modification
#define WISE_SDK_VERSION_MAJOR                          4

// SDK minor version (2 digits, 0-99): increased for each phase 2 (official) release,
// and WISE_SDK_VERSION_RELEASE is reset to 0 at the same time
#define WISE_SDK_VERSION_MINOR                          14

// SDK internal release number (2 digits, 0-99): increased for each phase 1 release to AE team
#define WISE_SDK_VERSION_RELEASE                        0

#if (WISE_SDK_VERSION_MINOR > 99) || (WISE_SDK_VERSION_RELEASE > 99)
#error "WISE_SDK_VERSION_MINOR and WISE_SDK_VERSION_RELEASE must be within 0-99"
#endif

// SDK short SHA of git revision
#define WISE_SDK_VERSION_BUILD                          GIT_COMMIT_HASH

void debugHardfault(uint32_t *sp);
void _core_xip_mode_config();

extern void _flash_probe();
extern int32_t _flash_get_xip_cfg(uint8_t* mode, uint8_t* clk);
extern void _wise_sys_init(void);

void wise_core_get_version(WISE_SDK_VERSION_T *sdkVerInfo)
{
    if (sdkVerInfo) {
        sdkVerInfo->verMajor = WISE_SDK_VERSION_MAJOR;
        sdkVerInfo->verMinor = WISE_SDK_VERSION_MINOR;
        sdkVerInfo->verRelease = WISE_SDK_VERSION_RELEASE;
        sdkVerInfo->reserved = 0;
        sdkVerInfo->signature = WISE_SDK_VERSION_BUILD;
    }
}

void wise_core_disable_irq(void)
{
    __disable_irq();
}

void wise_core_enable_irq(void)
{
    __enable_irq();
}

core_irq_state_t wise_core_enter_critical(void)
{
    core_irq_state_t irqState = __get_PRIMASK();
    __disable_irq();
    return irqState;
}

void wise_core_exit_critical(core_irq_state_t irqState)
{
    if (irqState == 0U) {
        __enable_irq();
    }
}

WISE_STATUS wise_core_init(void)
{
    WISE_STATUS status = WISE_SUCCESS;

    /* Wrong chip: the register map cannot be trusted, so touch neither PMU nor
       XIP/cache - reprogramming XIP while executing from flash can fault before
       UART exists. The caller records the failure and still brings UART up. */
    if(ESMT_SOC_CHIP_ID != wise_sys_get_chip_id()) {
        return WISE_FAIL;
    }

    _wise_sys_init();
    wise_sys_lock(); // for soc remapping

#ifdef CHIP_XIP_SUPPORT_RUNTIME_CONFIG
    _core_xip_mode_config();
#endif

    /* Kept here, not in wise_init(): callers that use wise_core_init() alone
       (radio_ctrl, boot loaders) must also get the cache. */
    if(WISE_SUCCESS != wise_sys_cache_config(CACHE_SIZE_8K_BYTE)) {
        status = WISE_FAIL;
    }

    return status;
}

/* Words on the stack from the exception frame up: the callers' saved registers
 * and return addresses, to tell a bad call path from overwritten stack
 * contents. The dump stops at the initial stack pointer (word 0 of the vector
 * table, the top of the main stack) so it never reads past the end of RAM. */
#define HARDFAULT_STACK_DUMP_WORDS      64

static void debugHardfaultStack(uint32_t *sp)
{
    uint32_t top = *(volatile uint32_t *)SCB->VTOR;
    uint32_t words = HARDFAULT_STACK_DUMP_WORDS;
    uint32_t i;

    if ((uint32_t)sp >= top) {
        return;                 /* not below the main stack top (a task stack elsewhere, or a bad SP) */
    }
    if ((top - (uint32_t)sp) / 4 < words) {
        words = (top - (uint32_t)sp) / 4;
    }

    debug_print("Stack from SP to 0x%08lx:\n", (uint32_t)(sp + words));
    for (i = 0; i + 4 <= words; i += 4) {
        uint32_t addr = (uint32_t)&sp[i];
        uint32_t w0 = sp[i];
        uint32_t w1 = sp[i + 1];
        uint32_t w2 = sp[i + 2];
        uint32_t w3 = sp[i + 3];

        debug_print("0x%08lx: %08lx %08lx %08lx %08lx\n", addr, w0, w1, w2, w3);
    }
    for (; i < words; i++) {    /* the last words below the stack top, one per line */
        uint32_t addr = (uint32_t)&sp[i];
        uint32_t w = sp[i];

        debug_print("0x%08lx: %08lx\n", addr, w);
    }
    debug_print("\n");
}

__attribute__((used)) void debugHardfault(uint32_t *sp)
{
    uint32_t cfsr  = SCB->CFSR;
    uint32_t hfsr  = SCB->HFSR;
    uint32_t mmfar = SCB->MMFAR;
    uint32_t bfar  = SCB->BFAR;

    uint32_t r0  = sp[0];
    uint32_t r1  = sp[1];
    uint32_t r2  = sp[2];
    uint32_t r3  = sp[3];
    uint32_t r12 = sp[4];
    uint32_t lr  = sp[5];
    uint32_t pc  = sp[6];
    uint32_t psr = sp[7];

    debug_print("HardFault:\n");
    debug_print("SCB->CFSR   0x%08lx\n", cfsr);
    debug_print("SCB->HFSR   0x%08lx\n", hfsr);
    debug_print("SCB->MMFAR  0x%08lx\n", mmfar);
    debug_print("SCB->BFAR   0x%08lx\n", bfar);
    debug_print("\n");

    debug_print("SP          0x%08lx\n", (uint32_t)sp);
    debug_print("R0          0x%08lx\n", r0);
    debug_print("R1          0x%08lx\n", r1);
    debug_print("R2          0x%08lx\n", r2);
    debug_print("R3          0x%08lx\n", r3);
    debug_print("R12         0x%08lx\n", r12);
    debug_print("LR          0x%08lx\n", lr);
    debug_print("PC          0x%08lx\n", pc);
    debug_print("PSR         0x%08lx\n", psr);

    debug_print("\n");
    debugHardfaultStack(sp);

#ifdef _HARDFAULT_FORCE_RESET
    wise_sys_chip_reset();
#endif

    while (1);
}

#if defined(__CC_ARM)
/* ARM Compiler 5 does not accept GNU extended inline assembly, so the fault
 * trampoline is written as an embedded-assembler function. It captures the
 * stacked frame pointer (MSP or PSP, per EXC_RETURN bit 2) and tail-calls the
 * C handler debugHardfault(uint32_t *sp). */
__asm void HardFault_Handler(void)
{
    IMPORT  debugHardfault
    TST     lr, #4
    ITE     EQ
    MRSEQ   r0, MSP
    MRSNE   r0, PSP
    LDR     r1, =debugHardfault
    BX      r1
}
#else
void HardFault_Handler()
{
    __asm volatile("tst lr, #4                                    \n"
                   "ite eq                                        \n"
                   "mrseq r0, msp                                 \n"
                   "mrsne r0, psp                                 \n"
                   "ldr r1, debugHardfault_address                \n"
                   "bx r1                                         \n"
                   "debugHardfault_address: .word debugHardfault  \n");

    while (1);
}
#endif

void _core_xip_mode_config()
{
    WISE_MSBI_INFO_T msbi;
    uint8_t xipMode, xipClk;
#ifdef CHIP_XIP_FORCE_SPI_QUAD_40M   
    const bool force_spi_quad_40m = true;
#else
    const bool force_spi_quad_40m = false;
#endif

    _flash_probe();
    
    if(WISE_SUCCESS == wise_flash_shadow_read_msbi_info(&msbi))
    {
        //bootrom has already configured it according to msbi
        return;
    }
    
    if(WISE_SUCCESS == _flash_get_xip_cfg(&xipMode, &xipClk))
    {
        if (force_spi_quad_40m) {
            xipMode = XIP_SPI_MODE_QUAD;
            xipClk  = XIP_SPI_CLK_40M;
        }

        hal_intf_pmu_set_xip_clk(xipClk);
        hal_intf_xip_set_spi_mode(xipMode);
    }
}

