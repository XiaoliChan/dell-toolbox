# Changelog

## v1.1.4 — 2026-12-13

### Changes

- Detect AWCC 6.x resident services (`AWCC.Background.Server.exe`, `AWCC.Service.exe`, `AWCCServiceController.exe`) for passive coexistence, add a 10-second logon autostart delay, and switch startup fan discovery to AWCC system-description queries (`op 0x02`/`0x03`) with fallback scan (`0d7e7dd`)
- Restore Balanced thermal mode on exit, serialize `powercfg` calls, fix game-scene and passive-mode synchronization, and skip blocking `cctk` polling in the 1 Hz loop (`2846a91`)
- Harden Win32 HAL reliability: replace infinite WMI waits with 5 s timeouts, improve Dell ACPI/DPM channel probing, add battery cycle-count and NVML/NVAPI recovery retries, preserve CLI stdout/stderr redirection, and add a single-instance guard (`2846a91`)
- Fix Dashboard, Thermal, Battery, and tray UI synchronization, QSettings comma-list parsing, and idempotent autostart task removal (`2846a91`)

### Downloads

Use the portable ZIP or the optional Windows x64 installer. Administrator access is required.

## v1.1.3 — 2026-10-17

### Changes

- Fix Windows PDH counter status headers and strengthen release packaging gates (`d95f5f5`)
- Fix thermal control, hardware ABI and UI regressions; gate releases on Windows tests (`7ab5f2f`)

### Downloads

Use the portable ZIP or the optional Windows x64 installer. Administrator access is required.


