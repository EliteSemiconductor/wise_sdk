# WISE API Examples (WISEExample)

This directory contains simple, standalone example projects for each WISE Core API module.
Each module has its own directory with dedicated subproject folders and build files (CMake+Ninja, VS Code, Eclipse, Keil MDK).

## Supported Modules

- **`gpio/`** - GPIO driver examples:
  - `gpio/gpio_basic/` - Direct API approach (`wise_gpio_set_mode`, `wise_gpio_set_direction`).
  - `gpio/gpio_cfg/` - Structured config approach (`wise_gpio_cfg`).
- **`timer/`** - General Purpose Timer (GPTMR) periodic interrupt and counter example (`wise_gptmr_api.h`).
- **`wdt/`** - Watchdog Timer configuration, start, and periodic refresh (kick) example (`wise_wdt_api.h`).
- **`uart/`** - UART configuration, bi-directional enable, transmission and byte echo example (`wise_uart_api.h`).
- **`i2c/`** - I2C Master mode configuration, blocking send/receive example (`wise_i2c_api.h`).
- **`spi/`** - SPI Master mode configuration, blocking write/read transfer example (`wise_spi_api.h`).
- **`flash/`** - Embedded Flash info query, sector erase, byte write and read example (`wise_flash_api.h`).
- **`pwm/`** - Pulse Width Modulation (PWM) frequency/duty cycle generator example (`wise_pwm_api.h`).
- **`printf/`** - Stdio `printf()` output redirection to UART0 example (`retarget.h` / `retarget.c`).
