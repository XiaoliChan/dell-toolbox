#include <QtTest>

#include "hal/HalInterfaces.h"
#include "hal/mock/MockHal.h"
#include "hal/win/NvApiTypes.h"

class TestHalContracts : public QObject {
    Q_OBJECT
private slots:
    void transientMatchDoesNotConfirmRetention() {
        dtb::ModeWriteProbe probe;
        using Result = dtb::ModeWriteProbe::Result;
        QCOMPARE(probe.observe(true), Result::Pending);
        QCOMPARE(probe.observe(false), Result::Pending);
        QCOMPARE(probe.observe(false), Result::Rejected);
        probe.reset();
        QCOMPARE(probe.observe(false), Result::Pending);
        QCOMPARE(probe.observe(true), Result::Pending);
        QCOMPARE(probe.observe(true), Result::Retained);
    }

    void repeatedMakeSetKeepsEarlierAdaptersAlive() {
        dtb::MockHal mock;
        const auto first = mock.makeSet();
        const auto second = mock.makeSet();
        QVERIFY(first.thermal->setMode(dtb::ThermalMode::Custom));
        QVERIFY(second.thermal->setFanPercent(0x33, 40));
        QCOMPARE(mock.writes.size(), 2);
    }

    void autoAdvanceTimerStopsOnDestroyAndRestart() {
        int calls = 0;
        {
            dtb::MockHal mock;
            mock.setScenario([&](dtb::SystemSnapshot&, int) { ++calls; });
            mock.enableAutoAdvance(1);
            QTRY_VERIFY_WITH_TIMEOUT(calls > 1, 1000);
            calls = 0;
            mock.enableAutoAdvance(60000);
            QCOMPARE(calls, 1);
            QTest::qWait(25);
            QCOMPARE(calls, 1);
        }
        const int afterDestroy = calls;
        QTest::qWait(25);
        QCOMPARE(calls, afterDestroy);
    }

    void mockScenarioAndWriteContracts() {
        dtb::MockHal hal;
        hal.setScenario([](dtb::SystemSnapshot& s, int tick) {
            s.sensors.push_back({0x01, 70 + tick});
            s.fans.push_back({0x33, 2000 + tick * 100});
        });
        dtb::HalSet set = hal.makeSet();
        hal.advanceScenario();
        QCOMPARE(set.thermal->sensorTemp(0x01), 70);
        QCOMPARE(set.thermal->fanRpm(0x33), 2000);

        set.thermal->setFanPercent(0x33, 150);
        set.thermal->setFanPercent(0x33, -5);
        QCOMPARE(hal.writes[0].value, 100);
        QCOMPARE(hal.writes[1].value, 0);

        hal.thermalAvailable = false;
        QVERIFY(!set.thermal->available());
        QVERIFY(!set.thermal->setMode(dtb::ThermalMode::GMode));

        QVERIFY(set.charge->setMode(QStringLiteral("custom:55-80")));
        QCOMPARE(set.charge->currentMode(), QStringLiteral("custom"));
    }

    void nvapiAbiMatchesPublishedHeader() {
        QCOMPARE(sizeof(dtb::win::NvGpuThermalSettings), size_t(68));
        QCOMPARE(sizeof(dtb::win::NvGpuDynamicPstatesInfoEx), size_t(72));
        QCOMPARE(dtb::win::kIdGetThermalSettings, 0xE3640A56u);
        dtb::win::NvApi_GetThermalSettings_t call = [](void*, unsigned int index,
                                                       dtb::win::NvGpuThermalSettings* out) {
            out->sensor[0].currentTemp = 57;
            return index == 0 ? 0 : -1;
        };
        dtb::win::NvGpuThermalSettings out{};
        QCOMPARE(call(nullptr, 0, &out), 0);
        QCOMPARE(out.sensor[0].currentTemp, 57);
    }

    void awccProcessMatchingCoversV5AndV6() {
        QVERIFY(dtb::isAwccProcessName(QStringLiteral("AWCC.exe")));
        QVERIFY(dtb::isAwccProcessName(QStringLiteral("AWCCService.exe")));
        QVERIFY(dtb::isAwccProcessName(QStringLiteral("AWCCScheduler.exe")));
        QVERIFY(dtb::isAwccProcessName(QStringLiteral("AWCC.Background.Server.exe")));
        QVERIFY(dtb::isAwccProcessName(QStringLiteral("AWCC.Service.exe")));
        QVERIFY(dtb::isAwccProcessName(QStringLiteral("AWCCServiceController.exe")));
        QVERIFY(dtb::isAwccProcessName(QStringLiteral("AlienwareCommandCenter.exe")));
        QVERIFY(dtb::isAwccProcessName(QStringLiteral("AlienwareClientManagementService.exe")));
        QVERIFY(!dtb::isAwccProcessName(QStringLiteral("dell-toolbox.exe")));
        QVERIFY(!dtb::isAwccProcessName(QStringLiteral("DellPowerManager.exe")));
        QVERIFY(!dtb::isAwccProcessName(QStringLiteral("explorer.exe")));
        QVERIFY(!dtb::isAwccProcessName(QString()));
    }
};

QTEST_GUILESS_MAIN(TestHalContracts)
#include "test_hal_contracts.moc"
