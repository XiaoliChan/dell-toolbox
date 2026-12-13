#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QtTest>

#include "core/Controller.h"
#include "hal/mock/MockHal.h"

using namespace dtb;

namespace {
struct Rig {
    QTemporaryFile ini;
    QString iniPath;
    MockHal hal;
    HalSet set;
    std::unique_ptr<ConfigStore> cfg;
    std::unique_ptr<Controller> ctrl;
    qint64 fakeNow = 1'000'000;

    explicit Rig(MockHal::Scenario scenario = nullptr, ThermalMode mode = ThermalMode::Custom) {
        ini.open();
        iniPath = ini.fileName() + ".ini";
        ini.close();
        if (scenario)
            hal.setScenario(scenario);
        set = hal.makeSet();
        cfg = std::make_unique<ConfigStore>(iniPath);
        cfg->savePowerPlanSync(false); // Never mutate real Windows plans in HAL-mock tests.
        cfg->saveMode(mode); // Custom lets the baseline own the fan curves
        ctrl = std::make_unique<Controller>(set, cfg.get());
        ctrl->setPowerCfgProgram(QString::fromUtf8(DTB_FAKE_POWERCFG_PATH));
        ctrl->setClock([this] { return fakeNow; });
    }

    void tick(int n = 1) {
        for (int i = 0; i < n; ++i) {
            hal.advanceScenario();
            fakeNow += 1000;
            ctrl->tickOnce();
        }
    }
};

// PATH-scoped fake powercfg exercises the real asynchronous QProcess chain.
struct FakePowerCfg {
    QTemporaryDir dir;
    QByteArray oldPath = qgetenv("PATH");
    FakePowerCfg() {
        const QString source = QString::fromUtf8(DTB_FAKE_POWERCFG_PATH);
        const QString destination = dir.filePath(QFileInfo(source).fileName());
        if (!QFile::copy(source, destination))
            qFatal("Unable to copy fake powercfg fixture");
        QFile::setPermissions(destination, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        QFile gate(dir.filePath("gate"));
        if (!gate.open(QIODevice::WriteOnly))
            qFatal("Unable to create fake powercfg gate");
        qputenv("PATH", dir.path().toLocal8Bit() + QDir::listSeparator().toLatin1() + oldPath);
    }
    QString program() const { return dir.filePath(QFileInfo(QString::fromUtf8(DTB_FAKE_POWERCFG_PATH)).fileName()); }
    ~FakePowerCfg() { qputenv("PATH", oldPath); }
    QByteArray trace() {
        QFile f(dir.filePath("trace"));
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return f.readAll();
    }
    void release() {
        QFile f(dir.filePath("release"));
        f.open(QIODevice::WriteOnly);
    }
};

int countWrites(const QVector<MockHal::Write>& w, MockHal::Write::Kind k) {
    int n = 0;
    for (const auto& e : w)
        if (e.kind == k)
            ++n;
    return n;
}
bool hasModeWrite(const QVector<MockHal::Write>& w, ThermalMode m) {
    for (const auto& e : w)
        if (e.kind == MockHal::Write::Kind::Mode && e.mode == m)
            return true;
    return false;
}
} // namespace

class TestController : public QObject {
    Q_OBJECT

private slots:
    void constantLoadWritesFansOnce() {
        Rig rig([](SystemSnapshot& s, int) {
            s.sensors.push_back({0x01, 70});
            s.sensors.push_back({0x06, 40});
            s.gpu.utilPercent = 10;
        });
        rig.tick(10);
        QCOMPARE(countWrites(rig.hal.writes, MockHal::Write::Kind::FanPercent), 2); // both fans, first tick only
        QVERIFY(hasModeWrite(rig.hal.writes, ThermalMode::Custom));
    }

    void sceneEntrySwitchesToGMode() {
        Rig rig([](SystemSnapshot& s, int) {
            s.sensors.push_back({0x01, 60});
            s.sensors.push_back({0x06, 50});
            s.gpu.utilPercent = 65; // over the 60% enter threshold
        });
        rig.tick(9);
        QVERIFY(!hasModeWrite(rig.hal.writes, ThermalMode::GMode)); // debounce not elapsed
        rig.tick(1);
        QVERIFY(hasModeWrite(rig.hal.writes, ThermalMode::GMode));
    }

    void adoptsExternalProfileChanges() {
        Rig rig([](SystemSnapshot& s, int) {
            s.sensors.push_back({0x01, 50});
            s.sensors.push_back({0x06, 40});
        }, ThermalMode::Balanced);
        int adopted = -1;
        bool lastExternal = false;
        connect(rig.ctrl.get(), &Controller::thermalModeChanged,
                [&](ThermalMode m, bool external) {
                    adopted = static_cast<int>(m);
                    lastExternal = external;
                });
        rig.hal.externalMode = ThermalMode::GMode;
        rig.tick(1);
        QCOMPARE(adopted, static_cast<int>(ThermalMode::Balanced)); // startup write, internal
        rig.tick(3); // inside the 5 s post-write adoption grace
        QCOMPARE(adopted, static_cast<int>(ThermalMode::Balanced));
        rig.tick(4); // grace over + 3 stable ticks: adopted now
        QCOMPARE(adopted, static_cast<int>(ThermalMode::GMode));
        QVERIFY(lastExternal);
        QCOMPARE(rig.cfg->loadMode(), ThermalMode::GMode);
        QVERIFY(!hasModeWrite(rig.hal.writes, ThermalMode::GMode));
        rig.hal.externalMode.reset();
        rig.tick(1);
        QCOMPARE(rig.cfg->loadMode(), ThermalMode::GMode);
    }

    void customBaselineNeverAdopts() {
        Rig rig(nullptr, ThermalMode::Custom);
        rig.hal.externalMode = ThermalMode::GMode;
        rig.tick(10);
        QCOMPARE(rig.ctrl->baseline()->mode(), ThermalMode::Custom);
    }

    void loadsPowerPlanSyncSetting() {
        Rig rig;
        rig.cfg->savePowerPlanSync(false);
        Controller restored(rig.set, rig.cfg.get());
        QVERIFY(!restored.powerPlanSyncEnabled());
    }

    void customMonitorFollowsFirmware() {
        Rig rig;
        rig.ctrl->setPassive(true);
        rig.hal.externalMode = ThermalMode::GMode;
        rig.tick(3);
        QCOMPARE(rig.ctrl->baseline()->mode(), ThermalMode::GMode);
        QVERIFY(rig.hal.writes.isEmpty());
    }

    void zeroPercentCurveIsWrittenInitially() {
        Rig rig;
        FanCurve zero;
        zero.setPoints({{0, 0}, {100, 0}});
        rig.ctrl->baseline()->setFanCurve(0x33, 0x01, zero);
        rig.ctrl->baseline()->setFanCurve(0x32, 0x06, zero);
        rig.hal.state.sensors = {{0x01, 40}, {0x06, 40}};
        rig.tick();
        QCOMPARE(countWrites(rig.hal.writes, MockHal::Write::Kind::FanPercent), 2);
    }

    void resumeControlRewritesFans() {
        Rig rig;
        rig.tick();
        rig.hal.writes.clear();
        rig.ctrl->setPassive(true);
        rig.tick();
        QVERIFY(rig.hal.writes.isEmpty());
        rig.ctrl->setPassive(false);
        rig.tick();
        QCOMPARE(countWrites(rig.hal.writes, MockHal::Write::Kind::FanPercent), 2);
    }

    void modeFailureBlocksDependentFanWritesAndCustomClearsFailure() {
        Rig rig;
        rig.hal.thermalWritesSucceed = false;
        rig.ctrl->forceNextModeWrite();
        rig.tick();
        QVERIFY(rig.ctrl->failedMode().has_value());
        QCOMPARE(countWrites(rig.hal.writes, MockHal::Write::Kind::FanPercent), 0);
        rig.hal.thermalWritesSucceed = true;
        rig.tick();
        QVERIFY(!rig.ctrl->failedMode());
        QCOMPARE(countWrites(rig.hal.writes, MockHal::Write::Kind::FanPercent), 2);
    }

    void sceneDoesNotAdoptItsOwnModeOrWriteCustomFans() {
        Rig rig(nullptr, ThermalMode::Balanced);
        auto params = rig.ctrl->scene()->params();
        params.enterDebounceS = 1;
        params.exitDebounceS = 1;
        rig.ctrl->scene()->setParams(params);
        rig.hal.state.gpu.utilPercent = 90;
        rig.tick();
        rig.hal.externalMode = ThermalMode::GMode;
        rig.tick(10);
        QCOMPARE(rig.ctrl->baseline()->mode(), ThermalMode::Balanced);
        rig.hal.state.gpu.utilPercent = 0;
        rig.tick();
        QVERIFY(hasModeWrite(rig.hal.writes, ThermalMode::Balanced));

        rig.ctrl->selectMode(ThermalMode::Custom);
        rig.tick();
        rig.hal.writes.clear();
        rig.hal.state.gpu.utilPercent = 90;
        rig.tick();
        QVERIFY(hasModeWrite(rig.hal.writes, ThermalMode::GMode));
        QCOMPARE(countWrites(rig.hal.writes, MockHal::Write::Kind::FanPercent), 0);
        rig.hal.writes.clear();
        rig.hal.state.gpu.utilPercent = 0;
        rig.tick();
        QVERIFY(hasModeWrite(rig.hal.writes, ThermalMode::Custom));
        QCOMPARE(countWrites(rig.hal.writes, MockHal::Write::Kind::FanPercent), 2);
    }

    void resetRestoresBalancedMode() {
        Rig rig;
        rig.cfg->resetToDefaults();
        rig.ctrl->reloadFromConfig();
        rig.ctrl->setPowerPlanSyncEnabled(false);
        rig.tick();
        QVERIFY(hasModeWrite(rig.hal.writes, ThermalMode::Balanced));
    }

    void queuedCustomThenBalancedIsNotLost() {
        FakePowerCfg fake;
        Rig rig;
        rig.ctrl->setPowerCfgProgram(fake.program());
        rig.ctrl->setPowerPlanSyncEnabled(true);
        rig.ctrl->handlePlanSync(ThermalMode::Custom);
        QTRY_VERIFY(fake.trace().contains("/list"));
        rig.ctrl->handlePlanSync(ThermalMode::Balanced);
        fake.release();
        QTRY_VERIFY(fake.trace().contains("/setactive 381b4222-f694-41f0-9685-ff5bb260df2e"));
        QTRY_COMPARE(rig.ctrl->activePlanName(), QStringLiteral("Balanced"));
    }

    void disablingSyncCancelsInFlightContinuation() {
        FakePowerCfg fake;
        Rig rig;
        rig.ctrl->setPowerCfgProgram(fake.program());
        rig.ctrl->setPowerPlanSyncEnabled(true);
        rig.ctrl->handlePlanSync(ThermalMode::GMode);
        QTRY_VERIFY(fake.trace().contains("/list"));
        rig.ctrl->setPowerPlanSyncEnabled(false);
        fake.release();
        QTest::qWait(200);
        QVERIFY(!fake.trace().contains("/setactive"));
        QVERIFY(!fake.trace().contains("-duplicatescheme"));
    }

    void newestCustomRequestCancelsHighPlanMutation() {
        FakePowerCfg fake;
        Rig rig;
        rig.ctrl->setPowerCfgProgram(fake.program());
        rig.ctrl->setPowerPlanSyncEnabled(true);
        rig.ctrl->handlePlanSync(ThermalMode::GMode);
        QTRY_VERIFY(fake.trace().contains("/list"));
        rig.ctrl->handlePlanSync(ThermalMode::Custom);
        fake.release();
        QTRY_VERIFY(fake.trace().contains("/getactivescheme"));
        QTest::qWait(100);
        QVERIFY(!fake.trace().contains("/setactive"));
    }

    void emitsSnapshotSignal() {
        Rig rig([](SystemSnapshot& s, int) { s.sensors.push_back({0x01, 50}); });
        int snapshots = 0;
        connect(rig.ctrl.get(), &Controller::snapshotUpdated, [&](const SystemSnapshot&) { ++snapshots; });
        rig.tick(3);
        QCOMPARE(snapshots, 3);
    }

    void exitRestoresBalancedFromCustomOnlyWhenActive() {
        Rig rig(nullptr, ThermalMode::Custom);
        rig.tick();
        rig.hal.writes.clear();
        rig.ctrl->restoreBalancedOnExit();
        QVERIFY(hasModeWrite(rig.hal.writes, ThermalMode::Balanced));
        QCOMPARE(rig.cfg->loadMode(), ThermalMode::Custom); // config preference untouched

        rig.hal.writes.clear();
        rig.ctrl->selectMode(ThermalMode::Custom);
        rig.tick();
        rig.ctrl->setPassive(true);
        rig.hal.writes.clear();
        rig.ctrl->restoreBalancedOnExit();
        QVERIFY(rig.hal.writes.isEmpty()); // passive mode never writes hardware
    }

    void passiveAndReloadResetActiveSceneAndSelectModeOverridesScene() {
        Rig rig(nullptr, ThermalMode::Balanced);
        auto params = rig.ctrl->scene()->params();
        params.enterDebounceS = 1;
        params.exitDebounceS = 30;
        rig.ctrl->scene()->setParams(params);
        rig.hal.state.gpu.utilPercent = 90;
        rig.tick();
        QVERIFY(rig.ctrl->scene()->inScene());
        QCOMPARE(rig.ctrl->effectiveMode(), ThermalMode::GMode);

        // User selecting Quiet overrides the active game scene immediately.
        rig.ctrl->selectMode(ThermalMode::Quiet);
        QVERIFY(!rig.ctrl->scene()->inScene());
        QCOMPARE(rig.ctrl->effectiveMode(), ThermalMode::Quiet);

        // Re-enter scene, then enter passive (AWCC running) -> scene resets.
        rig.tick();
        QVERIFY(rig.ctrl->scene()->inScene());
        rig.ctrl->setPassive(true);
        QVERIFY(!rig.ctrl->scene()->inScene());
        rig.hal.state.gpu.utilPercent = 0;
        rig.ctrl->setPassive(false);
        rig.hal.writes.clear();
        rig.tick();
        QVERIFY(!hasModeWrite(rig.hal.writes, ThermalMode::GMode));
    }

    void listAsteriskFastPathSkipsGetActiveSchemeAndParsesParentheses() {
        FakePowerCfg fake;
        QFile marker(fake.dir.filePath("mark_active"));
        QVERIFY(marker.open(QIODevice::WriteOnly));
        marker.close();
        fake.release();

        Rig rig;
        rig.ctrl->setPowerCfgProgram(fake.program());
        rig.ctrl->requestPowerPlansRefresh();
        QTRY_COMPARE(rig.ctrl->activePlanName(), QStringLiteral("Balanced (Dell)"));
        QVERIFY(!fake.trace().contains("/getactivescheme"));
    }

    void staleListRefreshDoesNotRevertActivePlan() {
        FakePowerCfg fake;
        QFile marker(fake.dir.filePath("mark_active"));
        QVERIFY(marker.open(QIODevice::WriteOnly));
        marker.close();

        Rig rig;
        rig.ctrl->setPowerCfgProgram(fake.program());
        rig.ctrl->requestPowerPlansRefresh();
        QTRY_VERIFY(fake.trace().contains("/list"));

        // User explicitly picks High performance while /list (showing Balanced *) is in flight.
        bool setOk = false;
        rig.ctrl->setActivePlan(QStringLiteral("8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c"),
                                [&](bool ok) { setOk = ok; });
        fake.release();
        QTRY_VERIFY(setOk);
        QVERIFY(fake.trace().contains("/setactive 8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c"));
    }
};

QTEST_GUILESS_MAIN(TestController)
#include "test_controller.moc"
