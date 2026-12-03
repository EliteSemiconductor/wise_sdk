#ifndef __PLATFORM_PORT_WISE_H
#define __PLATFORM_PORT_WISE_H

/*
 * Apteryx platform port header for the WISE SDK (ER8130 / subg_soc_9006).
 * Selected by default from platform_intf_os.h; another platform supplies its
 * own header through APTERYX_PLATFORM_PORT_HEADER.
 *
 * Provides the macro-level services platform_intf_os.h requires:
 * critical sections, console output, buffer dump and byte-order helpers
 * (PUT_BE_16/24/32, LOAD_BE_16/24/32, LOAD_LE_32 come from util.h).
 */

/* Only the core header and util.h on purpose: the protocol must not see
 * wise.h (wise_system) here, so any stray wise_* use fails on ER8130 too. */
#include "wise_core.h"
#include "util.h"

#define PLATFORM_DECLARE_CRITICAL       CORE_DECLARE_IRQ_STATE
#define PLATFORM_ENTER_CRITICAL         CORE_ENTER_CRITICAL
#define PLATFORM_EXIT_CRITICAL          CORE_EXIT_CRITICAL
#define PLATFORM_IS_IN_ISR              CORE_IS_IN_ISR

#define PLATFORM_PRINTF                 debug_print
#define PLATFORM_DUMP_BUFFER            dump_buffer

#endif
