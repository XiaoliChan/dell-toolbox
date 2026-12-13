# Dell Firmware & Coexistence Protocol Reference

Verified protocol notes and hardware safety rails for Dell G-series laptops
(validated on Dell G3 3590).

## 1. AWCC WMI Thermal Interface (`root\WMI`, `AWCCWmiMethodFunction`)

Arguments pack into a single 32-bit integer: `op | (id << 8) | (arg << 16)`.
Firmware may expose multiple WMI instances; callers must iterate all instances
until a call returns a valid result (`!= -1` / `0xFFFFFFFF`) and ignore the
synthetic `ReturnValue` out-property when another `[out]` property is present.

- **Discovery & Telemetry (`Thermal_Information`)**:
  - `op = 0x02, arg = 0`: system description (`byte0` = fan count, `byte1` = sensor count); `op = 0x03, id = idx`: indexed resource ID (`0..fan_count-1` are fan IDs). Preferred over scanning `0x31..0x63` to minimize logon EC burst, with `0x31..0x63` scan as fallback.
  - Sensor IDs reside in `0x01..0x30`; fan IDs reside in `0x31..0x63`.
  - `op = 0x04`: read temperature (`°C`); `op = 0x05`: read fan speed (`RPM`).
  - `op = 0x0B, arg = 0`: **authoritative active profile readback** (`0x00`
    Custom/Manual, `0x96`/`0xA3` Quiet, `0x97`/`0xA0` Balanced,
    `0x98`/`0x99`/`0xA1`/`0xA4` Performance, `0xA2` Cool, `0xAB` G-Mode).
- **Mode & Fan Control (`Thermal_Control`)**:
  - `op = 0x01`: activate mode byte directly (including `0xAB` to enter G-Mode
    and any non-`0xAB` mode byte to leave G-Mode).
  - **Runtime retention probing (`ModeWriteProbe`)**: Firmware variants accept
    different Balanced (`0xA0` USTT vs `0x97` legacy) and Performance
    (`0xA4` vs `0x99` vs `0xA1`) table bytes, sometimes returning `0` before
    bouncing back a tick later. Non-blocking cross-tick readback (`>= 500 ms`,
    2 consecutive matches to lock, 3 mismatches to advance) verifies retention
    without blocking the UI thread.
  - `op = 0x02`: manual fan speed override `((percent & 0xFF) << 16) | ((fanId & 0xFF) << 8) | 0x02`,
    valid only after entering `0x00` (Custom) mode. Throttle writes with a `2%`
    deadband and `>= 1000 ms` minimum interval to avoid EC stalls.
- **GameShift Latch Prohibition (`GameShiftStatus`, WMI method 37 / `0x25`)**:
  - **NEVER invoke `GameShiftStatus` in the 1 Hz control loop or mode-write path.**
  - On G3 3590 firmware, `op = 0x01` latches the EC into `0xAB` (G-Mode) while
    `op = 0x00` fails to clear the latch, causing EC phantom bounce back to
    `0xAB` seconds after any mode switch. `op = 0x02` is permitted strictly for
    one-shot read-only `--doctor` diagnostics.

## 2. Dell ACPI-WMI ("DA") Binary Channel (`BFn` / `BDat` & DPM Service)

Dell Power Manager communicates with BIOS via binary `DSCI` packets over either:
1. **DPM COM+ Local Server** (`ComponentService` / `DpmServiceClient`, preferred
   when Dell Power Manager Service is installed), or
2. **Direct WMI `BFn.DoBFn`** (`root\wmi`, exact instance `ACPI\PNP0C14\0_0`),
   with `CCTK` (`cctk.exe --PrimaryBattChargeCfg`) as an external fallback when
   neither transport responds.

- **Packet safety**: Buffer sizes vary by machine (`QDATA` or probed size).
  Charging `GET` templates require `44` header bytes + `36` `"DSCI"` payload
  bytes; **always reject `m_bufferLength < 80`** before writing template bytes.
- **Charging (`Class = 8`)**: `Selector = 19` (`GET`) / `Selector = 18` (`SET`).
  Modes: `1` Standard, `2` Express, `3` Primarily AC, `4` Adaptive, `5` Custom
  (`start` in `[50, 95]`, `stop` in `[55, 100]`, `stop - start >= 5`).
- **USTT Thermal Fallback (`Class = 17, Selector = 19`)**: `cbArg1 = 0` reads
  supported USTT mask (`cbRes2` low byte) and active 4-mode state (`cbRes3` low
  byte: `1` Balanced, `2` Cool, `4` Quiet, `8` Performance; cannot represent
  G-Mode `0xAB`). Used only as a readback fallback if WMI `op 0x0B` fails.

## 3. Coexistence Rules (AWCC vs. Dell Power Manager)

- **AWCC (`awcc*.exe` / `alienware*`)**: Runs an active ~1 Hz thermal loop that
  overwrites external WMI thermal writes. While AWCC processes are detected,
  `Controller` enters `passive` monitor-only mode (zero WMI/plan/charge writes)
  unless the user explicitly enables `forceControl`.
- **Dell Power Manager**: Performs on-demand writes only (no 1 Hz fan loop).
  Dell Toolbox remains active and adopts external profile changes after a 5 s
  post-write grace window and 3-tick readback debounce (`Custom` mode is exempt
  from auto-adoption because BIOS does not store application fan curves).

## 4. CPU OC & Power-Limit Safety Rails (Future Implementation Contract)

In v1, Performance page PL1/PL2 profiles are **saved drafts only** (no hardware
writes). Dell routes BIOS OC state negotiation through AWCC WMI methods 13/14/15
(`DomOCBiosSupportAPI`: `13` `ReturnOverclockingReport`, `14`
`SetOCUIBIOSControl`, `15` `ClearOCFailSafeFlag`) while actual CPU PL1/PL2
execution in AWCC 5.x goes through Intel XTU local service (`ControlId` `48` =
PL1, `47` = PL2).

Any future hardware power-limit implementation **MUST** enforce all five rails:
1. **Failsafe pre-check**: Read WMI method 13 first and require `failsafe`
   (`byte2`) `== 0`; refuse writes and notify the user if tripped.
2. **Hard clamping**: Enforce `PL2 >= PL1` and clamp within model-validated
   `DataConfig.occ` / conservative `[default - 20 W, default + 10 W]` bounds.
3. **Step-and-verify**: Apply one limit at a time, read back to verify, and
   roll back immediately on mismatch.
4. **AWCC passive lock**: Never write OC / power limits while in `passive` mode.
5. **Power-loss recovery**: Surface BIOS OC failsafe status (`method 13 byte2`)
   after abnormal reboot and allow clearing via method 15 only on user reset.
