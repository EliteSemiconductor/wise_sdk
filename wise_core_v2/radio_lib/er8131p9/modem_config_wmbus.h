#ifndef __MODEM_CONFIG_WMBUS_H
#define __MODEM_CONFIG_WMBUS_H

/* WMBUS mode modem configuration (see modem_config_wmbus.c). */
#include "esmt_chip_specific.h" // CHIP_RADIO_HAS_W_MBUS
#include "modem_config.h"

#if CHIP_RADIO_HAS_W_MBUS
typedef struct {
    uint8_t wmbus_mode;
    uint32_t data_rate;
    MODIDX_CSR_CFG *modidx_cfgs;
    size_t mod_count;
} MODEM_CFG_GRP_WMBUS;

extern MODEM_CFG_GRP_WMBUS modem_config_group_wmbus[6];
#endif

#endif /* __MODEM_CONFIG_WMBUS_H */
