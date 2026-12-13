#include "hal/win/WinThermalHAL.h"

#include "core/Logger.h"

namespace dtb::win {

namespace {
// Full AWCC profile-code table, exactly the enum awcc_thermal_profile of the
// Linux alienware-wmi driver (the community reference for this firmware
// interface), bucketed into our six UI modes. Custom is the manual firmware
// profile; the controller decides whether local fan curves may be applied.
std::optional<ThermalMode> modeFromProfileCode(int code) {
    switch (code) {
    case 0x00:
        return ThermalMode::Custom;
    case 0x96:
        return ThermalMode::Quiet; // legacy quiet
    case 0x97:
        return ThermalMode::Balanced; // legacy balanced
    case 0x98: // legacy balanced-performance
    case 0x99: // legacy performance
        return ThermalMode::Performance;
    case 0xA0:
        return ThermalMode::Balanced; // USTT balanced
    case 0xA1:
        return ThermalMode::Performance; // USTT balanced-performance
    case 0xA2:
        return ThermalMode::Cool; // USTT cool
    case 0xA3:
        return ThermalMode::Quiet; // USTT quiet
    case 0xA4:
        return ThermalMode::Performance; // USTT performance
    case 0xA5:
        return ThermalMode::Quiet; // USTT low power
    case 0xAB:
        return ThermalMode::GMode; // G-Mode
    default:
        return std::nullopt;
    }
}
} // namespace

WinThermalHAL::WinThermalHAL(std::shared_ptr<WmiConnection> wmi,
                             std::shared_ptr<DellAcpiChannel> acpi)
    : m_wmi(wmi ? std::move(wmi) : std::make_shared<WmiConnection>(L"ROOT\\WMI")),
      m_acpi(acpi ? std::move(acpi) : std::make_shared<DellAcpiChannel>(m_wmi)) {
    // The DA channel is optional (machines without it keep everything except
    // DA fallback readback).
    m_acpi->initialize();
    m_acpiReady = m_acpi->valid();
}

std::optional<ThermalMode> WinThermalHAL::readCurrentProfile() {
    // 1) AWCC native read of the active profile: Thermal_Information op 0x0B,
    //    arg 0 - the same call the Linux alienware-wmi driver uses for
    //    platform_profile_get. This is the only read path that sees G-Mode
    //    (0xAB) set from AWCC. Firmware failure value is 0xFFFFFFFF.
    if (const auto v = thermalInformationOp(kOpGetCurrentProfile, 0); v && *v != -1) {
        if (const auto mode = modeFromProfileCode(*v & 0xFF)) {
            if (*v != m_lastProfileCode) {
                dtbLog(info) << "AWCC current profile code: 0x" << Qt::hex << *v;
                m_lastProfileCode = *v;
            }
            return mode;
        }
    }
    // NOTE: the GameShiftStatus fallback that lived here is gone. The latch
    // bit sticks at 1 once engaged (our earlier builds' op 0x01), and during
    // a transient op-0x0B failure this read reported G-Mode while the real
    // mode was Balanced - the app then adopted G-Mode off its own stuck
    // latch: the phantom bounce. The 1 Hz loop must never touch method 37;
    // --gshift / --doctor expose it for diagnosis and recovery only.
    // 3) Dell ACPI "DA" channel fallback. It cannot express G-Mode (values
    //    0-8 only) but covers the four USTT modes when AWCC WMI read fails.
    if (!m_acpiReady)
        return std::nullopt;
    DellAcpiChannel::UsttModes modes;
    if (!m_acpi->getUsttModes(modes) || modes.error != 0)
        return std::nullopt;
    // Log raw transitions once: keeps teaching us what the DA side reports.
    if (modes.current != m_lastDaRaw) {
        dtbLog(info) << "DA current thermal mode byte:" << modes.current << "supported:0x"
                     << Qt::hex << modes.supported;
        m_lastDaRaw = modes.current;
    }
    switch (modes.current) {
    case 1:
        return ThermalMode::Balanced;
    case 2:
        return ThermalMode::Cool;
    case 4:
        return ThermalMode::Quiet;
    case 8:
        return ThermalMode::Performance;
    default:
        return std::nullopt; // 0 or vendor-specific states (e.g. G-Mode) are
                             // not representable on the DA side
    }
}

bool WinThermalHAL::available() { return m_wmi->valid(); }

std::optional<int> WinThermalHAL::thermalInformationOp(int op, int id) {
    return m_wmi->callInstanceMethod(L"AWCCWmiMethodFunction", L"Thermal_Information", ((id & 0xFF) << 8) | op);
}

std::optional<int> WinThermalHAL::getFanSensorsOp(int op, int fan, int index) {
    return m_wmi->callInstanceMethod(L"AWCCWmiMethodFunction", L"GetFanSensors",
                                     ((index & 0xFF) << 16) | ((fan & 0xFF) << 8) | op);
}

QVector<HalFanInfo> WinThermalHAL::enumerateFans() {
    if (m_enumerated)
        return m_fans;
    m_enumerated = true;
    if (!m_wmi->valid())
        return m_fans;

    auto appendFanIfValid = [this](FanId fan) {
        if (fan < kFanFirst || fan > kFanLast)
            return;
        for (const HalFanInfo& existing : m_fans)
            if (existing.id == fan)
                return;
        const auto count = getFanSensorsOp(1, fan); // GetFanRelatedSensorsCountById
        if (!count || *count <= 0)
            return;
        const auto sensor = getFanSensorsOp(2, fan, 0); // first related sensor id
        if (sensor && *sensor >= kSensorFirst && *sensor <= kSensorLast)
            m_fans.append({fan, *sensor});
    };

    // Prefer AWCC system-description discovery (op 0x02 fan count + op 0x03
    // indexed resource IDs) to avoid bursting 51 EC/WMI queries across
    // 0x31..0x63 on startup.
    if (const auto desc = thermalInformationOp(kOpSystemDescription, 0); desc && *desc != -1) {
        const int fanCount = *desc & 0xFF;
        if (fanCount > 0 && fanCount <= kMaxDescribedFans) {
            for (int i = 0; i < fanCount; ++i) {
                const auto rawId = thermalInformationOp(kOpGetResourceId, i);
                if (rawId && *rawId != -1)
                    appendFanIfValid(static_cast<FanId>(*rawId & 0xFF));
            }
            if (!m_fans.isEmpty()) {
                dtbLog(info) << "AWCC enumerated" << m_fans.size() << "fan(s) via system description";
                return m_fans;
            }
        }
    }

    // Fallback for firmware that omits op 0x02/0x03 or reports non-standard IDs.
    for (FanId fan = kFanFirst; fan <= kFanLast; ++fan)
        appendFanIfValid(fan);
    return m_fans;
}

int WinThermalHAL::sensorTemp(SensorId id) {
    if (id < kSensorFirst || id > kSensorLast)
        return -1;
    const auto t = thermalInformationOp(4, id); // GetSensorTemperature
    return t.value_or(-1);
}

int WinThermalHAL::fanRpm(FanId id) {
    if (id < kFanFirst || id > kFanLast)
        return -1;
    const auto rpm = thermalInformationOp(5, id); // GetFanRPM
    return rpm.value_or(-1);
}

bool WinThermalHAL::applyModeByte(int modeByte) {
    const auto res = m_wmi->callInstanceMethod(L"AWCCWmiMethodFunction", L"Thermal_Control",
                                               ((modeByte & 0xFF) << 8) | 1);
    const bool ok = res && *res == 0;
    dtbLog(info) << "Thermal_Control mode 0x" << Qt::hex << modeByte << " -> " << (res ? *res : -1)
                 << (ok ? " (ok)" : " (REJECTED)");
    return ok;
}

bool WinThermalHAL::setMode(ThermalMode mode) {
    cancelPendingModeWrite();
    if (!m_wmi->valid())
        return false;

    // Plain mode writes only - tcc-g15 semantics, real-machine proven: this
    // G3 3590 switches Balanced <-> G-Mode by writing the profile byte and
    // nothing else. GameShiftStatus in the WRITE path actively hurts here:
    // op 0x01 engages a latch that op 0x00 does not release on this
    // firmware, and the stuck latch made the EC re-assert 0xAB over every
    // later mode write (the bounce-back bug). GameShiftStatus stays
    // read-only (op 0x02, explicit diagnostics only).

    // Balanced has a legacy (0x97) and a USTT (0xA0) encoding; probe USTT once
    // and remember which the machine accepts (tcc-g15 semantics).
    if (mode == ThermalMode::Balanced) {
        if (m_balancedUstt == TriState::Unknown) {
            if (applyModeByte(kModeBalancedUstt)) {
                m_balancedUstt = TriState::Yes;
                return true;
            }
            if (applyModeByte(kModeBalancedLegacy)) {
                m_balancedUstt = TriState::No;
                return true;
            }
            return false; // transient failure: retry both on next attempt
        }
        return applyModeByte(m_balancedUstt == TriState::Yes ? kModeBalancedUstt : kModeBalancedLegacy);
    }

    if (mode == ThermalMode::GMode) {
        const bool ok = applyModeByte(kModeGMode);
        m_gMode = ok ? TriState::Yes : TriState::No;
        return ok;
    }

    if (mode == ThermalMode::Performance) {
        // Prefer the previously verified table first, while still running
        // ModeWriteProbe across ticks so firmware bounce after sleep/AC-DC is caught.
        int out = 0;
        if (m_verifiedPerfIndex >= 0 && m_verifiedPerfIndex < 3)
            m_perfOrder[out++] = m_verifiedPerfIndex;
        for (int i = 0; i < 3; ++i)
            if (i != m_verifiedPerfIndex)
                m_perfOrder[out++] = i;
        return startPerformanceCandidate(0);
    }

    int value = kModeCustom;
    switch (mode) {
    case ThermalMode::Quiet:
        value = kModeQuietUstt;
        break;
    case ThermalMode::Cool:
        value = kModeCoolUstt;
        break;
    case ThermalMode::Custom:
        value = kModeCustom;
        break;
    default:
        return false;
    }
    return applyModeByte(value);
}

bool WinThermalHAL::startPerformanceCandidate(int cursor) {
    for (int i = cursor; i < 3; ++i) {
        if (!applyModeByte(kPerfCodes[m_perfOrder[i]]))
            continue;
        m_perfCursor = i;
        m_perfProbe.reset();
        m_perfProbeTimer.start();
        return true;
    }
    m_verifiedPerfIndex = -1;
    cancelPendingModeWrite();
    dtbLog(warn) << "no performance table retained; adopting firmware readback";
    return false;
}

void WinThermalHAL::pollPendingModeWrite() {
    if (!hasPendingModeWrite() || m_perfProbeTimer.elapsed() < 500)
        return;
    m_perfProbeTimer.restart();
    const int idx = m_perfOrder[m_perfCursor];
    const int code = kPerfCodes[idx];
    const auto raw = thermalInformationOp(kOpGetCurrentProfile, 0);
    const auto result = m_perfProbe.observe(raw && (*raw & 0xFF) == code);
    if (result == ModeWriteProbe::Result::Retained) {
        m_verifiedPerfIndex = idx;
        dtbLog(info) << "performance table verified across ticks: 0x" << Qt::hex << code;
        cancelPendingModeWrite();
    } else if (result == ModeWriteProbe::Result::Rejected) {
        startPerformanceCandidate(m_perfCursor + 1);
    }
}

void WinThermalHAL::cancelPendingModeWrite() {
    m_perfCursor = -1;
    m_perfProbe.reset();
    m_perfProbeTimer.invalidate();
}

// Read-only diagnostic query (never called by the control loop): read the EC
// GameShiftStatus latch (op 0x02) for --doctor.
int WinThermalHAL::readGameShiftLatch() {
    const auto r = m_wmi->callInstanceMethod(L"AWCCWmiMethodFunction", L"GameShiftStatus", kGameShiftGet);
    return r ? *r : -1;
}

bool WinThermalHAL::setFanPercent(FanId fan, int percent) {
    if (fan < kFanFirst || fan > kFanLast || !m_wmi->valid())
        return false;
    const int spd = qBound(0, percent, 100);
    const auto res = m_wmi->callInstanceMethod(L"AWCCWmiMethodFunction", L"Thermal_Control",
                                               ((spd & 0xFF) << 16) | ((fan & 0xFF) << 8) | 2);
    return res && *res == 0;
}

} // namespace dtb::win
