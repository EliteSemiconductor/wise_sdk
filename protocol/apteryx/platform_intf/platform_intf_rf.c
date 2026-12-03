#include <string.h>

#include "wise.h"
#include "apteryx.h"
#include "wise_radio_api.h"
#include "wise_tick_api.h"

#ifndef APTX_RADIO_INTF
#define APTX_RADIO_INTF             0
#endif

#define RADIO_BUFFER_LEN            1024

/* RF/PHY: GFSK 500 kbps, 915.5-923.3 MHz in 200 kHz steps (40 channels). */
WISE_RADIO_CFG_T aptxRadioCfg = 
{
    .modulation = E_MOD_TYPE_GFSK,

    //channel configuration
    .ch_freq_min = 915500000, //Hz
    .ch_freq_max = 923300000, //Hz

    .ch_spacing  = 200000,    //Hz

    //modem configuration
    .deviation = 250000, //Hz
    .data_rate = E_DATA_RATE_500K,
    .preamble = 0xAA, //pattern
    .preamble_len = 4,          //bytes

    .sync_word_len = 4,
    .syncword = 0x58EC6B98, //will be send out MSB first
};


/* Frame: preamble + syncword + 2-byte PHR + payload + CRC-16 CCITT.
 * PHR = [bit-reversed payload length][payload length]; the radio lib takes the
 * length from byte 1. The PHR is built/stripped here, callers see payload only. */
WISE_RADIO_PKT_FMT_T aptxRadioPktFmt = 
{
    .pkt_type = PKT_VARIABLE_LENGTH,
    .frame_format = (FRAME_FMT_PREAMBLE_EN | 
                    FRAME_FMT_SYNCWORD_EN | 
                    FRAME_FMT_HEADER_EN |
                    FRAME_FMT_CRC_EN | 
                    FRAME_FMT_MSB_FIRST),

    .max_pkt_length = 256,

    //frame header configure
    .phr =
    {
        .hdr_bytes = 2, //
        .hdr_config = (PHR_BYTE_ENDIAN_MSB_FIRST),
        .length_bit_size = 8, //8~12 bits
        .length_bit_offset = 0, //bit offset in header
    },
    
    //crc configure
    .crc =
    {
        .crc_config = (CRC_INPUT_BIT_ENDIAN_MSB_FIRST | 
                        CRC_OUTPUT_BYTE_ENDIAN_MSB_FIRST |
                        CRC_OUTPUT_BIT_ENDIAN_MSB_FIRST | 
                        CRC_INCLUDE_HEADER_ON),
        .crc_poly_sel = CRC_POLYNOMIAL_CCITT_16,
        .crc_seed = 0x1D0F,
    },
};


static uint8_t radioBuffer[RADIO_BUFFER_LEN];
static uint8_t txBuffer[PLATFORM_RF_PHR_LEN + PLATFORM_RF_MAX_PAYLOAD_LEN];
static int16_t lastRxRssi = 0;
static uint32_t rxErrCount = 0;     /* radio reported WISE_RADIO_EVT_RX_ERR */

static uint8_t bitRev8(uint8_t v)
{
    v = (uint8_t)(((v & 0xF0) >> 4) | ((v & 0x0F) << 4));
    v = (uint8_t)(((v & 0xCC) >> 2) | ((v & 0x33) << 2));
    v = (uint8_t)(((v & 0xAA) >> 1) | ((v & 0x55) << 1));
    return v;
}

/* Received frame = PHR + payload [+ CRC]. The payload length is PHR byte 1;
 * frameLen (radio lib data_len) is hdr + payload + crcWidth here, so it only
 * bounds the payload. Returns the payload length, or -1 if the PHR is not
 * the [bit-reversed length][length] pair we send. */
static int rfStripPhr(const uint8_t* pFrame, uint16_t frameLen)
{
    if(frameLen < PLATFORM_RF_PHR_LEN)
        return -1;
    if((pFrame[0] != bitRev8(pFrame[1])) || (frameLen < (uint16_t)(PLATFORM_RF_PHR_LEN + pFrame[1])))
        return -1;
    return pFrame[1];
}

static void radioEventHandler(WISE_RADIO_EVT_T evt);
static APTX_RX_CALLBACK_T rxCBProc;

void radioEventHandler(WISE_RADIO_EVT_T evt)
{
    if(evt & WISE_RADIO_EVT_RX_FRAME)
    {
        while(wise_radio_get_rx_frame_num(APTX_RADIO_INTF) > 0)
        {
            WISE_RX_META_T frameMeta;
            uint32_t frameAddr = 0;

            if(WISE_SUCCESS == wise_radio_get_rx_frame_info(APTX_RADIO_INTF, &frameAddr, &frameMeta))
            {
                if(frameMeta.valid == RX_FRAME_VALID)
                {
                    uint8_t* pFrame = (uint8_t*)frameAddr;
                    int payloadLen = rfStripPhr(pFrame, (uint16_t)frameMeta.data_len);

                    if((payloadLen >= 0) && rxCBProc)
                    {
                        uint32_t frameTimestamp = wise_get_tu();
                        (rxCBProc)(frameTimestamp,
                                   frameMeta.ch_index,
                                   frameMeta.rssi,
                                   frameMeta.ch_frequency,
                                   pFrame + PLATFORM_RF_PHR_LEN,
                                   (uint8_t)payloadLen);
                    }

                    lastRxRssi = frameMeta.rssi;
                }
            }

            wise_radio_release_rx_frame(APTX_RADIO_INTF);
        }
    }

    if(evt & WISE_RADIO_EVT_RX_ERR)
    {
        rxErrCount++;
        debug_print("rx err\n");
        wise_radio_release_rx_frame(APTX_RADIO_INTF);
    }
}

uint32_t platform_rf_get_rx_err_count()
{
    return rxErrCount;
}


int32_t platform_rf_init()
{
    WISE_RADIO_BUFFER_T bufferPool = {RADIO_BUFFER_LEN, (uint32_t)radioBuffer};

    rxCBProc = NULL;

    if(WISE_SUCCESS != wise_radio_init(APTX_RADIO_INTF))
        return APTX_ERR;

    wise_radio_set_tx_io_mode(APTX_RADIO_INTF, CORE_IO_BLOCKING);
    wise_radio_set_evt_callback(APTX_RADIO_INTF, radioEventHandler);
    wise_radio_set_buffer(APTX_RADIO_INTF, &bufferPool);
    if(WISE_SUCCESS != wise_radio_config(APTX_RADIO_INTF, &aptxRadioCfg, &aptxRadioPktFmt))
        return APTX_ERR;
    wise_radio_set_rx_mode(APTX_RADIO_INTF, RADIO_RX_CONTINUOUS);
    
    return APTX_NO_ERR;
}


void platform_rf_deinit()
{
    wise_radio_deinit(APTX_RADIO_INTF);
}

int32_t platform_rf_get_frequence(uint8_t channel, uint32_t* freq)
{
    uint32_t chFreq = 0;

    if(WISE_SUCCESS == wise_radio_get_channel_freq(APTX_RADIO_INTF, channel, &chFreq))
    {
        *freq = chFreq;
        return APTX_NO_ERR;
    }

    return APTX_ERR;
}

/* Apteryx keeps TX power in deci-dBm; the radio API takes whole dBm. */
int32_t platform_rf_set_txpwr(int16_t deciDBm)
{
    if(WISE_SUCCESS != wise_radio_set_tx_pwr_dbm(APTX_RADIO_INTF, (int8_t)(deciDBm / 10)))
        return APTX_ERR;

    return APTX_NO_ERR;
}

int16_t platform_rf_get_txpwr()
{
    int8_t dbm = (int8_t)wise_radio_get_tx_pwr_dbm(APTX_RADIO_INTF);

    return (int16_t)dbm * 10;
}

int16_t platform_rf_get_last_rssi()
{
    return lastRxRssi;
}

int32_t platform_rf_start_rx(uint8_t channel)
{
    if(WISE_SUCCESS != wise_radio_rx_start(APTX_RADIO_INTF, channel))
        return APTX_ERR;

    return APTX_NO_ERR;
}

int32_t platform_rf_stop_rx()
{
    wise_radio_rx_stop(APTX_RADIO_INTF);
    return APTX_NO_ERR;
}

int32_t platform_rf_tx_frame(uint16_t channel,
                                uint8_t* pFrame,
                                uint8_t length,
                                ST_RF_TX_CONFIG_T* txCfg)
{
    if(txCfg && (txCfg->mode == E_RF_TX_MODE_CSMA))
    {
        WISE_RADIO_CCA_T cca = {0};

        // keep backoff exponents and seed as they are in the radio
        wise_radio_get_csma_cfg(APTX_RADIO_INTF, &cca);
        cca.mode = E_WISE_CCA_CSMA;
        cca.threshold_dbm = -90;
        cca.timeout = (uint16_t)txCfg->timeUs;
        cca.csma_mode = 1;
        cca.cca_times = 0;
        cca.retry = 0;
        cca.csma_time3 = 0;
        wise_radio_set_csma_cfg(APTX_RADIO_INTF, &cca);
        wise_radio_tx_csma_en(APTX_RADIO_INTF, ENABLE);
    }
    else
        wise_radio_tx_csma_en(APTX_RADIO_INTF, DISABLE);

    if(length > PLATFORM_RF_MAX_PAYLOAD_LEN)
        return APTX_ERR;

    txBuffer[0] = bitRev8(length);
    txBuffer[1] = length;
    memcpy(&txBuffer[PLATFORM_RF_PHR_LEN], pFrame, length);

    if(WISE_SUCCESS == wise_radio_tx_frame(APTX_RADIO_INTF, (uint8_t)channel, txBuffer, (uint16_t)(length + PLATFORM_RF_PHR_LEN)))
        return APTX_NO_ERR;
    else
        return APTX_ERR;
}

void platform_rf_set_rx_callback(APTX_RX_CALLBACK_T callback)
{
    if(callback)
        rxCBProc = callback;
}
