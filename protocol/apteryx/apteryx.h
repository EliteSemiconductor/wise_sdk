#ifndef __APTERYX_H 
#define __APTERYX_H

#include "apteryx_app_config.h"
#include "platform_rf_param.h"

#include "platform_intf/platform_intf_os.h"

#include "utility/link_list.h"
#include "platform_intf/platform_intf.h"
#include "platform_intf/platform_intf_rf.h"
#include "platform_intf/platform_intf_storage.h"
#include "network/common/apteryx_mac_format.h"
#include "network/common/apteryx_mac.h"
#include "network/common/apteryx_network.h"
#include "network/common/apteryx_frame_queue.h"
#include "network/common/apteryx_event.h"
#include "network/common/apteryx_event_define.h"
#include "application/common/system_config.h"
#include "application/common/apteryx_product.h"
#include "application/ESLCommands/ESL_Commands_def.h"

#ifdef APTERYX_MODE_MASTER
#include "network/master/apteryx_ap_mode.h"
#include "network/master/apteryx_mac_master.h"
#include "network/master/apteryx_network_master.h"
#include "network/master/apteryx_mac_master_dl_mgr.h"
#include "network/master/apteryx_device_table.h"
#include "application/ESL_AP/apteryx_ESL_master.h"
#include "application/ESL_AP/aptx_ctrl_cmd.h"
#include "application/ESLCommands/ESL_Command_AP.h"
#include "application/ESL_DataStream/ESL_DataStream_AP.h"
#include "ESL_AP_Config.h"
#elif defined APTERYX_MODE_SLAVE
#include "network/slave/apteryx_network_slave.h"
#include "network/slave/apteryx_mac_slave.h"
#include "application/ESL_ED/apteryx_ESL_ED.h"
#include "application/ESLCommands/ESL_Command_ED.h"
#else
#error "No Apteryx APP defined"
#endif

#endif
