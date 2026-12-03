# ============================================================================
# aptx_ap_er8130 - Apteryx ESL access point (AP) on ER8130A / er8131p9.
#
# Builds protocol/apteryx in master (AP) mode against the current WISE SDK,
# the same layout as ../../aptx_ed_er8130/cmake. NCP mode with a small DL
# queue (src/apteryx_app_config.h) until the RCP mode exists.
#
#   cmake -S . -B build -G Ninja --toolchain toolchains/arm-gcc.cmake
#         -DARM_GCC_BIN="C:/esmt/Development_Suite/v1.0/tools/toolchain/gcc/bin"
#   cmake --build build
# ============================================================================
cmake_minimum_required(VERSION 3.20)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE MinSizeRel CACHE STRING "Build type (default = -Os)" FORCE)
endif()

project(aptx_ap_er8130 C)

# cmake/ -> aptx_ap_er8130/ -> Apteryx_ESL/ -> app/ -> wise_sdk/
get_filename_component(WISE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../.." ABSOLUTE)
set(APP_DIR   "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(ESL_DIR   "${APP_DIR}/..")
set(APTX_DIR  "${WISE_ROOT}/protocol/apteryx")
set(PLATFORM  er8131p9)

# ---------------------------------------------------------------------------
# WISE core + middleware (as the ED, plus the ctrl channel packet layer)
# ---------------------------------------------------------------------------
file(GLOB CORE_SRC CONFIGURE_DEPENDS
    ${WISE_ROOT}/wise_core_v2/api/*.c
    ${WISE_ROOT}/wise_core_v2/core_utils/*.c
    ${WISE_ROOT}/wise_core_v2/platform/hal_intf/*.c
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}/arm_core/cmsis/esmt/Source/*.c
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}/drv/*.c
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}/hdl/*.c
)
set(MIDDLEWARE_SRC
    ${WISE_ROOT}/middleware/retarget/retarget.c
    ${WISE_ROOT}/middleware/wise_system/wise_common.c
    ${WISE_ROOT}/middleware/wise_system/wise_event.c
    ${WISE_ROOT}/middleware/wise_system/wise_schlr.c
    ${WISE_ROOT}/middleware/wise_flash_filesystem/wise_file_system.c
)

# ---------------------------------------------------------------------------
# Apteryx protocol, AP (master) subset.
# ---------------------------------------------------------------------------
file(GLOB APTX_SRC CONFIGURE_DEPENDS
    ${APTX_DIR}/network/common/*.c
    ${APTX_DIR}/network/master/*.c
    ${APTX_DIR}/platform_intf/*.c
    ${APTX_DIR}/utility/*.c
    ${APTX_DIR}/application/common/*.c
    ${APTX_DIR}/application/ESL_AP/*.c
    ${APTX_DIR}/application/ESL_DataStream/ESL_DataStream_AP.c
)
list(APPEND APTX_SRC ${APTX_DIR}/application/ESLCommands/ESL_Command_AP.c)

add_executable(${PROJECT_NAME}
    ${APP_DIR}/src/main.c
    ${APP_DIR}/src/aptx_ctrl_packet.c                          # wise_ctrl_packet.c for the ctrl channel (spec 6.6)
    ${ESL_DIR}/wise_cli/cli.c
    ${APTX_SRC}
    ${CORE_SRC}
    ${MIDDLEWARE_SRC}
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${APP_DIR}/config
    ${APP_DIR}/src
    ${ESL_DIR}/wise_cli
    ${APTX_DIR}
    ${APTX_DIR}/platform_intf
    ${WISE_ROOT}/boards
    ${WISE_ROOT}/middleware
    ${WISE_ROOT}/middleware/wise_system
    ${WISE_ROOT}/middleware/retarget
    ${WISE_ROOT}/middleware/wise_flash_filesystem
    ${WISE_ROOT}/middleware/wise_ctrl_cmd
    ${WISE_ROOT}/wise_core_v2
    ${WISE_ROOT}/wise_core_v2/api
    ${WISE_ROOT}/wise_core_v2/core_utils
    ${WISE_ROOT}/wise_core_v2/platform/hal_intf
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}/arm_core
    ${WISE_ROOT}/wise_core_v2/radio_lib
    ${WISE_ROOT}/wise_core_v2/radio_lib/${PLATFORM}
)

# Heap: this AP runs in RCP mode (spec 6.13, src/apteryx_app_config.h): the DL
# frames come from the PC tool into a fixed pool of about 20 KB, so the heap
# only serves the MAC's per-slot buffers and stdio. Keep it in step with the
# Eclipse project. The linker script checks it against the stack
# (__HeapLimit to __StackLimit); its __ram_free__ assumes the default 16 KB
# heap and is not the real figure.
target_compile_definitions(${PROJECT_NAME} PRIVATE
    __STACK_SIZE=0x1000
    __HEAP_SIZE=0x3000
    TARGET_APP
    "PLATFORM_COMPONENTS_FILE=\"components_aptx_ap.h\""
    "BOARD_CONFIG_FILE=\"board_aptx_ap_evk.h\""
)

target_compile_options(${PROJECT_NAME} PRIVATE -std=gnu11)

target_link_libraries(${PROJECT_NAME} PRIVATE
    ${WISE_ROOT}/wise_core_v2/prebuilt_libs/libWISERadioLib_${PLATFORM}.a
)

set(BIN "$<TARGET_FILE_DIR:${PROJECT_NAME}>/${PROJECT_NAME}.bin")

if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set(LINKER_SCRIPT "${APP_DIR}/ldscripts/default_9006.ld")
    target_link_options(${PROJECT_NAME} PRIVATE
        -T "${LINKER_SCRIPT}"
        -Wl,-Map=$<TARGET_FILE_DIR:${PROJECT_NAME}>/${PROJECT_NAME}.map
    )
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND "${CMAKE_OBJCOPY}" -O binary "$<TARGET_FILE:${PROJECT_NAME}>" "${BIN}"
        COMMAND "${CMAKE_SIZE}" "$<TARGET_FILE:${PROJECT_NAME}>"
        COMMENT "objcopy -> ${PROJECT_NAME}.bin"
        VERBATIM
    )
else()
    message(FATAL_ERROR "Unsupported compiler '${CMAKE_C_COMPILER_ID}': use toolchains/arm-gcc.cmake.")
endif()

set_target_properties(${PROJECT_NAME} PROPERTIES LINK_DEPENDS "${LINKER_SCRIPT}")
