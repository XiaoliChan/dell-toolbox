#pragma once

#include <QList>
#include <QString>
#include <QVector>

#include <functional>

#include "core/Snapshot.h"

namespace dtb {

// One candidate needs two consecutive, spaced observations. Scheduling and
// candidate selection stay in the backend; this tracks only evidence.
class ModeWriteProbe {
public:
    enum class Result { Pending, Retained, Rejected };
    void reset() { m_reads = m_matches = 0; }
    Result observe(bool matches) {
        ++m_reads;
        m_matches = matches ? m_matches + 1 : 0;
        if (m_matches >= 2)
            return Result::Retained;
        return m_reads >= 3 ? Result::Rejected : Result::Pending;
    }

private:
    int m_reads = 0;
    int m_matches = 0;
};

struct HalFanInfo {
    FanId id = 0;
    SensorId sensorId = 0;
};

// Real implementations live in src/hal/win (WMI/NVAPI/PDH/cctk); the mock
// lives in src/hal/mock. Read methods return -1 when the value is unavailable
// this cycle; bool returns mean "write accepted".
class IThermalHAL {
public:
    virtual ~IThermalHAL() = default;
    virtual QVector<HalFanInfo> enumerateFans() = 0;
    virtual int sensorTemp(SensorId id) = 0;
    virtual int fanRpm(FanId id) = 0;
    virtual bool setMode(ThermalMode mode) = 0;
    // Optional nonblocking write verification. Only the active controller may
    // poll; entering monitor-only or issuing a new request must cancel it.
    virtual void pollPendingModeWrite() {}
    virtual void cancelPendingModeWrite() {}
    virtual bool hasPendingModeWrite() const { return false; }
    virtual bool setFanPercent(FanId fan, int percent) = 0;
    virtual bool available() = 0;
    // Whether the machine accepts G-Mode (unknown until the first attempt on
    // the real backend; mocks can preset it). UI uses this for the hint banner.
    virtual bool supportsGMode() { return true; }
    // Live thermal profile as the firmware reports it right now. When present,
    // this reflects changes made in AWCC/DPM externally.
    virtual std::optional<ThermalMode> readCurrentProfile() { return std::nullopt; }
    // One-shot read-only EC GameShift latch query for --doctor (-1 on unsupported/mock).
    virtual int readGameShiftLatch() { return -1; }
};

class IBatteryHAL {
public:
    virtual ~IBatteryHAL() = default;
    virtual BatteryInfo read() = 0;
    virtual bool available() = 0;
};

class IGpuHAL {
public:
    virtual ~IGpuHAL() = default;
    virtual GpuInfo read() = 0;
    virtual bool setPowerLimitW(int watts) = 0;
    virtual bool available() = 0;
};

class ILoadHAL {
public:
    virtual ~ILoadHAL() = default;
    virtual int cpuLoadPercent() = 0;
    virtual QString foregroundProcess() = 0;
};

class IChargeThresholdHAL {
public:
    struct Mode {
        QString name;      // shown in the UI
        QString cctkValue; // value passed to cctk --PrimaryBattChargeCfg
    };
    virtual ~IChargeThresholdHAL() = default;
    virtual QList<Mode> modes() = 0;
    virtual QString currentMode() = 0;
    virtual bool setMode(const QString& cctkValue) = 0;
    virtual bool available() = 0;
    // Backend identity for the UI ("dell-acpi (...)", "cctk", "mock").
    virtual QString sourceName() const { return QStringLiteral("mock"); }
    virtual QString unavailableReason() const { return {}; }
};

struct HalSet {
    IThermalHAL* thermal = nullptr;
    IBatteryHAL* battery = nullptr;
    IGpuHAL* gpu = nullptr;
    ILoadHAL* load = nullptr;
    IChargeThresholdHAL* charge = nullptr;
    QString systemModel;
    std::function<bool()> isConflictingAppRunning;
};

// Matches official Alienware Command Center 5.x (AWCC.exe, AWCCService.exe,
// AWCCScheduler.exe) and 6.x (AWCC.Background.Server.exe, AWCC.Service.exe,
// AWCCServiceController.exe, Alienware*.exe) resident executables.
inline bool isAwccProcessName(const QString& processName) {
    const QString lower = processName.trimmed().toLower();
    return lower.startsWith(QLatin1String("awcc"))
           || lower.startsWith(QLatin1String("alienware"));
}

} // namespace dtb
