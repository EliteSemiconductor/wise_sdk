#ifndef __APTERYX_NETWORK_MASTER_H 
#define __APTERYX_NETWORK_MASTER_H

#include <stdint.h>
#include "apteryx.h"

typedef enum
{
    E_NWK_IDLE_LEVEL_0 = 0,
    E_NWK_IDLE_LEVEL_1,
    E_NWK_IDLE_LEVEL_2,
    E_NWK_IDLE_LEVEL_3,
    E_NWK_IDLE_LEVEL_MAX = E_NWK_IDLE_LEVEL_3,
} E_NWK_IDLE_LEVEL_T;

typedef enum
{
    E_NWK_SLAVE_DEVICE_NONE = 0,
    E_NWK_SLAVE_DEVICE_ACTIVE = 1,
    E_NWK_SLAVE_DEVICE_INACTIVE = 2,
} E_NWK_SLAVE_DEVICE_STATUS_T;

int nwk_master_init(NWK_PACKET_RECV_CALLBACK recvCB, NWK_SEG_RECV_CALLBACK segRecvCB);
void nwk_master_mac_event_handler(uint8_t module, uint32_t event, uint32_t param);

void nwk_master_process_join_req(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);
void nwk_master_process_single_data(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);
void nwk_master_process_multi_frag(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);

int nwk_master_segments_xfer(uint32_t addr, uint32_t totalLen, NWK_FILL_DATA_CALLBACK fillData);

uint32_t nwk_master_get_device_num();
uint32_t nwk_master_get_device_addr(uint16_t nid);
E_NWK_SLAVE_DEVICE_STATUS_T nwk_master_get_device_status(uint16_t nid);

void nwk_master_debug_list_devices();

void nwk_master_set_idle_level(E_NWK_IDLE_LEVEL_T level);          /* requested; active from a later key beacon */
E_NWK_IDLE_LEVEL_T nwk_master_get_idle_level();                     /* active (in the beacons now) */
E_NWK_IDLE_LEVEL_T nwk_master_get_requested_idle_level();

#endif

