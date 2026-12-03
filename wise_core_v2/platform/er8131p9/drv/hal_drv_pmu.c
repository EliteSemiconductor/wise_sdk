/*
 * Copyright (C) 2025 Elite Semiconductor Microelectronics Technology Inc
 * All rights reserved.
 *
 */

#include "drv/hal_drv_pmu.h"
#include "hdl/pmu_er8130.h"
#include "hal_intf_pmu.h"

static void pmu_isr_body(void);

typedef void (*pmu_dispatch_fn_t)(void);

static pmu_dispatch_fn_t volatile s_pmu_dispatch = pmu_isr_body;
static PMU_EVT_CALLBACK_T pmuCallback = NULL;
static void* callbackContext = NULL;

static void pmu_isr_body(void)
{
    uint32_t int_mask = hal_drv_pmu_get_int_status();

    if (int_mask)
    {
        hal_drv_pmu_clear_int_status(int_mask);

        if (pmuCallback)
        {
            pmuCallback(callbackContext);
        }
    }
}

static void hal_drv_pmu_init_dispatch(void)
{
    s_pmu_dispatch = pmu_isr_body;
}

HAL_STATUS hal_drv_pmu_set_pwr_mode(uint8_t mode)
{
    return pmu_set_pwr_mode_er8130(mode);
}

void hal_drv_pmu_set_sw_reset(void)
{
    pmu_set_sw_reset_er8130();
}

void hal_drv_pmu_module_clk_enable(uint32_t module_idx)
{
    pmu_module_clk_enable_er8130(module_idx);
}

void hal_drv_pmu_module_clk_disable(uint32_t module_idx)
{
    pmu_module_clk_disable_er8130(module_idx);
}

bool hal_drv_pmu_module_clk_is_ebabled(uint32_t module_idx)
{
    return pmu_module_clk_is_enabled_er8130(module_idx);
}

void hal_drv_pmu_set_dyn_gate(uint8_t gate_idx)
{
    pmu_set_dyn_gate_er8130(gate_idx);
}

void hal_drv_pmu_set_clk_src_align(uint8_t clk_src)
{
    pmu_set_clk_src_align_er8130(clk_src);
}

void hal_drv_pmu_set_mcu_clk_factor(uint8_t clk_fact)
{
    pmu_set_mcu_clk_factor_er8130(clk_fact);
}

void hal_drv_pmu_set_xip_clk(uint8_t clk_fac)
{
    pmu_set_xip_clk_er8130(clk_fac);
}

void hal_drv_pmu_set_bbp_cic_clk(uint8_t osr, uint8_t dr_idx)
{
    pmu_set_bbp_cic_clk_er8130(osr, dr_idx);
}

void hal_drv_pmu_set_bbp_rate(uint8_t phy_mode, uint32_t data_rate)
{
    pmu_set_bbp_rate_er8130(phy_mode, data_rate);
}

#if CHIP_RADIO_HAS_W_MBUS
void hal_drv_pmu_set_bbp_cic_clk_wmbus(uint8_t dr_idx)
{
    pmu_set_bbp_cic_clk_wmbus(dr_idx);
}

void hal_drv_pmu_set_bbp_rate_wmbus(uint8_t mod_type, uint32_t data_rate)
{
    pmu_set_bbp_rate_wmbus(mod_type, data_rate);
}
#endif

void hal_drv_pmu_set_bbp_rate_directly(uint32_t val)
{
    pmu_set_bbp_rate_directly_er8130(val);
}

void hal_drv_pmu_set_csr_clk_gated(uint8_t on_off)
{
    pmu_set_csr_clk_gated_er8130(on_off);
}

void hal_drv_pmu_set_bod_reset_en(uint8_t enable)
{
    pmu_set_bod_reset_en_er8130(enable);
}

void hal_drv_pmu_set_bod_deglitch(uint8_t enable, uint8_t dg_period)
{
    pmu_set_bod_deglitch_er8130(enable, dg_period);
}

void hal_drv_pmu_set_interrupt(uint32_t source)
{
    pmu_set_interrupt_er8130(source);
}

uint32_t hal_drv_pmu_get_interrupt_status(void)
{
    return pmu_get_interrupt_status_er8130();
}

void hal_drv_pmu_clear_interrupt_status(uint32_t source)
{
    pmu_clear_interrupt_status_er8130(source);
}

/*
 * ER8130: a MAC reset must also reset the DMA, in the same reset. Both ends of the
 * MAC TX DMA handshake keep a state that a TX advances; resetting the MAC alone
 * desyncs them, and a later blocking TX then moves no data or times out
 * ("rf txhang"). The DMA channel reset does not clear that state.
 * hal_intf_pmu_module_sw_reset() keeps the DMA channels' settings across the reset.
 */
#define PMU_MAC_RESET_BOUND_MODULES (MAC_MODULE | DMA_MODULE)

void hal_drv_pmu_module_sw_reset(uint32_t module)
{
    if ((module & MAC_MODULE) != 0) {
        module |= PMU_MAC_RESET_BOUND_MODULES;
    }

    pmu_module_sw_reset_er8130(module);
}

void hal_drv_pmu_lfosc_clk_disable()
{
    pmu_lfosc_clk_src_disable_er8130();
}

void hal_drv_pmu_clk_src_sel(uint8_t clk_src)
{
    pmu_clk_src_sel_er8130(clk_src);
}

void hal_drv_pmu_switch_nfc_pwr_src(uint8_t src)
{
    pmu_switch_nfc_pwr_src_er8130(src);
}

void hal_drv_pmu_set_cpu_pd(void)
{
    pmu_set_cpu_pd_er8130();
}

void hal_drv_pmu_reset_module_clock(void)
{
    pmu_reset_module_clock_er8130();
}

void hal_drv_pmu_reset_module_core(uint32_t module_idx)
{
    pmu_reset_module_core_er8130(module_idx);
}

void hal_drv_pmu_set_sram_pd_mode(uint8_t sram_32_64)
{
    pmu_set_sram_pd_mode_er8130(sram_32_64);
}

void hal_drv_pmu_set_wakeup_by_nfc(uint8_t enable)
{
    pmu_set_wakeup_by_nfc_er8130(enable);
}

void hal_drv_pmu_enable_bod_reset(uint8_t enable)
{
    pmu_enable_bod_reset_er8130(enable);
}

uint32_t hal_drv_pmu_get_int_status(void)
{
    return pmu_get_int_status_er8130();
}

void hal_drv_pmu_clear_int_status(uint32_t mask)
{
    pmu_clear_int_status_er8130(mask);
}

uint32_t hal_drv_pmu_get_warm_reset_info(void)
{
    return pmu_get_warm_reset_info_er8130();
}

void hal_drv_pmu_clear_warm_reset_info(void)
{
    pmu_clear_warm_reset_info_er8130();
}

HAL_STATUS hal_drv_pmu_register_callback(PMU_EVT_CALLBACK_T callback, void *context)
{
    hal_drv_pmu_init_dispatch();
    pmuCallback = callback;
    callbackContext = context;
    return HAL_NO_ERR;
}

HAL_STATUS hal_drv_pmu_unregister_callback(void)
{
    pmuCallback = NULL;
    callbackContext = NULL;
    return HAL_NO_ERR;
}

WEAK_ISR void PCRMU_IRQHandler(void)
{
    pmu_dispatch_fn_t fn = s_pmu_dispatch;
    if (fn) {
        fn();
    }
}

