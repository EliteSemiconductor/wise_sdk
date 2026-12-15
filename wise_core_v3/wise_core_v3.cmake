# wise_core_v3 for the CMake builds of the app projects that link it as the prebuilt
# platform library of app/WISEPlatformLib (radio included), as their Eclipse
# configurations do:
#
#   include(${WISE_ROOT}/wise_core_v3/wise_core_v3.cmake)
#
#   WISE_CORE_V3_SRC  the sources to compile: the startup only, which takes the app's
#                     __STACK_SIZE and __HEAP_SIZE and builds the vector table
#   WISE_CORE_V3_INC  the include paths (public headers only)
#   WISE_CORE_V3_LIB  the platform library; link it after the other libraries
#
# Needs WISE_ROOT and PLATFORM (subg_soc_9006).

file(GLOB WISE_CORE_V3_SRC CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/arm_core/cm3/*.c)
set(WISE_CORE_V3_LIB ${CMAKE_CURRENT_LIST_DIR}/prebuilt_libs/libWISEPlatformLib_${PLATFORM}.a)
set(WISE_CORE_V3_INC
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/api
    ${CMAKE_CURRENT_LIST_DIR}/arm_core/cm3
)
