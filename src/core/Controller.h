#pragma once

#include <QDateTime>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVector>

#include <functional>

#include "core/BaselinePolicy.h"
#include "core/ConfigStore.h"
#include "core/PowerCfg.h"
#include "core/SceneDetector.h"
#include "hal/HalInterfaces.h"

namespace dtb {

// The 1 Hz closed loop: read HAL -> snapshot -> scene timers ->
// baseline/scene resolution -> apply with write throttling.
// tickOnce() is the synchronous single step used by tests; start() drives the
// same path from a timer.
class Controller : public QObject {
    Q_OBJECT
public:
    Controller(HalSet hal, ConfigStore* cfg, QObject* parent = nullptr);
    ~Controller() override;

    // Injectable clock and subprocess path for deterministic, isolated tests.
    void setPowerCfgProgram(const QString& path) { m_powerCfgProgram = path; }
    QString powerCfgProgram() const { return m_powerCfgProgram; }
    void setClock(std::function<qint64()> fn) { m_clock = std::move(fn); }

    void start(int periodMs = 1000);
    // Coexistence with official apps: while passive the loop keeps reading and
    // feeding the UI but performs NO writes — AWCC keeps ownership.
    void setPassive(bool on);
    bool passive() const { return m_passive; }
    void stop();
    // Safe exit handoff: when actively owning the hardware in a non-Balanced
    // mode (especially Custom manual fan mode), restore Balanced before exiting
    // so EC fans are never left pinned at a static speed. Never writes ConfigStore.
    void restoreBalancedOnExit();
    void tickOnce();

    SystemSnapshot lastSnapshot() const { return m_snapshot; }
    // Effective thermal profile currently active (G-Mode when game scene is
    // overriding baseline while active; otherwise baseline).
    ThermalMode effectiveMode() const {
        return (!m_passive && m_scene.inScene()) ? ThermalMode::GMode : m_baseline.mode();
    }
    // Last known charging mode ("" until the first successful poll); the
    // initial value is seeded silently - chargingModeChanged only reports
    // genuine changes afterwards.
    QString chargingMode() const { return m_chargingMode; }

    // Easy fan boost: per-fan minimum percent. Raises curve targets up to this
    // floor when applying; 0 releases the fan back to the curve. Idempotent on
    // unchanged values so UI flushes do not force redundant WMI writes.
    void setFanBoost(FanId fan, int percent) {
        const int bounded = qBound(0, percent, 100);
        if (m_fanBoost.contains(fan) && m_fanBoost.value(fan) == bounded)
            return;
        m_fanBoost[fan] = bounded;
        m_fanForceRewrite.insert(fan);
    }
    int fanBoost(FanId fan) const { return m_fanBoost.value(fan, 0); }

    // Single entry point for user-initiated thermal mode selection (page/tray).
    void selectMode(ThermalMode mode);

    void handlePlanSync(ThermalMode mode);
    void requestPowerPlansRefresh();
    QVector<PowerPlanEntry> powerPlans() const { return m_powerPlans; }
    QString activePlanGuid() const { return m_planActiveGuid; }
    void setActivePlan(const QString& guid, const std::function<void(bool)>& done);

    // Thermal-profile -> power plan sync: G-Mode / Ultra Performance switch
    // Windows to High Performance, Quiet / Cool / Optimized to Balanced.
    void setPowerPlanSyncEnabled(bool on);
    bool powerPlanSyncEnabled() const { return m_planSyncEnabled; }
    QString activePlanName() const { return m_planActiveName; }

    void notifyCoexistenceChanged() { emit coexistenceSettingsChanged(); }

    // Full state reload after Settings "Restore defaults".
    void reloadFromConfig();

    // Drop cached last-written mode so the next tick re-applies it.
    void forceNextModeWrite() {
        ++m_planGeneration;
        m_planQueuedRequest = false;
        if (m_hal.thermal)
            m_hal.thermal->cancelPendingModeWrite();
        m_lastModeWritten.reset();
        m_pendingModeWrite = true;
        m_pendingWriteAttempts = 0;
    }

    std::optional<ThermalMode> failedMode() const { return m_failedMode; }
    SceneDetector* scene() { return &m_scene; }
    BaselinePolicy* baseline() { return &m_baseline; }

signals:
    void snapshotUpdated(const dtb::SystemSnapshot& snapshot);
    // Emitted immediately on user selection so page radios and tray stay synced.
    void modeSelectionChanged(dtb::ThermalMode mode);
    // Emitted when hardware write succeeds or external firmware change is adopted.
    void thermalModeChanged(dtb::ThermalMode mode, bool external);
    void configReloaded();
    void coexistenceSettingsChanged();
    void chargingModeChanged(const QString& mode);
    void powerPlansUpdated(const QVector<dtb::PowerPlanEntry>& plans, const QString& activeGuid);

private:
    void loadFromConfig(bool forceFanRewrite);
    SystemSnapshot readSnapshot();
    void adoptExternalProfile();
    void apply(const ControlTargets& t);
    void beginPlanChain();
    void runPendingSetPlan();
    void finishPlanChain();
    void refreshActivePlanName();
    void resolveActivePlan(const QVector<PowerPlanEntry>& plans,
                           const std::function<void(const QString&)>& done);
    void queryActivePlan(const std::function<void(const QString&)>& done);
    void applyActivePlan(const QString& guid, const std::function<void(bool)>& done);
    void updateCachedPlans(const QVector<PowerPlanEntry>& plans, const QString& activeGuid);

    HalSet m_hal; // not owned; the creator keeps the HAL objects alive
    ConfigStore* m_cfg; // not owned
    QTimer m_timer;
    bool m_passive = false;

    SceneDetector m_scene;
    BaselinePolicy m_baseline;

    SystemSnapshot m_snapshot;
    std::function<qint64()> m_clock = [] { return QDateTime::currentMSecsSinceEpoch(); };

    // write throttling state
    std::optional<ThermalMode> m_lastModeWritten;
    std::optional<ThermalMode> m_failedMode;
    ThermalMode m_adoptCandidate = ThermalMode::Balanced;
    int m_adoptStreak = 0;
    bool m_pendingModeWrite = false;
    int m_pendingWriteAttempts = 0;
    qint64 m_lastModeWriteMs = 0;
    QHash<FanId, int> m_lastFanPercent;
    QHash<FanId, int> m_fanBoost;
    QString m_chargingMode;
    QString m_powerCfgProgram = QStringLiteral("powercfg");
    bool m_planSyncEnabled = true;
    bool m_planBusy = false;
    bool m_planListInFlight = false;
    quint64 m_planListInFlightGen = 0;
    bool m_planListRefreshQueued = false;
    QString m_pendingSetPlanGuid;
    quint64 m_pendingSetPlanGen = 0;
    std::function<void(bool)> m_pendingSetPlanDone;
    ThermalMode m_planWanted = ThermalMode::Balanced;
    quint64 m_planGeneration = 0;
    QVector<PowerPlanEntry> m_powerPlans;
    QString m_planActiveGuid;
    QString m_planActiveName;
    QString m_mintedHighGuid;
    int m_planNameTick = 0;
    bool m_planQueuedRequest = false;
    int m_chargePollTick = 0;
    QSet<FanId> m_fanForceRewrite;
    qint64 m_lastFanWriteMs = 0;
    static constexpr int kFanDeadZonePercent = 2;
    static constexpr qint64 kMinWriteIntervalMs = 1000;
};

} // namespace dtb
