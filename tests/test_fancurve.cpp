#include <QtTest>

#include "core/BaselinePolicy.h"
#include "core/FanCurve.h"
#include "core/Snapshot.h"

using namespace dtb;

namespace {
SystemSnapshot snapTemps(int cpuT, int gpuT) {
    SystemSnapshot s;
    s.sensors.push_back({0x01, cpuT});
    s.sensors.push_back({0x06, gpuT});
    return s;
}
} // namespace

class TestFanCurve : public QObject {
    Q_OBJECT

private slots:
    void defaultCurveIsValid() { QVERIFY(FanCurve::defaultCurve().valid()); }

    void interpolationMidpoint() {
        const auto c = FanCurve::defaultCurve();
        // Segment (60,45)-(75,65): 70C -> 45 + 20*(10/15) = 58.33 -> 58
        QCOMPARE(c.percentFor(70, false), 58);
    }

    void clampsBelowFirstAndAboveLastPoint() {
        const auto c = FanCurve::defaultCurve();
        QCOMPARE(c.percentFor(10, false), 30);
        QCOMPARE(c.percentFor(30, false), 30);
        QCOMPARE(c.percentFor(120, false), 100);
    }

    void fallingEdgeAppliesHysteresis() {
        auto c = FanCurve::defaultCurve();
        QCOMPARE(c.hysteresisC, 3);
        // Segment (40,30)-(60,45), dx=20 dy=15:
        // rising 45C -> 30 + (75+10)/20 = 34; falling 45C evaluates 48C -> 30 + (120+10)/20 = 36
        QCOMPARE(c.percentFor(45, false), 34);
        QCOMPARE(c.percentFor(45, true), 36);
    }

    void setPointsSortsByTemperature() {
        FanCurve c;
        c.setPoints({{95, 100}, {40, 30}, {60, 45}});
        QCOMPARE(c.points().size(), 3);
        QVERIFY(c.valid());
        QCOMPARE(c.points().first().first, 40);
    }

    void rejectsDuplicateX() {
        FanCurve c;
        c.setPoints({{50, 40}, {50, 60}});
        QVERIFY(!c.valid());
        QCOMPARE(c.percentFor(50, false), 100); // invalid curve fails fans open
    }

    void rejectsOutOfRangeY() {
        FanCurve c;
        c.setPoints({{40, 30}, {60, 101}});
        QVERIFY(!c.valid());
    }

    void rejectsSinglePoint() {
        FanCurve c;
        c.setPoints({{40, 30}});
        QVERIFY(!c.valid());
    }

    void rejectsExtremeTemperaturesAndRoundsDescendingSymmetrically() {
        FanCurve bad;
        bad.setPoints({{-2000000000, 30}, {2000000000, 100}});
        QVERIFY(!bad.valid());
        QCOMPARE(bad.percentFor(50, false), 100);

        FanCurve desc;
        desc.setPoints({{40, 80}, {60, 40}});
        QCOMPARE(desc.percentFor(50, false), 60);
    }

    void tempOfRejectsFailedSensorReadings() {
        SystemSnapshot s;
        s.sensors.push_back({0x01, 82});
        s.sensors.push_back({0x06, -1}); // read failed this tick
        QCOMPARE(s.tempOf(0x01).value_or(-999), 82);
        QVERIFY(!s.tempOf(0x06).has_value());
        QVERIFY(!s.tempOf(0x99).has_value());
    }

    void baselineEmitsModeAndCustomFanSpeeds() {
        BaselinePolicy p;
        p.setMode(ThermalMode::Custom);
        p.setFanCurve(0x33, 0x01, FanCurve::defaultCurve());

        ControlTargets t = p.compute(snapTemps(70, 40));
        QCOMPARE(t.mode.value_or(ThermalMode::GMode), ThermalMode::Custom);
        QCOMPARE(t.fanPercent.value(0x33), 58);

        // Cooling from 50C to 45C retains extra airflow (+3C hysteresis -> 48C).
        p.compute(snapTemps(50, 40));
        t = p.compute(snapTemps(45, 40));
        QCOMPARE(t.fanPercent.value(0x33), 36);
        QVERIFY(t.fanPercent.value(0x33) >= FanCurve::defaultCurve().percentFor(45, false));
    }

    void baselineNonCustomModeLeavesFansToBios() {
        BaselinePolicy p;
        p.setMode(ThermalMode::Balanced);
        p.setFanCurve(0x33, 0x01, FanCurve::defaultCurve());
        const ControlTargets t = p.compute(snapTemps(70, 40));
        QCOMPARE(t.mode.value_or(ThermalMode::Custom), ThermalMode::Balanced);
        QVERIFY(t.fanPercent.isEmpty());
    }

    void baselineInvalidSensorRunsFanFull() {
        BaselinePolicy p;
        p.setMode(ThermalMode::Custom);
        p.setFanCurve(0x33, 0x01, FanCurve::defaultCurve());
        const ControlTargets t = p.compute(SystemSnapshot{});
        QCOMPARE(t.fanPercent.value(0x33), 100);
    }
};

QTEST_GUILESS_MAIN(TestFanCurve)
#include "test_fancurve.moc"
