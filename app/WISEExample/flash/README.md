# WISE Flash Example

Simplest Flash example using WISE Core APIs only (zero middleware).

## Features
- Pure WISE Core API only (zero middleware).
- Every 2 s it erases the sector at `0x3E000`, writes one byte and reads it back. The sector lies in the
  AppLoader application partition, past the largest application (`0x2E000` bytes) and before the partition
  header, so the file system, user data and firmware update areas are not touched.
- Target: `er8131p9` configuration only.
- Platform Library: links `wise_core_v3/prebuilt_libs/libWISEPlatformLib_er8131p9.a` (drivers
  and radio) and compiles only `wise_core_v3/arm_core/cm3/startup_cm3.c` of the core.

## Build Systems
- **CMake + Ninja**: see `cmake/setup_powershell.txt`
- **VS Code**: open `app/WISEExample/flash` in VS Code, press `Ctrl+Shift+B` to build
- **Eclipse**: import `eclipse/` into Eclipse workspace (configuration: `er8131p9`)
- **Keil MDK**: open `keil/flash_example.uvprojx`
