/*
 * The packet layer of middleware/wise_ctrl_cmd for the PC tool's ctrl channel
 * (aptx_ctrl_cmd.c, spec 6.6). The system keeps MIDDLEWARE_WISE_CTRL_CMD off
 * (config/components_aptx_ap.h) so wise_common.c leaves the console bytes to
 * the AP; this file turns it on for wise_ctrl_packet.c alone. The build
 * compiles this file instead of the middleware folder.
 */

#define MIDDLEWARE_WISE_CTRL_CMD 1
#include "wise_ctrl_packet.c"
