---
name: win-smoke
description: >-
  Real-machine Windows hardware and OS-session smoke verification runbook for
  Dell G-series laptops (e.g. G3 3590). Activate this skill when the user asks
  to verify a build on real Windows hardware, triage --doctor output, or run
  pre-release physical hardware checks not covered by headless CTest.
---

# Windows Real-Machine Smoke Verification

Headless `ctest` and CI launch smoke already verify curve math, combo popup
refresh preservation, draft non-activation, unit toggling, passive monitor-only
write blocking, and clean-`PATH` EXE startup. Run only the following **physical
hardware and OS session** checks on a real Dell G-series laptop:

## 1. Elevation, Cold Start & Triage
1. Extract `dell-toolbox-windows-x64.zip` into a **clean** directory (do not
   overwrite an older folder) or run `DellToolbox-<ver>-setup.exe`.
2. Launch `dell-toolbox.exe`: confirm UAC prompt elevates cleanly, main window
   appears in `< 1 s`, and `dell-toolbox.log` (`--verbose`) contains zero error
   lines.
3. Run `dell-toolbox.exe --doctor` in an elevated console: confirm `admin: yes`,
   `thermal: PASS` (`fans: 2`), `load (PDH): PASS`, and charging backend status.

## 2. Thermal Profiles, Probing & Fan Control
1. Cycle through `Quiet`, `Cool`, `Optimized`, `Ultra Performance`, `G-Mode`,
   and `Custom` (both page radios and tray menu): verify audible fan response,
   retained Performance table (`0xA4`/`0x99`/`0xA1` without bounce-back), and
   live tray temperature updates.
2. In `Custom`, test both Easy boost sliders and Advanced curve drag (fan
   responds within `<= 2 s` after release without hunting inside the `2%`
   deadband) plus independent Custom Windows power plan selection.
3. Enable Game auto-switch (`SceneDetector`) with a test executable or GPU
   `>= 60%` load: verify entry to `G-Mode` after confirm window and return to
   the baseline profile after exit debounce.

## 3. Coexistence, Charging, Tray & Autostart
1. If AWCC is installed, start AWCC and confirm the passive monitor-only banner
   appears within `4 s` and external mode switches sync into the UI and tray.
2. Switch charging modes (including `Custom` start/stop limits) on Battery page
   and confirm BIOS persistence (`--doctor` or `cctk --PrimaryBattChargeCfg`).
3. Toggle **Start with Windows** in Settings: verify `schtasks /query /tn DellToolbox /xml`
   shows `HighestAvailable` and `StopIfGoingOnBatteries` set to `false`, and
   sign out/in to confirm tray-minimized startup.
4. Click tray **Exit**: confirm firmware returns from `Custom` to `Balanced`
   without leaving fans pinned high.
