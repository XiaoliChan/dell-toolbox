# Dell Toolbox Workspace Rules

## Platform & Architecture Boundaries
- **Release target**: Windows x64 (`DTB_HAL=win`, MSVC + Qt 6) is the sole shipped product. Linux (`DTB_HAL=mock`) is a build and CTest verification harness only.
- **Strict one-way layering**:
  - `dtb_core` (`src/core/`) depends only on `Qt6::Core` and `src/hal/HalInterfaces.h`. Never include `src/ui/*`, `src/hal/win/*`, or `<windows.h>` from `src/core/`.
  - `dtb_ui` (`src/ui/`) communicates through `Controller`, `ConfigStore`, and `HalInterfaces.h`. Never include `src/hal/win/*` directly from `src/ui/`.
- **Single source of truth for version**: `project(dell-toolbox VERSION X.Y.Z)` in `CMakeLists.txt` drives generated `AppInfo.h` and `app.rc` metadata. Do not hardcode version strings elsewhere.

## Hardware, Privilege & Memory Safety Redlines
- **GameShift EC latch ban**: Never call AWCC WMI `GameShiftStatus` (method 37 / `0x25`) in the 1 Hz loop or mode-write path (`op 0x01` permanently latches EC to `0xAB` on G3 3590; `op 0x02` is read-only `--doctor` diagnostics only). Switch thermal modes exclusively via `Thermal_Control` `op 0x01` mode bytes.
- **Thermal fail-safe**: Invalid fan curves (`!FanCurve::valid()`) or missing sensor readings (`std::nullopt` / `< 0`) in `Custom` mode must always fall back to `100%` fan speed—never `0%`.
- **ACPI/COM/Win32 memory & privilege safety**:
  - Reject Dell ACPI `DA` buffers with `m_bufferLength < 80` before writing 44-byte header + 36-byte `"DSCI"` templates.
  - Use `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)` for all dynamic DLL loads (`nvapi64.dll`, `nvml.dll`) because the portable binary runs elevated (`requireAdministrator`).
  - Preserve `res/autostart-task.xml` UTF-16LE BOM + HTML-escaped path import (`HighestAvailable`, `StopIfGoingOnBatteries=false`, `ExecutionTimeLimit=PT0S`).
  - Yield hardware control (`Controller::setPassive(true)`) whenever AWCC processes are running unless `forceControl` is explicitly enabled.

## On-Demand Skills
- Firmware opcodes, DA packet layout, and OC safety rails: `.agents/skills/dell-hardware/SKILL.md`
- Real-machine Windows verification procedure: `.agents/skills/win-smoke/SKILL.md`
- Semantic versioning and tag-triggered release runbook: `.agents/skills/release/SKILL.md`
