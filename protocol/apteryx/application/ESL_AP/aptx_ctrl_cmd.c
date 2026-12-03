/*
 * PC tool channel of the Apteryx AP: wise_ctrl_packet frames on the console
 * UART, with an application-only command set (see aptx_ctrl_cmd.h).
 *
 * This file implements wise_ctrl_cmd_init() / wise_ctrl_cmd_process() itself,
 * like app/radio_ctrl does: middleware/wise_ctrl_cmd/wise_ctrl_cmd.c is the
 * ER8130 system command set and is not compiled into the AP.
 */

#include <string.h>

#include "apteryx.h"
#include "platform_intf/platform_intf_console.h"
#include "wise_ctrl_packet.h"
#include "wise_ctrl_cmd.h"
#include "wise_ctrl_cmd_def.h"
#include "aptx_ctrl_cmd.h"

static uint8_t ctrlRegistered = 0;

static int32_t ctrlPktOutput(uint8_t* buffer, int len)
{
    if(len > 0)
        platform_console_write_raw(buffer, (uint32_t)len);     /* binary: no LF -> CR LF conversion */

    return WISE_SUCCESS;
}

static int32_t ctrlPktRecv(uint8_t* buffer, int len)
{
    if(len > 0)
        wise_ctrl_cmd_process(buffer, (uint16_t)len);

    return WISE_SUCCESS;
}

/* <type|RESP> <sub> <result> [<ESL seq, 3 bytes>]
 * The seq echoes the request so the tool can keep several requests
 * outstanding and match each ack; seqBytes is NULL when the request was too
 * short to carry one. */
static void ctrlSendResp(uint8_t cmdType, uint8_t subCmd, uint8_t result, const uint8_t* seqBytes)
{
    uint32_t bufAddr = 0, bufLen = 0;
    uint8_t* resp;
    uint32_t len = seqBytes ? 6 : 3;

    wise_pkt_get_output_buf(&bufAddr, &bufLen);
    if(!bufAddr || (bufLen < len))
        return;

    resp = (uint8_t*)bufAddr;
    resp[0] = cmdType | WISE_FLAG_RESP;
    resp[1] = subCmd;
    resp[2] = result;
    if(seqBytes)
        memcpy(&resp[3], seqBytes, 3);

    wise_pkt_start_output(len, PKT_OUTPUT_NO_WAIT);
}

int32_t wise_ctrl_cmd_init()
{
    return WISE_SUCCESS;
}

int32_t wise_ctrl_cmd_process(uint8_t* cmdBuf, uint16_t len)
{
    uint8_t cmdType;
    uint8_t subCmd;

    if(len < 2)
        return WISE_FAIL;

    if(cmdBuf[0] & WISE_FLAG_RESP)   /* the tool does not answer anything we send */
        return WISE_SUCCESS;

    cmdType = cmdBuf[0] & WISE_MASK_CMD_TYPE;
    subCmd = cmdBuf[1];

    if((cmdType != WISE_CMD_TYPE_APP) || (subCmd != CMD_APP_ESL))
    {
        APTX_DEBUG("ctrl: unsupported command %02x %02x\n", cmdBuf[0], subCmd);
        ctrlSendResp(cmdType, subCmd, WISE_CMD_FAIL, NULL);
        return WISE_FAIL;
    }

    if((len - 2) < ESL_CMD_HEADER_LEN)
    {
        APTX_DEBUG("ctrl: ESL command too short (%d)\n", len - 2);
        ctrlSendResp(cmdType, subCmd, WISE_CMD_FAIL, NULL);
        return WISE_FAIL;
    }

    /* Source 0 = the server side; the ESL layer handles AP-targeted commands
     * itself and forwards ED-targeted ones over the air. */
    if(APTX_NO_ERR != esl_process_command(0, &cmdBuf[2], len - 2, NULL))
    {
        ctrlSendResp(cmdType, subCmd, WISE_CMD_FAIL, &cmdBuf[2 + ESL_CMD_HDR_OFFSET_SEQ]);  /* e.g. DL queue full: the tool retries */
        return WISE_FAIL;
    }

    ctrlSendResp(cmdType, subCmd, WISE_CMD_SUCCESS, &cmdBuf[2 + ESL_CMD_HDR_OFFSET_SEQ]);
    return WISE_SUCCESS;
}

int32_t aptx_ctrl_init(void)
{
    ctrlRegistered = 0;

    wise_ctrl_cmd_init();
    if(PKT_NO_ERR != wise_pkt_init(ctrlPktOutput, ctrlPktRecv))
        return APTX_ERR;

    return APTX_NO_ERR;
}

int8_t aptx_ctrl_input(uint8_t c)
{
    return (wise_pkt_input(c) != 0) ? 1 : 0;   /* -1 (bad frame) is still a packet byte */
}

int32_t aptx_ctrl_send_esl(const uint8_t* cmd, uint16_t len)
{
    uint32_t bufAddr = 0, bufLen = 0;
    uint8_t* pkt;

    if(!ctrlRegistered)
        return APTX_ERR;

    wise_pkt_get_output_buf(&bufAddr, &bufLen);
    if(!bufAddr || ((uint32_t)len + 2 > bufLen))
        return APTX_ERR;

    pkt = (uint8_t*)bufAddr;
    pkt[0] = WISE_CMD_TYPE_APP;
    pkt[1] = CMD_APP_ESL;
    memcpy(&pkt[2], cmd, len);

    if(PKT_NO_ERR != wise_pkt_start_output(len + 2, PKT_OUTPUT_NO_WAIT))
        return APTX_ERR;

    return APTX_NO_ERR;
}

void aptx_ctrl_set_registered(uint8_t on)
{
    ctrlRegistered = on ? 1 : 0;
}

uint8_t aptx_ctrl_is_registered(void)
{
    return ctrlRegistered;
}
