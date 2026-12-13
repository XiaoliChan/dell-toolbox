#pragma once

#include <QElapsedTimer>

#include <memory>

#include "core/Snapshot.h"
#include "hal/HalInterfaces.h"
#include "hal/win/WmiConnection.h"

namespace dtb::win {

// Battery readings from root\WMI MSBatteryClass — one class carries status
// plus static data (design/full capacity, cycles, identity). This is the same
// source Dell Power Manager-style tools use on G-series.
class WinBatteryHAL : public IBatteryHAL {
public:
    explicit WinBatteryHAL(std::shared_ptr<WmiConnection> wmi = nullptr);

    BatteryInfo read() override;
    bool available() override;

private:
    std::shared_ptr<WmiConnection> m_wmi; // ROOT\WMI
    bool m_cycleProbed = false;
    QElapsedTimer m_cycleProbeTimer;
    int m_cachedCycleCount = -1;
};

} // namespace dtb::win
