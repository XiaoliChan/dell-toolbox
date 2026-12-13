#pragma once

#include <QHash>
#include <QString>
#include <QVector>

#include <optional>

namespace dtb {

using FanId = int;    // AWCC fan ids: 0x31-0x63 (0x33 = CPU, 0x32 = GPU on G3 3590)
using SensorId = int; // AWCC sensor ids: 0x01-0x30 (0x01 = CPU, 0x06 = GPU on G3 3590)

// AWCC thermal profiles (tcc-g15 WMI doc): USTT variants are what AWCC shows
// on G-series (Quiet/Cool/Balanced/Performance); GMode exists on G-series with GameShift.
enum class ThermalMode { Quiet, Cool, Balanced, Performance, GMode, Custom };

struct SensorReading {
    SensorId id = 0;
    int tempC = -1;
    bool valid() const { return tempC >= 0; }
};

struct FanReading {
    FanId id = 0;
    int rpm = -1;
    bool valid() const { return rpm >= 0; }
};

struct GpuInfo {
    int utilPercent = 0;
    int powerW = 0;
    int tempC = -1;
};

// All capacity values in mWh, voltage in mV, rate in mW; -1/empty = unknown.
// Mirrors root\WMI MSBatteryClass plus derived health.
struct BatteryInfo {
    bool present = false;
    bool acOnline = false;
    bool charging = false;
    int percent = -1;
    int healthPercent = -1;
    int cycleCount = -1;
    int designCapacityMWh = -1;
    int fullChargeCapacityMWh = -1;
    int remainingCapacityMWh = -1;
    int voltageMV = -1;
    int rateMW = 0;
    QString deviceName;
    QString vendor;
    QString serial;
    QString chemistry;
};

// One full sample of the machine, taken once per control tick.
// Convention for G3 3590 (two fans): sensors[0] = CPU, sensors[1] = GPU.
struct SystemSnapshot {
    qint64 tsMs = 0;
    QVector<SensorReading> sensors;
    QVector<FanReading> fans;
    int cpuLoadPercent = 0;
    GpuInfo gpu;
    BatteryInfo battery;
    QString foregroundProcess; // lowercased, path stripped

    std::optional<int> tempOf(SensorId id) const {
        for (const auto& s : sensors)
            if (s.id == id && s.valid())
                return s.tempC;
        return std::nullopt;
    }
};

// Hardware targets computed for the current control tick.
struct ControlTargets {
    std::optional<ThermalMode> mode;
    QHash<FanId, int> fanPercent;
};

} // namespace dtb
