# Dell Toolbox（简体中文）

> 本文档是 [README.md](README.md) 的简体中文版本。

面向戴尔 G 系列笔记本的开源控制中心：散热方案、实时状态监控、风扇控制、充电模式与
Windows 电源计划。它是 Alienware Command Center（AWCC）与 Dell Power Manager 的
免费替代方案，直接对接戴尔原厂固件接口，且不含任何遥测。**不强制安装**戴尔服务或
Dell Command | Configure：充电功能会依次尝试可用的 DPM 服务、Dell ACPI-WMI 与
CCTK 备用通道。

主要目标机型：**Dell G3 3590**（i5-9300H / i7-9750H + GTX 1650/1660 Ti）。
其他支持 AWCC 的戴尔 G 系列 / Alienware 机型通常也可用，请先用
`dell-toolbox.exe --doctor` 检查（已在 Dell G15 5520 上实测通过）。

## 功能

**散热**
- 固件预设方案：静音 / 清凉 / 优化（平衡）/ 极速性能 / G 模式，通过原生 AWCC WMI
  接口下发（硬件支持情况因机型而异）。"自定义"会先切到手动风扇固件模式，再由本程序
  按风扇曲线与最低转速进行控制，它**不是**又一个出厂预设；硬件是否接受、风扇实际响应
  需要在目标机器上确认。
- 实时方案监控：在 AWCC 或 Dell Power Manager 中切换的方案（含 G 模式）会经防抖回读
  后被识别，并同步显示在界面与托盘。
- 风扇曲线：各模式的只读参考曲线；"自定义"下提供简易模式（每个风扇的最低转速）与
  高级模式（温度/转速曲线编辑器），支持恢复默认。
- Windows 电源计划随散热方案联动（可关闭）：

| 使用场景 | 散热方案 | Windows 电源计划 |
|---|---|---|
| 游戏 / 满功耗 | G 模式 | 高性能 |
| 长时间重负载 | 极速性能 | 高性能 |
| 日常使用 | 优化（平衡） | 平衡 |
| 安静 / 清凉 | 静音 或 清凉 | 平衡 |

**性能**
- 切换 Windows 电源计划（powercfg）。
- 具名的功耗限制**草稿**（新建 / 重命名 / 删除 / 保存）。CPU PL1/PL2 与 GPU 功耗限制
  的写入**尚未实现**：保存不会激活硬件配置，也不会覆盖散热控制。散热页的自定义风扇
  控制是独立功能，仍可正常使用。

**电池**
- 充电模式（自适应 / 标准 / 快速充电 / 优先使用交流电 / 自定义，含起止阈值），
  通过 Dell ACPI-WMI 通道下发——与 Dell Power Manager 服务使用的通道相同。
- 完整电池信息：健康状况、循环次数、设计容量 / 满充容量 / 剩余容量、电压、实时功率流向。

**通用**
- 与 AWCC / Dell Power Manager 共存：检测到 AWCC 进程时自动切换为只读监控模式，
  AWCC 退出后自动恢复控制；Dell Power Manager 共用按需 ACPI-WMI 通道，外部方案变更
  会经防抖回读后采纳。
- 托盘图标显示实时 CPU/GPU 温度，方案单选项与界面同步，并提供变更通知。
- `--doctor` 硬件自检：管理员权限检查、各项戴尔接口、当前散热方案与充电模式回读。

## 简体中文界面

界面语言由 Qt 原生国际化机制（`tr()` / `QTranslator` / `.ts` / `.qm`）实现，语言资源
编译进可执行文件，不依赖外部语言包：

- **默认跟随 Windows 显示语言**：系统为中文时使用简体中文，其他语言使用英文；
- 可在「设置 → 界面语言」中手动选择 **跟随系统 / 简体中文 / English**，切换立即生效，
  选择保存在 `dell-toolbox.ini` 的 `[dtb] language` 中，重启后保持；
- 英文界面完整保留（英文即源语言，无词库也可用）；
- 硬件标识符、WMI 参数、内部配置键名与协议字段（如 `AWCC WMI`、`dell-acpi (bfn-wmi)`、
  `CPU PL1/PL2`、设备型号与序列号）保持原样，不做翻译。

维护翻译：

```
# 提取/更新可翻译字符串（Qt 安装目录下的 lupdate）
lupdate src -ts i18n/dell-toolbox_zh_CN.ts -no-obsolete -locations none
# 构建时由 qt_add_translations 自动调用 lrelease，并嵌入 :/i18n/
```

安装程序的简体中文界面由 `res/ChineseSimplified.isl` 提供（Inno Setup 官方语言文件）。

## 下载

从 [Releases](https://github.com/XiaoliChan/dell-toolbox/releases) 获取便携版 zip 或
可选的 Windows x64 安装程序：运行 `dell-toolbox.exe` 并允许管理员权限提示。
便携版的配置与日志保存在 exe 同级目录（升级时建议解压到全新文件夹）。

## 构建

正式产物面向 Windows（MSVC + Qt 6.8，不需要 Qt Charts）：

```
cmake -B build -DDTB_HAL=win
cmake --build build --config Release
ctest --test-dir build -C Release
```

Linux 仅作为可选的 mock 开发/测试环境，不是发布的 Linux 客户端：

```
cmake -B build -DDTB_HAL=mock
cmake --build build
ctest --test-dir build
```

## 文档

- [`docs/hardware-protocol.md`](docs/hardware-protocol.md) - 已验证的 AWCC WMI 散热
  opcode、戴尔 ACPI-WMI（"DA"）二进制通道（`BFn`/`BDat` 与 DPM COM+ 传输）、共存规则，
  以及未来 CPU 超频/功耗限制的安全约束。

## 许可证

GPLv3 - 见 [LICENSE](LICENSE)。
