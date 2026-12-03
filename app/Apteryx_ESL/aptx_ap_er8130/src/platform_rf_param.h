#ifndef __PLATFORM_RF_CONF_H
#define __PLATFORM_RF_CONF_H

/* RX-ready latency of the ER8130 radio after a TX or an rx_start, in ms.
 * Measured with "trans tx" on the ED against "trans rx" on the EFR32 AP: the
 * ED catches the ACK when the AP replies 400 us after the data frame and
 * misses it at 300 us, so the turnaround is about 0.4 ms; 1 ms keeps a 2x
 * margin. Added to every ACK timeout and, together with the drift margin
 * below, to every RX window scheduled from a beacon timestamp. */
#define PLATFORM_RF_RX_PREOPEN_TIME (1) //ms

/* Extra lead time for RX windows scheduled from a beacon timestamp (next
 * beacon, own DL slot), covering sleep-clock drift and scheduler jitter. Not
 * measured yet: 9 ms keeps the total lead time at the 10 ms the ED was tuned
 * with before the hardware latency and the drift margin were split. */
#define PLATFORM_RF_RX_DRIFT_MARGIN (9) //ms

/* Additional lead per round slept through without a beacon (round skip or a
 * missed beacon). A sniffer capture showed the EFR32 AP's beacon period at
 * 7.998 s (about -250 ppm, 1.8 ms/round); 3 ms/round covers that plus the
 * ED's own sleep-clock error, so a round-skip-3 wake-up (8 rounds) opens
 * 15 + 7 x 3 = 36 ms early instead of 15 ms. */
#define PLATFORM_RF_RX_DRIFT_PER_ROUND (3) //ms

/* RF_ATTR field of the MAC frame type byte: this node's TX->RX switch latency
 * in 4 ms units, which the peer waits before sending its ACK. The measured
 * 0.4 ms would call for 0, but the AP's MAC-path ACK (ISR -> queue -> task)
 * can then arrive sooner than 0.4 ms, so 1 (= 4 ms) stays until the field's
 * unit is refined in the protocol. */
#define RF_RX_ON_LATENCY 1

#endif
