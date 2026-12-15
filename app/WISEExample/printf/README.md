# WISE Printf Redirection Example

Example demonstrating redirecting C standard printf output to UART0.

## Features
- Pure WISE Core API only (zero middleware).
- Target: `er8131p9` configuration only.
- Platform Library: links `wise_core_v3/prebuilt_libs/libWISEPlatformLib_er8131p9.a` (drivers
  and radio) and compiles only `wise_core_v3/arm_core/cm3/startup_cm3.c` of the core.

## Build Systems
- **CMake + Ninja**: see `cmake/setup_powershell.txt`
- **VS Code**: open `app/WISEExample/printf` in VS Code, press `Ctrl+Shift+B` to build
- **Eclipse**: import `eclipse/` into Eclipse workspace (configuration: `er8131p9`)
- **Keil MDK**: open `keil/printf_example.uvprojx`
