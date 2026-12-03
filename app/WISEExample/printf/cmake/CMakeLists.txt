# ============================================================================
# WISEExample/printf_example ??ER8130 / er8131p9.
#
#   cmake -S . -B build -G Ninja --toolchain toolchains/arm-gcc.cmake -DARM_GCC_BIN="C:/esmt/Development_Suite/v1.0/tools/toolchain/gcc/bin"
#   cmake --build build
# ============================================================================
cmake_minimum_required(VERSION 3.20)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE MinSizeRel CACHE STRING "Build type (default = -Os)" FORCE)
endif()

project(printf_example C)

# cmake/ -> <module>/ -> WISEExample/ -> app/ -> wise_sdk/
get_filename_component(WISE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../.." ABSOLUTE)
set(APP_DIR  "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(PLATFORM er8131p9)

file(GLOB CORE_SRC CONFIGURE_DEPENDS
    ${WISE_ROOT}/wise_core_v2/api/*.c
    ${WISE_ROOT}/wise_core_v2/core_utils/*.c
    ${WISE_ROOT}/wise_core_v2/platform/hal_intf/*.c
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}/arm_core/cmsis/esmt/Source/*.c
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}/drv/*.c
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}/hdl/*.c
)
set(EXTRA_SRC ${WISE_ROOT}/middleware/retarget/retarget.c)

add_executable(${PROJECT_NAME}
    ${APP_DIR}/src/main.c
    ${EXTRA_SRC}
    ${CORE_SRC}
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${APP_DIR}/src
    ${WISE_ROOT}/middleware/retarget
    ${WISE_ROOT}/wise_core_v2
    ${WISE_ROOT}/wise_core_v2/api
    ${WISE_ROOT}/wise_core_v2/core_utils
    ${WISE_ROOT}/wise_core_v2/platform/hal_intf
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}
    ${WISE_ROOT}/wise_core_v2/platform/${PLATFORM}/arm_core
    ${WISE_ROOT}/wise_core_v2/radio_lib
    ${WISE_ROOT}/wise_core_v2/radio_lib/${PLATFORM}
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    __STACK_SIZE=0x1000
    __HEAP_SIZE=0x4000
    TARGET_APP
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
    set_target_properties(${PROJECT_NAME} PROPERTIES LINK_DEPENDS "${LINKER_SCRIPT}")

    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND "${CMAKE_OBJCOPY}" -O binary "$<TARGET_FILE:${PROJECT_NAME}>" "${BIN}"
        COMMAND "${CMAKE_SIZE}" "$<TARGET_FILE:${PROJECT_NAME}>"
        COMMENT "Created ${BIN}"
        VERBATIM
    )
elseif(CMAKE_C_COMPILER_ID STREQUAL "ARMClang")
    set(SCATTER_FILE "${APP_DIR}/keil/er8130_9006.sct")
    target_link_options(${PROJECT_NAME} PRIVATE
        --cpu=Cortex-M3
        "--scatter=${SCATTER_FILE}"
        --map
        --info=summarysizes
    )
    set_target_properties(${PROJECT_NAME} PROPERTIES LINK_DEPENDS "${SCATTER_FILE}")

    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND "${FROMELF}" --bin --output "${BIN}" "$<TARGET_FILE:${PROJECT_NAME}>"
        COMMENT "Created ${BIN}"
        VERBATIM
    )
endif()
