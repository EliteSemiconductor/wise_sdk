# ============================================================================
# aptx_ed_er8130 - Apteryx ESL end device (ED) on ER8130A / er8131p9.
#
# Builds protocol/apteryx in slave (ED) mode against the current WISE SDK.
# Same layout as app/project_template/cmake: all CMake lives here, the SDK
# tree is referenced by path (WISE_ROOT), radio comes from the prebuilt
# libWISERadioLib_er8131p9.a.
#
#   cmake -S . -B build -G Ninja --toolchain toolchains/arm-gcc.cmake
#         -DARM_GCC_BIN="C:/esmt/Development_Suite/v1.0/tools/toolchain/gcc/bin"
#         [-DAPTX_ED_BOARD=evk|evk_virtual_rwb]
#   cmake --build build
#
# APTX_ED_BOARD selects the board header (BOARD_CONFIG_FILE), mirroring the
# Eclipse configurations er8131p9 (evk, default) and
# er8131p9_virtual_rwb (evk_virtual_rwb: the EVK with the virtual BWR panel).
# ============================================================================
cmake_minimum_required(VERSION 3.20)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE MinSizeRel CACHE STRING "Build type (default = -Os)" FORCE)
endif()

project(aptx_ed_er8130 C)

# cmake/ -> aptx_ed_er8130/ -> Apteryx_ESL/ -> app/ -> wise_sdk/
get_filename_component(WISE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../.." ABSOLUTE)
set(APP_DIR   "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(ESL_DIR   "${APP_DIR}/..")
set(APTX_DIR  "${WISE_ROOT}/protocol/apteryx")
set(PLATFORM  er8131p9)

# ---------------------------------------------------------------------------
# WISE core + middleware (same set as project_template, plus flash filesystem)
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
    ${WISE_ROOT}/middleware/wise_img_codec/wise_img_codec_rle.c   # RLE image transfers (spec 6.9)
)

# ---------------------------------------------------------------------------
# Apteryx protocol, ED (slave) subset. Master-only and AP-only folders are
# left out, matching the excludes of the original Eclipse project.
# ---------------------------------------------------------------------------
file(GLOB APTX_SRC CONFIGURE_DEPENDS
    ${APTX_DIR}/network/common/*.c
    ${APTX_DIR}/network/slave/*.c
    ${APTX_DIR}/platform_intf/*.c
    ${APTX_DIR}/utility/*.c
    ${APTX_DIR}/application/common/*.c
    ${APTX_DIR}/application/ESL_ED/*.c
)
list(APPEND APTX_SRC ${APTX_DIR}/application/ESLCommands/ESL_Command_ED.c)

add_executable(${PROJECT_NAME}
    ${APP_DIR}/src/main.c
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
    ${WISE_ROOT}/middleware/wise_img_codec
    ${WISE_ROOT}/middleware/wise_epd              # panel IDs for apteryx_app_config.h, even without EPD sources
    ${WISE_ROOT}/wise_core_v2
    ${WISE_ROOT}/wise_core_v2/api
    ${WISE_ROOT}/wise_core_v2/core_utils
    ${WISE_ROOT}/wise_core_v2/platform/hal_intf
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}/arm_core
    ${WISE_ROOT}/wise_core_v2/radio_lib
    ${WISE_ROOT}/wise_core_v2/radio_lib/${PLATFORM}
)

# Board selection: evk = config/board_aptx_ed_evk.h (ER813x EVK, UART0 on
# pins 0/1), evk_virtual_rwb = the EVK with the virtual BWR 128x80 panel.
# Boards of a customer product are added by customer_*.cmake files in this folder,
# which exist only in the internal repository; each sets the variables below for
# its boards.
set(APTX_ED_BOARD "evk" CACHE STRING "Board header to build for: evk or evk_virtual_rwb")
# APTX_ED_CONFIG_NAME = the matching Eclipse build configuration: the build
# number counter (build_info/<config>) is shared by both build systems per board.
# APTX_PROD_ED_MODEL = the ED model in the product ID (application/common/apteryx_product.h),
# the same value as that Eclipse configuration so a firmware update accepts either build.
unset(BOARD_CONFIG_FILE)
file(GLOB _aptx_ed_customer_cmake ${CMAKE_CURRENT_LIST_DIR}/customer_*.cmake)
foreach(_f ${_aptx_ed_customer_cmake})
    include(${_f})
endforeach()
if(BOARD_CONFIG_FILE)
    # set by a customer_*.cmake
elseif(APTX_ED_BOARD STREQUAL "evk")
    set(BOARD_CONFIG_FILE "board_aptx_ed_evk.h")
    set(APTX_ED_CONFIG_NAME "er8131p9")
    set(APTX_PROD_ED_MODEL "0x002")
elseif(APTX_ED_BOARD STREQUAL "evk_virtual_rwb")
    set(BOARD_CONFIG_FILE "board_aptx_ed_evk_virtual_rwb.h")   # EVK with the virtual BWR 128x80 panel
    set(APTX_ED_CONFIG_NAME "er8131p9_virtual_rwb")
    set(APTX_PROD_ED_MODEL "0x003")
else()
    message(FATAL_ERROR "APTX_ED_BOARD='${APTX_ED_BOARD}': use evk or evk_virtual_rwb.")
endif()
# Boot behaviour: the ED starts the normal network at power-on unless a
# console key arrives within 3 s (config mode). Override with
# -DAPTX_ED_BOOT_AUTOSTART=ON|OFF.
option(APTX_ED_BOOT_AUTOSTART "Start the ED network at power-on (key within 3 s = config mode)" ON)

# EPD support (middleware/wise_epd + the "epd" CLI test command in
# src/cli_cmd_epd.c). Whether the command actually exists is decided by the
# board header: EPD_PANEL defined and not WISE_EPD_PANEL_NONE (see
# src/apteryx_app_config.h); this option only adds the sources, which compile
# to nothing on a board without a panel. Keep it ON: a product board has a real
# panel and evk_virtual_rwb the virtual one (console UART), and with it OFF a board
# header that names a panel fails to link (command_epd missing).
option(APTX_ED_EPD "Compile middleware/wise_epd and the epd CLI test command" ON)
if(APTX_ED_EPD)
    file(GLOB EPD_SRC CONFIGURE_DEPENDS
        ${WISE_ROOT}/middleware/wise_epd/*.c
        ${WISE_ROOT}/middleware/wise_epd/drivers/*.c
    )
    target_sources(${PROJECT_NAME} PRIVATE ${EPD_SRC} ${APP_DIR}/src/cli_cmd_epd.c)
    target_compile_definitions(${PROJECT_NAME} PRIVATE WISE_EPD_LOG_LEVEL=1)
endif()
message(STATUS "aptx_ed_er8130: board ${APTX_ED_BOARD} (${BOARD_CONFIG_FILE}), boot autostart ${APTX_ED_BOOT_AUTOSTART}, epd sources ${APTX_ED_EPD}")

# Firmware version: major / minor here and in eclipse/.cproject (Defined symbols);
# the build number (low 16 bits of aptx_ed_get_fw_version) is counted by
# tools/build_number.bat before every build into build_info/<Eclipse configuration>,
# so each board counts separately and continues across Eclipse and CMake.
set(APTX_ED_BUILD_INFO_DIR "${APP_DIR}/build_info/${APTX_ED_CONFIG_NAME}")
target_include_directories(${PROJECT_NAME} PRIVATE ${APTX_ED_BUILD_INFO_DIR})   # aptx_ed_build_number.h
set(APTX_ED_VER_MAJOR 1 CACHE STRING "ED firmware major version")
set(APTX_ED_VER_MINOR 0 CACHE STRING "ED firmware minor version")
if(WIN32 OR CMAKE_HOST_WIN32)
    add_custom_target(aptx_ed_build_number
        COMMAND cmd /c "${APP_DIR}/tools/build_number.bat" "${APTX_ED_BUILD_INFO_DIR}"
        BYPRODUCTS "${APTX_ED_BUILD_INFO_DIR}/aptx_ed_build_number.h"
        COMMENT "build number"
        VERBATIM
    )
    add_dependencies(${PROJECT_NAME} aptx_ed_build_number)
endif()

# Keep in step with eclipse/.cproject (Defined symbols).
target_compile_definitions(${PROJECT_NAME} PRIVATE
    APTX_ED_VER_MAJOR=${APTX_ED_VER_MAJOR}
    APTX_ED_VER_MINOR=${APTX_ED_VER_MINOR}
    APTX_PROD_ED_MODEL=${APTX_PROD_ED_MODEL}
    __STACK_SIZE=0x800
    __HEAP_SIZE=0x4000
    TARGET_APP
    "PLATFORM_COMPONENTS_FILE=\"components_aptx_ed.h\""
    "BOARD_CONFIG_FILE=\"${BOARD_CONFIG_FILE}\""
    $<$<BOOL:${APTX_ED_BOOT_AUTOSTART}>:APTX_ED_BOOT_AUTOSTART=1>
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
