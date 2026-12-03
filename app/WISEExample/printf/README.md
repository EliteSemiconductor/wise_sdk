# WISE Printf Redirection Example

Example demonstrating redirecting C standard printf output to UART0.

## Features
- Pure WISE Core API only (zero middleware).
- Target: `er8131p9` configuration only.
- Radio Library: Links `wise_core_v2/prebuilt_libs/libWISERadioLib_er8131p9.a`.

## Build Systems
- **CMake + Ninja**: see `cmake/setup_powershell.txt`
- **VS Code**: open `app/WISEExample/printf` in VS Code, press `Ctrl+Shift+B` to build
- **Eclipse**: import `eclipse/` into Eclipse workspace (configuration: `er8131p9`)
- **Keil MDK**: open `keil/printf_example.uvprojx`
