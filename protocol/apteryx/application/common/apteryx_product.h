#ifndef __APTX_ESL_PROD_H
#define __APTX_ESL_PROD_H

#define APTX_ID                 0xEAUL      /* unsigned long: shifted into bit 31 below */

#define APTX_PROD_TYPE_AP       1
#define APTX_PROD_TYPE_ED       2

#ifndef APTX_PROD_ED_MODEL
#define APTX_PROD_ED_MODEL      0xFFF
#endif

#define APTX_ED_PROD_ID         ((APTX_ID << 24) | ((APTX_PROD_TYPE_ED & 0xf) << 20) | (APTX_PROD_ED_MODEL & 0xFFF))

/* AP model: set in the AP's apteryx_app_config.h (0x001 EFR32FG12, 0x002 ER8130).
 * Reported in ESL_APRPT_INFO; an AP firmware update must carry the same ID (spec 6.12). */
#ifndef APTX_PROD_AP_MODEL
#define APTX_PROD_AP_MODEL      0xFFF
#endif

#define APTX_AP_PROD_ID         ((APTX_ID << 24) | ((APTX_PROD_TYPE_AP & 0xf) << 20) | (APTX_PROD_AP_MODEL & 0xFFF))

#endif
