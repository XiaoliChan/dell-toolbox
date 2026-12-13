---
name: dell-hardware
description: >-
  Reference guide for Dell AWCC WMI thermal opcodes, Dell ACPI-WMI (DA) binary
  packets, DPM COM+ transport, AWCC coexistence, and CPU OC/power-limit safety
  rails. Activate this skill when modifying src/hal/win/, debugging hardware
  readback or fan/charge control, or planning CPU/GPU power-limit features.
---

# Dell Firmware & HAL Protocol Skill

Before editing `src/hal/win/*`, `ModeWriteProbe`, or thermal/charging control
paths in `Controller`, read [docs/hardware-protocol.md](../../../docs/hardware-protocol.md)
in full.

## Mandatory Pre-Edit Checks

1. **Thermal writes & probing**:
   - Mode activation uses `Thermal_Control` (`op 0x01`) mode bytes only.
   - Never call `GameShiftStatus` (`0x25`) in periodic loops or write paths.
   - Keep `ModeWriteProbe` cross-tick verification non-blocking (`>= 500 ms`
     between checks; never `Sleep()` on the UI/controller thread).
   - Keep fan writes bounded to `[0, 100]` and gated behind confirmed `Custom`
     (`0x00`) mode activation.
2. **Dell ACPI (`DA`) & Charging**:
   - Preserve `m_bufferLength >= 80` bounds check prior to writing `"DSCI"`
     payload templates.
   - Match `ACPI\PNP0C14\0_0` exactly for `BFn.DoBFn` and verify `SAFEARRAY`
     dimensions/bounds on all COM/WMI outputs.
   - Enforce Custom charge limits `50 <= start <= 95`, `start + 5 <= stop <= 100`.
3. **NVAPI & Win32 ABI**:
   - Keep `NvApiTypes.h` free of `<windows.h>` so `test_hal_contracts` verifies
     struct sizes (`68` / `72` bytes) across toolchains.
   - Load driver DLLs strictly with `LOAD_LIBRARY_SEARCH_SYSTEM32`.
