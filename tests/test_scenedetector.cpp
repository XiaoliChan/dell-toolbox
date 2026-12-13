#include <QtTest>

#include "core/SceneDetector.h"

using namespace dtb;

namespace {
SystemSnapshot snap(int gpuUtil, const QString& proc = {}) {
    SystemSnapshot s;
    s.gpu.utilPercent = gpuUtil;
    s.foregroundProcess = proc;
    return s;
}
} // namespace

class TestSceneDetector : public QObject {
    Q_OBJECT

private slots:
    void entersAfterGpuDebounce() {
        SceneDetector d(SceneParams{});
        for (int i = 0; i < 9; ++i)
            d.onTick(snap(62));
        QVERIFY(!d.inScene());
        d.onTick(snap(62));
        QVERIFY(d.inScene());
        QCOMPARE(d.trigger(), QStringLiteral("gpu"));
    }

    void dipResetsEnterStreak() {
        SceneDetector d(SceneParams{});
        for (int i = 0; i < 5; ++i)
            d.onTick(snap(62));
        d.onTick(snap(50));
        for (int i = 0; i < 4; ++i)
            d.onTick(snap(62));
        QVERIFY(!d.inScene());
    }

    void exitsAfterFallBelowExitThreshold() {
        SceneDetector d(SceneParams{});
        for (int i = 0; i < 10; ++i)
            d.onTick(snap(62));
        QVERIFY(d.inScene());
        for (int i = 0; i < 29; ++i)
            d.onTick(snap(50));
        QVERIFY(d.inScene());
        d.onTick(snap(50));
        QVERIFY(!d.inScene());
        QVERIFY(d.trigger().isEmpty());
    }

    void sustainsBetweenExitAndEnterThresholds() {
        SceneDetector d(SceneParams{});
        for (int i = 0; i < 10; ++i)
            d.onTick(snap(62));
        for (int i = 0; i < 100; ++i)
            d.onTick(snap(58)); // below enter(60) but above exit(55)
        QVERIFY(d.inScene());
    }

    void processMatchEntersAndSustainsScene() {
        SceneParams p;
        p.gameProcesses = {"  \"C:\\Games\\game.exe\"  "};
        SceneDetector d(p);
        for (int i = 0; i < 10; ++i)
            d.onTick(snap(0, "\"C:/x/Game.EXE\""));
        QVERIFY(d.inScene());
        QCOMPARE(d.trigger(), QStringLiteral("process:game.exe"));
        for (int i = 0; i < 100; ++i)
            d.onTick(snap(0, "game.exe"));
        QVERIFY(d.inScene());
        d.reset();
        QVERIFY(!d.inScene());
        QVERIFY(d.trigger().isEmpty());
    }

    void disablingImmediatelyExitsScene() {
        SceneDetector d(SceneParams{});
        for (int i = 0; i < 10; ++i)
            d.onTick(snap(80));
        QVERIFY(d.inScene());
        SceneParams disabled = d.params();
        disabled.enabled = false;
        d.setParams(disabled);
        QVERIFY(!d.inScene());
        QVERIFY(d.trigger().isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestSceneDetector)
#include "test_scenedetector.moc"
