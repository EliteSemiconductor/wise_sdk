#ifndef __ESL_COMMANDS_AP_H 
#define __ESL_COMMANDS_AP_H

#include <stdint.h>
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

int esl_process_command(uint32_t srcAddr, uint8_t* cmd, int len, ST_NWK_META_T* nwkMeta);   /* NWK_PACKET_RECV_CALLBACK; APTX_ERR when a forward to an ED was refused */

// AP
void esl_ap_report_info(uint32_t reqSeq);                           /* ESL_APRPT_INFO with the request's seq */
void esl_ap_report_dev_table(uint16_t startNid, uint32_t reqSeq); /* ESL_APRPT_DEV_TABLE page starting at startNid */
#define ESL_IDLE_LEVEL_NOTICE_SEQ   0xFFFFFFFFUL                    /* esl_ap_report_idle_level: not a reply, the AP's own report */
void esl_ap_report_idle_level(uint32_t reqSeq, uint8_t result);   /* ESL_APRPT_IDLE_LEVEL, reply or change notice */
void esl_ap_report_fw_status(uint32_t reqSeq, uint16_t reqCmd, uint8_t fwResult);   /* ESL_APRPT_FW_STATUS reply (spec 6.12) */
void esl_ap_report_new_device(uint32_t devAddr, void* devInfo, int infoSize);   /* ESL_APRPT_ED_CONNECTED, devInfo = ED address (4) */
void esl_ap_report_lost_device(uint32_t devAddr);                                /* ESL_APRPT_ED_LOST_CONN */
void esl_ap_job_dl_idle(uint32_t devAddr);     /* APTX_EVT_NWK_DL_IDLE: reports ESL_APRPT_JOB_DONE when the ED's job is complete */
void esl_ap_job_abort(uint32_t devAddr);       /* APTX_EVT_NWK_DEVICE_LOST: reports the running job as aborted */
void esl_ap_accept_data_stream(uint32_t devAddr, uint16_t streamID, char accept);
void esl_ap_request_stream_data(uint32_t devAddr, uint16_t streamID, int32_t length);
void esl_ap_finish_stream(uint32_t devAddr, uint16_t streamID, uint8_t finished);

int32_t esl_ap_forwar_to_ed(uint32_t devAddr, uint8_t* cmd, int length);
void esl_ap_forward_to_server(uint8_t* cmd, int length, ST_NWK_META_T* nwkMeta);

void esl_atoe_query_device_info(uint32_t devAddr);   /* devAddr: ED address or MAC_BCST_ADDR */
void esl_atoe_reboot(uint32_t devAddr);

// DL test
void esl_atoe_test_dl(uint32_t devAddr);

#ifdef APTX_AP_MODE_RCP
void esl_ap_rcp_init(void);     /* after aptx_nwk_init(): ESL_APRPT_DL_FETCH / _DL_RESULT for the DL manager (spec 6.13) */
#endif
#endif
