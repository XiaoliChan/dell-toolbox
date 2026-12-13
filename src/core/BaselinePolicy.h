#pragma once

#include <QHash>

#include <climits>

#include "core/FanCurve.h"
#include "core/Snapshot.h"

namespace dtb {

// The user's saved steady state: a thermal mode plus, in Custom mode, one
// curve per fan with falling-edge hysteresis and 100% sensor-loss fail-safe.
class BaselinePolicy {
public:
    BaselinePolicy() = default;

    ControlTargets compute(const SystemSnapshot& s);

    void setMode(ThermalMode m) { m_mode = m; }
    ThermalMode mode() const { return m_mode; }
    void setFanCurve(FanId fan, SensorId sensor, const FanCurve& curve);

private:
    struct FanConfig {
        SensorId sensor = 0;
        FanCurve curve;
        int lastTempC = INT_MIN;
    };

    ThermalMode m_mode = ThermalMode::Balanced;
    QHash<FanId, FanConfig> m_fans;
};

} // namespace dtb
