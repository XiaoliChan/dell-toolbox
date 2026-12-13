#pragma once

#include <QStringList>

#include <memory>

#include "hal/HalInterfaces.h"

namespace dtb::win {

class WmiConnection;
class DellAcpiChannel;

// Owns the real Windows backend objects and shared COM/ACPI sessions, exposing
// them through HalSet. Member declaration order ensures COM proxies release
// before wmiRoot calls CoUninitialize().
struct WinHalSet {
    WinHalSet();
    ~WinHalSet();
    WinHalSet(WinHalSet&&) noexcept;
    WinHalSet& operator=(WinHalSet&&) noexcept;

    std::shared_ptr<WmiConnection> wmiRoot;
    std::shared_ptr<DellAcpiChannel> acpi;
    std::unique_ptr<IThermalHAL> thermal;
    std::unique_ptr<IBatteryHAL> battery;
    std::unique_ptr<IGpuHAL> gpu;
    std::unique_ptr<ILoadHAL> load;
    std::unique_ptr<IChargeThresholdHAL> charge;
    HalSet set;
};

WinHalSet createHalSet();
QStringList queryRelevantWmiClasses(const WinHalSet& halSet);

} // namespace dtb::win
