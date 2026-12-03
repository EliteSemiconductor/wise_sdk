#ifndef __APTERYX_AP_MODE_H
#define __APTERYX_AP_MODE_H

/* AP operating mode, chosen at build time; the AP reports it in ESL_APRPT_INFO
 * (spec 6.6) so the PC tool knows how to drive it.
 *
 *   APTX_AP_MODE_NCP   the AP runs the whole network side: device table, DL
 *                      budget and job table, DL data queued in the AP.
 *   APTX_AP_MODE_RCP   the AP runs MAC / NWK and the slot schedule only; the PC
 *                      tool keeps the device and job state and supplies the DL
 *                      data slot by slot (spec 6.13).
 *
 * A build defines at most one of them; none means APTX_AP_MODE_NCP. */
#if defined(APTX_AP_MODE_NCP) && defined(APTX_AP_MODE_RCP)
#error "Define only one of APTX_AP_MODE_NCP and APTX_AP_MODE_RCP"
#endif

#if !defined(APTX_AP_MODE_NCP) && !defined(APTX_AP_MODE_RCP)
#define APTX_AP_MODE_NCP
#endif

#ifdef APTX_AP_MODE_RCP
#define APTX_AP_MODE                        ESL_AP_MODE_RCP

/* RCP sizes (spec 6.13, chapter 8); the app config may override them */
#ifndef APTX_RCP_BUF_SLOTS
#define APTX_RCP_BUF_SLOTS                  4       /* DL slots fetched ahead; the frame pool holds this many slots */
#endif
#ifndef APTX_RCP_MAX_DEVICES
#define APTX_RCP_MAX_DEVICES                64      /* demand table entries */
#endif
#ifndef APTX_RCP_LOCAL_FRAMES
#define APTX_RCP_LOCAL_FRAMES               8       /* the AP's own downlink: join responses, console commands */
#endif
#ifndef APTX_RCP_DUP_CACHE
#define APTX_RCP_DUP_CACHE                  32      /* recent uplink senders (duplicate check, RX latency, last seen) */
#endif
#else
#define APTX_AP_MODE                        ESL_AP_MODE_NCP
#endif

#endif
