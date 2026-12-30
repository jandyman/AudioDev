# Vendored CMSIS headers

Copied unmodified so this project builds with no dependency elsewhere in the repo.

- `device/` — STMicroelectronics cmsis-device-h7 V1.10.8 (commit 693f8f0), `Include/`: `stm32h725xx.h`, `stm32h7xx.h`, `system_stm32h7xx.h`. Apache-2.0, see `device/LICENSE.md`.
- `core/` — CMSIS Core 6.4.0 as published by STMicroelectronics (cmsis-core, commit 1f0cb46), only the files `core_cm7.h` pulls in for GCC. Apache-2.0, see `core/LICENSE.md`.

Sources: https://github.com/STMicroelectronics/cmsis-device-h7 and https://github.com/STMicroelectronics/cmsis-core
