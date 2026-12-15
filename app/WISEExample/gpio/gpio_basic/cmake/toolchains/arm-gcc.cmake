# ============================================================================
# CMake toolchain file — Arm GNU toolchain (arm-none-eabi-gcc), Cortex-M3 / ER8130.
# ============================================================================
set(CMAKE_SYSTEM_NAME      Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

if(NOT ARM_GCC_BIN AND DEFINED ENV{ARM_GCC_BIN})
    set(ARM_GCC_BIN "$ENV{ARM_GCC_BIN}")
endif()
if(ARM_GCC_BIN)
    string(REGEX REPLACE "[\\/]+$" "" ARM_GCC_BIN "${ARM_GCC_BIN}")
    set(_P "${ARM_GCC_BIN}/")
endif()
set(_PFX "${_P}arm-none-eabi-")

if(CMAKE_HOST_WIN32)
    set(_EXE ".exe")
endif()

set(CMAKE_C_COMPILER   "${_PFX}gcc${_EXE}")
set(CMAKE_ASM_COMPILER "${_PFX}gcc${_EXE}")
set(CMAKE_OBJCOPY      "${_PFX}objcopy${_EXE}" CACHE FILEPATH "")
set(CMAKE_SIZE         "${_PFX}size${_EXE}"    CACHE FILEPATH "")

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_EXECUTABLE_SUFFIX ".elf")

set(_CPU "-mcpu=cortex-m3 -mthumb")
# Plain char is signed, as in the Eclipse configurations: GCC on Arm makes it unsigned by
# default, which would build the same sources differently.
set(CMAKE_C_FLAGS_INIT   "${_CPU} -fsigned-char -ffunction-sections -fdata-sections")
set(CMAKE_ASM_FLAGS_INIT "${_CPU}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${_CPU} --specs=nano.specs --specs=nosys.specs -Wl,--gc-sections")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
