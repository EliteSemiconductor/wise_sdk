#ifndef __APTX_SNIFFER_H
#define __APTX_SNIFFER_H

#include <stdint.h>

int32_t aptx_sniffer_init();
void aptx_sniffer_start();
void aptx_sniffer_stop();
void aptx_sniffer_set_channel(uint16_t chNum);
uint16_t aptx_sniffer_get_channel();
void aptx_sniffer_set_filter_addr(uint32_t addr);
uint32_t aptx_sniffer_get_filter_addr();

void sniffer_show_beacon(uint8_t on);
void sniffer_show_subbeacon(uint8_t on);
void sniffer_show_packet(uint8_t on);
void sniffer_show_indicator(uint8_t on);
void sniffer_show_data(uint8_t on);
void sniffer_show_ack(uint8_t on);
void sniffer_show_simple(uint8_t on);
void sniffer_show_compact(uint8_t on);   /* one line per frame, overrides simple */

void aptx_sniffer_frame_receive(uint32_t timeStamp, uint16_t channel, int8_t rssi, uint32_t freq, uint8_t* pFrame, uint8_t frameLen);

#endif

