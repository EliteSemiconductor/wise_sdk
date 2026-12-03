#ifndef __APTERYX_APP_CONFIG_H
#define __APTERYX_APP_CONFIG_H

#define APTERYX_MODE_MASTER
#define APTERYX_USE_WISE_FILE_SYSTEM 1
#define APTX_PROD_AP_MODEL           0x002  /* ER8130 AP (application/common/apteryx_product.h) */

/* ER8130 has 64 KB of RAM, too little to queue whole jobs (NCP: about 3 DL
 * slots a round). This AP runs in RCP mode (spec 6.13): the PC tool keeps the
 * jobs and supplies the DL frames slot by slot. The EFR32 AP stays NCP. */
#define APTX_AP_MODE_RCP

#endif
