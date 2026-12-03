#ifndef __APTERYX_NETWORK_SLAVE_H 
#define __APTERYX_NETWORK_SLAVE_H

#include <stdint.h>
#include "apteryx.h"

int nwk_slave_init(NWK_PACKET_RECV_CALLBACK recvCB, NWK_SEG_RECV_CALLBACK segRecvCB);
void nwk_slave_mac_event_handler(uint8_t module, uint32_t event, uint32_t param);

void nwk_slave_process_join_resp(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);
void nwk_slave_process_single_data(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);
void nwk_slave_process_segments(ST_FRAME_META_T* meta, uint32_t srcAddr, uint8_t* pNwkPacket, uint8_t len);


#endif

