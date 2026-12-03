/*
 * PC tool channel of the Apteryx AP.
 *
 * Frames: middleware/wise_ctrl_cmd/wise_ctrl_packet.c on the console UART
 * (FC FC FC len_h len_l payload crc8). Only WISE_CMD_TYPE_APP / CMD_APP_ESL
 * is implemented: the payload after those two bytes is one ESL command
 * (12-byte header + data, see ESL_Commands_def.h) in either direction.
 *
 *   PC -> AP   05 10 <ESL command>      handled as if it came from the server
 *   AP -> PC   85 10 <result>           acknowledge of the frame above
 *   AP -> PC   05 10 <ESL command>      report or relayed ED message
 *
 * The AP relays ED messages only after the tool has sent
 * ESL_REQ_AP_REGISTER_CTRL (replied with ESL_APRPT_INFO).
 */

#ifndef __APTX_CTRL_CMD_H
#define __APTX_CTRL_CMD_H

#include <stdint.h>

int32_t aptx_ctrl_init(void);
int8_t aptx_ctrl_input(uint8_t c);                 /* console byte; 1 = taken by the packet layer, 0 = for the CLI */
int32_t aptx_ctrl_send_esl(const uint8_t* cmd, uint16_t len);   /* AP -> PC; APTX_ERR when no tool is registered */

void aptx_ctrl_set_registered(uint8_t on);
uint8_t aptx_ctrl_is_registered(void);

#endif
