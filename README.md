# Dell Toolbox

Open-source control center for Dell G-series laptops: thermal profiles, live
mode monitoring, fan control, charging modes and Windows power plans. A free
replacement for Alienware Command Center (AWCC) and Dell Power Manager, built
on native Dell firmware interfaces, with no telemetry. Dell services and Dell
Command | Configure are not mandatory: charging uses the available DPM service,
Dell ACPI-WMI, or CCTK fallback transport.

Primary target: **Dell G3 3590** (i5-9300H / i7-9750H + GTX 1650/1660 Ti).
Other AWCC-capable Dell G / Alienware machines likely work - check with
`dell-toolbox.exe --doctor`.

## Features

**Thermal**
- Firmware profiles: Quiet / Cool / Optimized (Balanced) / Ultra Performance /
  G-Mode through the native AWCC WMI interface (hardware support varies).
  Custom first selects manual fan firmware mode, then applies application-controlled
  fan curves/minimum speeds; it is not another factory-tuned preset. Hardware
  acceptance and fan response must be checked on the target machine.
- Live profile monitoring: a mode set in AWCC or Dell Power Manager is picked
  up after debounced readback (G-Mode included) and shown in the app and tray
- Fan curves: read-only reference curves per mode, plus Custom with Easy
  (per-fan minimum speed) and Advanced (temperature/fan curve editor) styles,
  with reset to defaults
- Windows power plan follows the thermal profile (toggleable):

| Scenario | Thermal profile | Windows plan |
|---|---|---|
| Gaming / full power | G-Mode | High Performance |
| Sustained heavy load | Ultra Performance | High Performance |
| Everyday use | Optimized | Balanced |
| Quiet / cool | Quiet or Cool | Balanced |

**Performance**
- Windows power plan switching (powercfg)
- Named power-limit **drafts** (New / Rename / Delete / Save). CPU PL1/PL2
  and GPU power-limit writes are not implemented: saving does not activate a
  hardware profile or override thermal control. Thermal Custom fan control
  is separate and remains functional.

**Battery**
- Charging modes (Adaptive / Standard / Express / Primarily AC / Custom with
  start-stop limits) through the Dell ACPI-WMI channel - the same path Dell
  Power Manager's service uses
- Full battery information: health, cycle count, design / full-charge /
  remaining capacity, voltage, live power flow

**Everywhere**
- Coexists with AWCC / Dell Power Manager: when AWCC processes run, the app
  automatically switches to passive monitor-only mode and resumes control when
  AWCC exits; Dell Power Manager shares the on-demand ACPI-WMI channel and
  external profile changes are adopted after debounced readback
- Tray icon with live CPU/GPU temperatures, synced profile radios and
  change notifications
- `--doctor` hardware triage: administrator check, every Dell interface,
  live thermal profile and charging mode readback

## Download

Portable zip or optional Windows x64 installer from
[Releases](https://github.com/XiaoliChan/dell-toolbox/releases): run
`dell-toolbox.exe` and accept the administrator prompt. For the portable zip,
settings and logs live next to the executable (extract into a clean folder when
upgrading).

## Building

The released product targets Windows only (MSVC + Qt 6.8, Qt Charts not required):

```
cmake -B build -DDTB_HAL=win
cmake --build build --config Release
ctest --test-dir build -C Release
```

Linux is an optional mock development/test harness, not a released Linux client.
It builds the core and UI with a scripted mock HAL; real Windows backends compile
in Windows CI:

```
cmake -B build -DDTB_HAL=mock
cmake --build build
ctest --test-dir build
```

## Documentation

- [`docs/hardware-protocol.md`](docs/hardware-protocol.md) - verified AWCC WMI
  thermal opcodes, Dell ACPI-WMI ("DA") binary channel (`BFn`/`BDat` and DPM
  COM+ transport), coexistence rules, and future CPU OC/power-limit safety rails.

## License

GPLv3 - see [LICENSE](LICENSE).
