#ifndef __MODEM_CONFIG_H
#define __MODEM_CONFIG_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint8_t mod_idx;
    const uint32_t (*config)[2];
    uint32_t config_size;
    const uint32_t (*lpf)[2];
} MODIDX_CSR_CFG;

typedef struct {
    uint32_t data_rate;
    MODIDX_CSR_CFG *modidx_cfgs;
    size_t mod_count;
} MODEM_CFG_GRP;

extern MODEM_CFG_GRP modem_config_group_normal[7];
extern const uint32_t bbp_basic_setting[8][2];
extern const uint32_t bbp_gain_table[35][2];
// RX LPF tables shared with other modem configs (e.g. modem_config_wmbus.c)
extern const uint32_t rxlpf_h1_OSR8_S1010[][2];

#endif /* __MODEM_CONFIG_H */
