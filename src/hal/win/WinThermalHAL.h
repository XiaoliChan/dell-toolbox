#pragma once

#include <QElapsedTimer>

#include <memory>

#include "core/Snapshot.h"
#include "hal/HalInterfaces.h"
#include "hal/win/DellAcpiChannel.h"
#include "hal/win/WmiConnection.h"

namespace dtb::win {

// AWCC thermal WMI backend. Every constant mirrors
// tcc-g15/src/Backend/AWCCWmiWrapper.py exactly; do not "clean them up".
class WinThermalHAL : public IThermalHAL {
public:
    explicit WinThermalHAL(std::shared_ptr<WmiConnection> wmi = nullptr,
                           std::shared_ptr<DellAcpiChannel> acpi = nullptr);

    QVector<HalFanInfo> enumerateFans() override;
    int sensorTemp(SensorId id) override;
    int fanRpm(FanId id) override;
    bool setMode(ThermalMode mode) override;
    void pollPendingModeWrite() override;
    void cancelPendingModeWrite() override;
    bool hasPendingModeWrite() const override { return m_perfCursor >= 0; }
    bool setFanPercent(FanId fan, int percent) override;
    bool available() override;
    bool supportsGMode() override { return m_gMode != TriState::No; }
    std::optional<ThermalMode> readCurrentProfile() override;
    // Read-only diagnostic query of GameShiftStatus (op 0x02) for --doctor.
    int readGameShiftLatch() override;

private:
    bool startPerformanceCandidate(int cursor);
    int m_perfOrder[3] = {0, 1, 2};
    int m_perfCursor = -1;
    int m_verifiedPerfIndex = -1;
    ModeWriteProbe m_perfProbe;
    QElapsedTimer m_perfProbeTimer;
    bool applyModeByte(int modeByte);
    std::optional<int> thermalInformationOp(int op, int id);
    std::optional<int> getFanSensorsOp(int op, int fan, int index = 0);

    std::shared_ptr<WmiConnection> m_wmi; // ROOT\WMI
    std::shared_ptr<DellAcpiChannel> m_acpi; // firmware-side profile readback (DPM's channel)
    bool m_acpiReady = false;
    int m_lastProfileCode = -1; // last raw AWCC profile code (log on change)
    int m_lastDaRaw = -1; // log DA raw-value transitions (G-Mode encoding hunt)
    QVector<HalFanInfo> m_fans; // discovered once
    bool m_enumerated = false;
    // Capability caches, inherited from tcc-g15's Balanced USTT patch idea:
    // first write of a mode probes whether the machine accepts it.
    enum class TriState { Unknown, Yes, No };
    TriState m_balancedUstt = TriState::Unknown; // write 0xA0 instead of 0x97?
    TriState m_gMode = TriState::Unknown;        // G-Mode supported at all?

    static constexpr SensorId kSensorFirst = 0x01;
    static constexpr SensorId kSensorLast = 0x30;
    static constexpr FanId kFanFirst = 0x31;
    static constexpr FanId kFanLast = 0x63;
    static constexpr int kMaxDescribedFans = 16;
    // AWCC thermal profile bytes (tcc-g15 WMI-AWCC-doc.md ThermalMode enum).
    static constexpr int kModeCustom = 0x00;
    // Read-side op codes, per the Linux alienware-wmi driver:
    static constexpr int kOpSystemDescription = 0x02; // Thermal_Information: byte0=fans, byte1=sensors
    static constexpr int kOpGetResourceId = 0x03;     // Thermal_Information: resource ID at index
    static constexpr int kOpGetCurrentProfile = 0x0B; // Thermal_Information: active mode code
    static constexpr int kGameShiftGet = 0x02; // GameShiftStatus GET - read-only use only
    static constexpr int kModeQuietUstt = 0xA3;
    static constexpr int kModeCoolUstt = 0xA2;
    static constexpr int kModeBalancedLegacy = 0x97;
    static constexpr int kModeBalancedUstt = 0xA0;
    // Which performance table a firmware actually has is model-specific:
    // probed at runtime in setMode (USTT PERFORMANCE -> legacy -> USTT
    // balanced-performance), verified by the raw readback code.
    static constexpr int kModePerformanceUstt = 0xA4;
    static constexpr int kModePerformanceLegacy = 0x99;
    static constexpr int kModePerformanceAlt = 0xA1; // quiet balanced-perf table
    static constexpr int kPerfCodes[] = {kModePerformanceUstt, kModePerformanceLegacy, kModePerformanceAlt};
    static constexpr int kModeGMode = 0xAB;
};

} // namespace dtb::win
