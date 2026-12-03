# WISE GPIO Examples

This directory contains standalone, pure WISE Core API examples for the GPIO driver on ESMT ER8130 series SoCs.

## Subprojects

1. **`gpio_basic/`**
   - Configures GPIO pins using direct individual APIs: `wise_gpio_set_mode()` and `wise_gpio_set_direction()`.
   - Toggles Output pin (Pin 2) and reads Input pin (Pin 3).
   - Zero middleware dependencies, no `printf`/stdio.
   - Contains its own `cmake/`, `eclipse/`, `keil/`, and `.vscode/` project files.

2. **`gpio_cfg/`**
   - Configures GPIO pins using structured configuration: `WISE_GPIO_CFG_T` and `wise_gpio_cfg()`.
   - Toggles Output pin (Pin 2) and reads Input pin (Pin 3).
   - Zero middleware dependencies, no `printf`/stdio.
   - Contains its own `cmake/`, `eclipse/`, `keil/`, and `.vscode/` project files.
