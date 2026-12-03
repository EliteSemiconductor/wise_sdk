#ifndef __ESL_COMMANDS_ED_H 
#define __ESL_COMMANDS_ED_H

#include <stdint.h>
#include "ESL_Commands_def.h"
#include "apteryx.h"

//  ESL command format
//      --------------------------------------------------
//      |  |  |  |  |  |  |  |  |  |  |  |  |            |
//      --------------------------------------------------
//      |Target Addr| CMD |Data Len| seq no |   Data     |
//      --------------------------------------------------
//      |    4      |  2  |   3    |   3    |    N       |
//      --------------------------------------------------
//

void esl_cmd_ed_init();     // after aptx_event_init(): hooks the UL events used by the reboot request
void esl_process_command(uint32_t srcAddr, uint8_t* cmd, int len);
void esl_cmd_ed_reboot_request();
void esl_cmd_ed_image_chunk(uint8_t* data, uint32_t dataLen, uint32_t seqNo);   /* ESL_REQ_ED_UPDATE_IMAGE data area */
void esl_cmd_ed_display_image(uint8_t index);                                    /* ESL_REQ_ED_DISPLAY_IMAGE */
void esl_cmd_ed_clear_image(uint8_t mask);                                       /* ESL_REQ_ED_CLEAR_IMAGE */
void esl_cmd_ed_fw_start(uint8_t* data, uint32_t dataLen);                       /* ESL_REQ_ED_FW_START data area */
void esl_cmd_ed_fw_data(uint8_t* data, uint32_t dataLen);                        /* ESL_REQ_ED_FW_DATA data area */

void esl_cmd_ed_report_device_info();

#endif
