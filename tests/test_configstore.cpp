#include <QTemporaryFile>
#include <QtTest>

#include "core/ConfigStore.h"
#include "core/FanCurve.h"

using namespace dtb;

namespace {
QString tempIniPath() {
    QTemporaryFile f;
    f.open();
    const QString path = f.fileName() + ".ini";
    f.close();
    return path;
}
} // namespace

class TestConfigStore : public QObject {
    Q_OBJECT

private slots:
    void freshFileGivesDefaults() {
        const QString path = tempIniPath();
        ConfigStore c(path);
        QCOMPARE(c.loadMode(), ThermalMode::Balanced);
        QCOMPARE(c.loadCurve(0x33).points(), FanCurve::defaultCurve().points());

        const SceneParams sp = c.loadSceneParams();
        QCOMPARE(sp.gpuEnterThreshold, 60);
        QCOMPARE(sp.gpuExitThreshold, 55);
        QCOMPARE(sp.enterDebounceS, 10);
        QCOMPARE(sp.exitDebounceS, 30);
        QVERIFY(sp.gameProcesses.isEmpty());

        QVERIFY(!c.loadAutostart());
        QCOMPARE(c.loadLogLevel(), 1);
    }

    void roundtrip() {
        const QString path = tempIniPath();
        {
            ConfigStore c(path);
            c.saveMode(ThermalMode::Custom);
            c.saveCurve(0x33, {{80, 80}, {45, 35}, {65, 55}}); // unsorted input persisted sorted
            SceneParams sp;
            sp.gpuEnterThreshold = 65;
            sp.gpuExitThreshold = 58;
            sp.enterDebounceS = 12;
            sp.exitDebounceS = 25;
            sp.gameProcesses = {"game.exe", "steam.exe"};
            c.saveSceneParams(sp);
            c.saveAutostart(true);
            c.saveLogLevel(2);
        }
        ConfigStore c(path);
        QCOMPARE(c.loadMode(), ThermalMode::Custom);
        const QList<QPair<int, int>> savedCurve{{45, 35}, {65, 55}, {80, 80}};
        QCOMPARE(c.loadCurve(0x33).points(), savedCurve);

        const SceneParams sp = c.loadSceneParams();
        QCOMPARE(sp.gpuEnterThreshold, 65);
        QCOMPARE(sp.gpuExitThreshold, 58);
        QCOMPARE(sp.enterDebounceS, 12);
        QCOMPARE(sp.exitDebounceS, 25);
        QCOMPARE(sp.gameProcesses, QStringList({"game.exe", "steam.exe"}));

        QVERIFY(c.loadAutostart());
        QCOMPARE(c.loadLogLevel(), 2);
    }

    void corruptValuesFallBackToDefaults() {
        const QString path = tempIniPath();
        {
            QSettings raw(path, QSettings::IniFormat);
            raw.setValue("dtb/mode", 42);
            raw.setValue("dtb/fan/51/curve", "garbage,not:numbers");
            raw.setValue("dtb/scene/gpuEnter", "notanumber");
            raw.setValue("dtb/scene/gpuExit", 95);
            raw.setValue("dtb/logLevel", 99);
            raw.sync();
        }
        ConfigStore c(path);
        QCOMPARE(c.loadMode(), ThermalMode::Balanced);
        QCOMPARE(c.loadCurve(0x33).points(), FanCurve::defaultCurve().points());
        const SceneParams sp = c.loadSceneParams();
        QCOMPARE(sp.gpuEnterThreshold, 60);
        QCOMPARE(sp.gpuExitThreshold, 60); // clamped <= gpuEnterThreshold
        QCOMPARE(c.loadLogLevel(), 3);
    }

    void unquotedCommaIniValuesParseCleanly() {
        const QString path = tempIniPath();
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
            f.write("[dtb]\n"
                    "fan/51/curve=45:35,75:80\n"
                    "scene/processes=alpha.exe,beta.exe\n");
        }
        ConfigStore c(path);
        const QList<QPair<int, int>> expected{{45, 35}, {75, 80}};
        QCOMPARE(c.loadCurve(0x33).points(), expected);
        QCOMPARE(c.loadSceneParams().gameProcesses, QStringList({"alpha.exe", "beta.exe"}));
    }

    void invalidCurveIsNotPersisted() {
        const QString path = tempIniPath();
        ConfigStore c(path);
        c.saveCurve(0x33, {{50, 40}, {50, 60}}); // duplicate x
        QCOMPARE(c.loadCurve(0x33).points(), FanCurve::defaultCurve().points());
    }
};

QTEST_GUILESS_MAIN(TestConfigStore)
#include "test_configstore.moc"
