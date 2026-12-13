#include "core/Controller.h"

#include <QDateTime>
#include <QProcess>
#include <QRegularExpression>

#include "core/Logger.h"

namespace dtb {

namespace {
// A bare "12345678-1234-..." GUID (duplicatescheme prints "Power Scheme GUID: <guid> (name)").
const QRegularExpression kGuidOnlyRe("([0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12})");
// Well-known Windows plan template GUIDs; instance GUIDs are machine-specific.
// powercfg's GUID casing is not guaranteed - compare case-insensitively.
const QLatin1String kHighPerfPlanGuid("8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c");
const QLatin1String kBalancedPlanGuid("381b4222-f694-41f0-9685-ff5bb260df2e");
const QLatin1String kHighPerfPlanName("High performance");
// The firmware's profile readback can lag our own successful write by a tick
// or two; ignore adoptions inside this window so a slow read does not revert
// the mode we just applied.
constexpr qint64 kModeAdoptGraceMs = 5000;

// Bounded, single-completion subprocess. FailedToStart does not emit finished;
// a hung powercfg must not pin the chain gate for the rest of the session.
void runPowerCfg(QObject* owner, const QString& program, const QStringList& args,
                 std::function<void(bool, const QByteArray&)> done) {
    auto* proc = new QProcess(owner);
    auto* timeout = new QTimer(proc);
    timeout->setSingleShot(true);
    QObject::connect(timeout, &QTimer::timeout, proc, [proc] { proc->kill(); });
    QObject::connect(proc, &QProcess::errorOccurred, owner, [proc, done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            proc->deleteLater();
            done(false, {});
        }
    });
    QObject::connect(proc, &QProcess::finished, owner, [proc, timeout, done] {
        timeout->stop();
        const bool ok = proc->exitStatus() == QProcess::NormalExit && proc->exitCode() == 0;
        const auto output = proc->readAllStandardOutput();
        proc->deleteLater();
        done(ok, output);
    });
    proc->start(program, args);
    timeout->start(10000);
}

} // namespace

Controller::Controller(HalSet hal, ConfigStore* cfg, QObject* parent)
    : QObject(parent), m_hal(std::move(hal)), m_cfg(cfg),
      m_scene(m_cfg ? m_cfg->loadSceneParams() : SceneParams{}) {
    loadFromConfig(false);
    connect(&m_timer, &QTimer::timeout, this, &Controller::tickOnce);
}

Controller::~Controller() {
    stop();
    // Disconnect before member teardown: a killed subprocess can emit finished
    // synchronously and must not start a replacement chain during destruction.
    for (auto* proc : findChildren<QProcess*>(QString(), Qt::FindDirectChildrenOnly)) {
        disconnect(proc, nullptr, this, nullptr);
        if (proc->state() != QProcess::NotRunning) {
            proc->kill();
            proc->waitForFinished(1000);
        }
    }
}

void Controller::start(int periodMs) { m_timer.start(periodMs); }

void Controller::stop() { m_timer.stop(); }

void Controller::restoreBalancedOnExit() {
    if (m_passive || !m_hal.thermal || !m_hal.thermal->available())
        return;
    if (m_lastModeWritten && *m_lastModeWritten != ThermalMode::Balanced) {
        dtbLog(info) << "exit: restoring Balanced thermal profile";
        m_hal.thermal->cancelPendingModeWrite();
        m_hal.thermal->setMode(ThermalMode::Balanced);
        m_lastModeWritten = ThermalMode::Balanced;
    }
}

void Controller::loadFromConfig(bool forceFanRewrite) {
    if (m_cfg) {
        m_baseline.setMode(m_cfg->loadMode());
        m_planSyncEnabled = m_cfg->loadPowerPlanSync();
        m_scene.setParams(m_cfg->loadSceneParams());
    }
    m_fanBoost.clear();
    if (m_hal.thermal) {
        for (const HalFanInfo& fi : m_hal.thermal->enumerateFans()) {
            const FanCurve curve = m_cfg ? m_cfg->loadCurve(fi.id) : FanCurve::defaultCurve();
            m_baseline.setFanCurve(fi.id, fi.sensorId, curve);
            if (m_cfg)
                m_fanBoost[fi.id] = m_cfg->loadFanBoost(fi.id);
            if (forceFanRewrite)
                m_fanForceRewrite.insert(fi.id);
        }
    }
}

void Controller::reloadFromConfig() {
    if (!m_cfg)
        return;
    m_scene.reset(); // Reset active game scene even when defaults keep scene enabled
    loadFromConfig(true);
    ++m_planGeneration;
    m_planQueuedRequest = false;
    if (m_hal.thermal)
        m_hal.thermal->cancelPendingModeWrite();
    m_failedMode.reset();
    m_adoptStreak = 0;
    m_lastFanPercent.clear();
    m_lastFanWriteMs = 0;
    m_lastModeWritten.reset();
    m_pendingModeWrite = true;
    m_pendingWriteAttempts = 0;
    emit configReloaded();
    emit coexistenceSettingsChanged();
}

void Controller::selectMode(ThermalMode mode) {
    if (m_passive)
        return; // AWCC owns hardware writes; do not mutate config or queue writes
    if (m_scene.inScene() && mode != ThermalMode::GMode)
        m_scene.reset(); // explicit user choice overrides active game auto-switch
    if (m_cfg)
        m_cfg->saveMode(mode);
    m_baseline.setMode(mode);
    forceNextModeWrite();
    emit modeSelectionChanged(mode);
}

void Controller::setPassive(bool on) {
    if (m_passive == on)
        return;
    m_passive = on;
    ++m_planGeneration;
    m_planQueuedRequest = false;
    if (!m_pendingSetPlanGuid.isEmpty()) {
        auto cb = std::move(m_pendingSetPlanDone);
        m_pendingSetPlanGuid.clear();
        m_pendingSetPlanDone = nullptr;
        if (cb)
            cb(false);
    }
    m_adoptStreak = 0;
    m_lastModeWritten.reset();
    m_lastFanPercent.clear();
    m_lastFanWriteMs = 0;
    m_failedMode.reset();
    if (on) {
        m_scene.reset(); // do not resume a stale game scene hours later on AWCC exit
        if (m_hal.thermal)
            m_hal.thermal->cancelPendingModeWrite();
        m_pendingModeWrite = false;
        m_planActiveName.clear(); // Dashboard chip falls back to "AWCC (monitor)"
    } else if (m_planActiveName.isEmpty()) {
        requestPowerPlansRefresh();
    }
}

SystemSnapshot Controller::readSnapshot() {
    SystemSnapshot s;
    s.tsMs = m_clock();
    if (m_hal.thermal) {
        for (const HalFanInfo& fi : m_hal.thermal->enumerateFans()) {
            s.sensors.push_back({fi.sensorId, m_hal.thermal->sensorTemp(fi.sensorId)});
            s.fans.push_back({fi.id, m_hal.thermal->fanRpm(fi.id)});
        }
    }
    if (m_hal.gpu)
        s.gpu = m_hal.gpu->read();
    if (m_hal.battery)
        s.battery = m_hal.battery->read();
    if (m_hal.load) {
        s.cpuLoadPercent = m_hal.load->cpuLoadPercent();
        s.foregroundProcess = m_hal.load->foregroundProcess();
    }
    return s;
}

void Controller::adoptExternalProfile() {
    if (!m_hal.thermal)
        return;
    if (!m_passive) {
        if (m_scene.inScene() || m_pendingModeWrite || m_hal.thermal->hasPendingModeWrite()) {
            m_adoptStreak = 0;
            return;
        }
        if (m_lastModeWriteMs != 0 && m_snapshot.tsMs - m_lastModeWriteMs < kModeAdoptGraceMs)
            return;
    }
    const auto current = m_hal.thermal->readCurrentProfile();
    if (!current || *current == m_baseline.mode()
        || (!m_passive && current == m_lastModeWritten)) {
        m_adoptStreak = 0;
        return;
    }
    if (!m_passive && m_baseline.mode() == ThermalMode::Custom) {
        m_adoptStreak = 0;
        return;
    }
    if (m_adoptStreak == 0 || m_adoptCandidate != *current) {
        m_adoptCandidate = *current;
        m_adoptStreak = 1;
        return;
    }
    if (++m_adoptStreak < 3)
        return;
    m_adoptStreak = 0;
    m_baseline.setMode(*current);
    if (m_cfg)
        m_cfg->saveMode(*current);
    m_lastFanPercent.clear();
    m_lastModeWritten = *current;
    m_failedMode.reset();
    dtbLog(info) << "thermal profile changed externally -> adopted" << int(*current);
    emit thermalModeChanged(*current, true);
}

void Controller::tickOnce() {
    m_snapshot = readSnapshot();
    adoptExternalProfile();
    if (++m_planNameTick % 5 == 0)
        refreshActivePlanName();
    // Skip blocking CLI cctk polling on the GUI thread; poll only in-process backends.
    if (m_hal.charge && m_hal.charge->available()
        && m_hal.charge->sourceName() != QLatin1String("cctk") && ++m_chargePollTick % 3 == 0) {
        const QString mode = m_hal.charge->currentMode();
        if (!mode.isEmpty() && mode != m_chargingMode) {
            const bool firstRead = m_chargingMode.isEmpty();
            m_chargingMode = mode;
            if (!firstRead)
                emit chargingModeChanged(mode);
        }
    }
    if (m_passive) {
        emit snapshotUpdated(m_snapshot);
        return;
    }
    if (m_scene.params().enabled)
        m_scene.onTick(m_snapshot);

    ControlTargets targets = m_baseline.compute(m_snapshot);
    if (m_scene.inScene())
        targets.mode = ThermalMode::GMode;

    apply(targets);
    emit snapshotUpdated(m_snapshot);
}

void Controller::setPowerPlanSyncEnabled(bool on) {
    if (m_planSyncEnabled == on)
        return;
    m_planSyncEnabled = on;
    ++m_planGeneration;
    m_planQueuedRequest = false;
    if (on && !m_passive)
        handlePlanSync(m_lastModeWritten.value_or(m_baseline.mode()));
}

void Controller::handlePlanSync(ThermalMode mode) {
    ++m_planGeneration;
    m_planWanted = mode;
    if (!m_planSyncEnabled || m_passive) {
        m_planQueuedRequest = false;
        return;
    }
    m_planQueuedRequest = true;
    if (!m_planBusy)
        beginPlanChain();
}

void Controller::updateCachedPlans(const QVector<PowerPlanEntry>& plans, const QString& activeGuid) {
    m_planListRefreshQueued = false;
    m_powerPlans = plans;
    m_planActiveGuid = activeGuid;
    if (!m_passive && !activeGuid.isEmpty()) {
        for (const auto& plan : plans) {
            if (plan.guid.compare(activeGuid, Qt::CaseInsensitive) == 0) {
                m_planActiveName = plan.name;
                break;
            }
        }
    }
    emit powerPlansUpdated(m_powerPlans, m_planActiveGuid);
}

void Controller::resolveActivePlan(const QVector<PowerPlanEntry>& plans,
                                   const std::function<void(const QString&)>& done) {
    for (const auto& plan : plans) {
        if (plan.active) {
            done(plan.guid);
            return;
        }
    }
    // Fallback when `/list` output has no `*` marker (e.g. test fixtures).
    queryActivePlan(done);
}

void Controller::beginPlanChain() {
    if (!m_planSyncEnabled || m_passive) {
        m_planQueuedRequest = false;
        return;
    }
    m_planQueuedRequest = false;
    m_planBusy = true;
    const auto generation = m_planGeneration;
    const bool reportOnly = m_planWanted == ThermalMode::Custom;
    const bool wantsHigh = m_planWanted == ThermalMode::GMode || m_planWanted == ThermalMode::Performance;
    runPowerCfg(this, m_powerCfgProgram, {QStringLiteral("/list")},
                [this, generation, reportOnly, wantsHigh](bool ok, const QByteArray& output) {
        if (generation != m_planGeneration || !ok) {
            finishPlanChain();
            return;
        }
        const auto plans = parsePowerPlans(QString::fromLocal8Bit(output));
        if (reportOnly) {
            resolveActivePlan(plans, [this, generation, plans](const QString& active) {
                if (generation == m_planGeneration)
                    updateCachedPlans(plans, active);
                finishPlanChain();
            });
            return;
        }
        QString target;
        QString targetName;
        for (const auto& plan : plans) {
            const bool high = plan.guid.compare(kHighPerfPlanGuid, Qt::CaseInsensitive) == 0
                              || plan.name.contains(QLatin1String("high"), Qt::CaseInsensitive)
                              || plan.name.contains(QString::fromUtf8("高性能"));
            const bool balanced = plan.guid.compare(kBalancedPlanGuid, Qt::CaseInsensitive) == 0
                                  || plan.name.contains(QLatin1String("balanc"), Qt::CaseInsensitive)
                                  || plan.name.contains(QString::fromUtf8("平衡"));
            if (wantsHigh ? high : balanced) {
                target = plan.guid;
                targetName = plan.name;
            }
        }
        auto activate = [this, generation, plans](const QString& guid, const QString& name,
                                                  bool fromMintedCache) {
            if (generation != m_planGeneration) {
                finishPlanChain();
                return;
            }
            applyActivePlan(guid, [this, generation, plans, guid, name, fromMintedCache](bool success) {
                if (success && generation == m_planGeneration) {
                    QVector<PowerPlanEntry> updated = plans;
                    bool found = false;
                    for (auto& p : updated) {
                        if (p.guid.compare(guid, Qt::CaseInsensitive) == 0) {
                            p.active = true;
                            found = true;
                        } else {
                            p.active = false;
                        }
                    }
                    if (!found)
                        updated.append({guid, name, true});
                    m_planActiveName = name;
                    updateCachedPlans(updated, guid);
                } else if (!success && fromMintedCache) {
                    // User may have deleted the previously minted scheme; allow re-minting next time.
                    m_mintedHighGuid.clear();
                }
                finishPlanChain();
            });
        };
        if (target.isEmpty()) {
            if (!wantsHigh) {
                finishPlanChain();
                return;
            }
            if (!m_mintedHighGuid.isEmpty()) {
                activate(m_mintedHighGuid, kHighPerfPlanName, true);
                return;
            }
            runPowerCfg(this, m_powerCfgProgram, {QStringLiteral("-duplicatescheme"), kHighPerfPlanGuid},
                        [this, generation, activate](bool success, const QByteArray& dupOut) {
                const QString dupText = QString::fromLocal8Bit(dupOut);
                const auto parsedDup = parsePowerPlans(dupText);
                QString mintedGuid;
                QString mintedName = kHighPerfPlanName;
                if (!parsedDup.isEmpty()) {
                    mintedGuid = parsedDup.first().guid;
                    mintedName = parsedDup.first().name;
                } else {
                    const auto match = kGuidOnlyRe.match(dupText);
                    if (match.hasMatch())
                        mintedGuid = match.captured(1);
                }
                if (success && !mintedGuid.isEmpty())
                    m_mintedHighGuid = mintedGuid;
                if (!success || mintedGuid.isEmpty() || generation != m_planGeneration) {
                    finishPlanChain();
                    return;
                }
                activate(m_mintedHighGuid, mintedName, false);
            });
            return;
        }
        resolveActivePlan(plans, [this, generation, plans, target, targetName, activate](const QString& active) {
            if (generation != m_planGeneration) {
                finishPlanChain();
                return;
            }
            if (active.compare(target, Qt::CaseInsensitive) == 0) {
                m_planActiveName = targetName;
                updateCachedPlans(plans, target);
                finishPlanChain();
            } else {
                activate(target, targetName, false);
            }
        });
    });
}

void Controller::runPendingSetPlan() {
    const QString guid = std::move(m_pendingSetPlanGuid);
    const quint64 generation = m_pendingSetPlanGen;
    auto done = std::move(m_pendingSetPlanDone);
    m_pendingSetPlanGuid.clear();
    m_pendingSetPlanDone = nullptr;
    if (guid.isEmpty())
        return;
    if (m_passive || generation != m_planGeneration) {
        if (done)
            done(false);
        emit powerPlansUpdated(m_powerPlans, m_planActiveGuid);
        return;
    }
    m_planBusy = true;
    applyActivePlan(guid, [this, guid, generation, done = std::move(done)](bool ok) {
        if (ok && generation == m_planGeneration) {
            updateCachedPlans(m_powerPlans, guid);
        } else if (generation == m_planGeneration) {
            // Revert any optimistic UI selection immediately, then re-read ground truth.
            emit powerPlansUpdated(m_powerPlans, m_planActiveGuid);
        }
        if (done)
            done(ok);
        m_planListRefreshQueued = true;
        finishPlanChain();
    });
}

void Controller::finishPlanChain() {
    m_planBusy = false;
    if (!m_pendingSetPlanGuid.isEmpty())
        runPendingSetPlan();
    else if (m_planQueuedRequest && m_planSyncEnabled && !m_passive)
        beginPlanChain();
    else if (m_planListRefreshQueued)
        requestPowerPlansRefresh();
}

void Controller::requestPowerPlansRefresh() {
    if (m_planListInFlight && m_planListInFlightGen == m_planGeneration)
        return; // deduplicate concurrent startup/periodic /list requests
    if (m_planBusy) {
        m_planListRefreshQueued = true;
        return;
    }
    m_planListRefreshQueued = false;
    m_planBusy = true;
    m_planListInFlight = true;
    const auto generation = m_planGeneration;
    m_planListInFlightGen = generation;
    runPowerCfg(this, m_powerCfgProgram, {QStringLiteral("/list")},
                [this, generation](bool ok, const QByteArray& output) {
        if (!ok || generation != m_planGeneration) {
            m_planListInFlight = false;
            finishPlanChain();
            return;
        }
        const auto plans = parsePowerPlans(QString::fromLocal8Bit(output));
        resolveActivePlan(plans, [this, generation, plans](const QString& active) {
            m_planListInFlight = false;
            if (generation == m_planGeneration)
                updateCachedPlans(plans, active);
            finishPlanChain();
        });
    });
}

void Controller::refreshActivePlanName() {
    if (m_planBusy || m_passive)
        return;
    requestPowerPlansRefresh();
}

void Controller::queryActivePlan(const std::function<void(const QString&)>& done) {
    runPowerCfg(this, m_powerCfgProgram, {QStringLiteral("/getactivescheme")},
                [done](bool ok, const QByteArray& output) {
        const auto plans = parsePowerPlans(QString::fromLocal8Bit(output));
        done(ok && !plans.isEmpty() ? plans.first().guid : QString());
    });
}

void Controller::setActivePlan(const QString& guid, const std::function<void(bool)>& done) {
    if (m_passive || guid.isEmpty()) {
        if (done)
            done(false);
        emit powerPlansUpdated(m_powerPlans, m_planActiveGuid);
        return;
    }
    ++m_planGeneration;
    m_planQueuedRequest = false;
    if (!m_pendingSetPlanGuid.isEmpty() && m_pendingSetPlanDone) {
        auto superseded = std::move(m_pendingSetPlanDone);
        m_pendingSetPlanDone = nullptr;
        superseded(false);
    }
    m_pendingSetPlanGuid = guid;
    m_pendingSetPlanGen = m_planGeneration;
    m_pendingSetPlanDone = done;
    if (!m_planBusy)
        runPendingSetPlan();
}

void Controller::applyActivePlan(const QString& guid, const std::function<void(bool)>& done) {
    if (m_passive || guid.isEmpty()) {
        if (done)
            done(false);
        return;
    }
    runPowerCfg(this, m_powerCfgProgram, {QStringLiteral("/setactive"), guid},
                [done](bool ok, const QByteArray&) {
        if (done)
            done(ok);
    });
}

void Controller::apply(const ControlTargets& t) {
    if (!m_hal.thermal)
        return;
    ControlTargets targets = t;
    for (auto it = targets.fanPercent.begin(); it != targets.fanPercent.end(); ++it) {
        const int boost = m_fanBoost.value(it.key(), 0);
        if (boost > it.value())
            it.value() = boost;
    }
    if (targets.mode == ThermalMode::Performance && targets.mode == m_lastModeWritten)
        m_hal.thermal->pollPendingModeWrite();
    if (targets.mode && targets.mode != m_lastModeWritten) {
        m_hal.thermal->cancelPendingModeWrite();
        if (m_hal.thermal->setMode(*targets.mode)) {
            m_lastFanPercent.clear();
            m_lastFanWriteMs = 0;
            m_lastModeWritten = targets.mode;
            m_pendingModeWrite = false;
            m_pendingWriteAttempts = 0;
            m_lastModeWriteMs = m_snapshot.tsMs;
            m_failedMode.reset();
            handlePlanSync(*targets.mode);
            emit thermalModeChanged(*targets.mode, false);
        } else {
            m_failedMode = targets.mode;
            if (++m_pendingWriteAttempts >= 5)
                m_pendingModeWrite = false;
            return; // do not apply dependent fan targets in the wrong mode
        }
    }
    if (targets.mode && *targets.mode != ThermalMode::Custom)
        targets.fanPercent.clear();
    if (!targets.fanPercent.isEmpty()) {
        bool dirty = false;
        for (auto it = targets.fanPercent.constBegin(); it != targets.fanPercent.constEnd(); ++it) {
            if (m_fanForceRewrite.contains(it.key())) {
                dirty = true;
                break;
            }
            const int last = m_lastFanPercent.value(it.key(), -1);
            if (!m_lastFanPercent.contains(it.key()) || qAbs(it.value() - last) >= kFanDeadZonePercent) {
                dirty = true;
                break;
            }
        }
        if (dirty && (m_lastFanWriteMs == 0 || m_snapshot.tsMs - m_lastFanWriteMs >= kMinWriteIntervalMs)) {
            for (auto it = targets.fanPercent.constBegin(); it != targets.fanPercent.constEnd(); ++it) {
                if (m_hal.thermal->setFanPercent(it.key(), it.value())) {
                    m_lastFanPercent.insert(it.key(), it.value());
                    m_fanForceRewrite.remove(it.key());
                }
            }
            m_lastFanWriteMs = m_snapshot.tsMs;
        }
    }
    // CPU PL1/PL2 and GPU power limits are intentionally not applied in v1;
    // see docs/hardware-protocol.md §4 for the required safety rails.
}

} // namespace dtb
