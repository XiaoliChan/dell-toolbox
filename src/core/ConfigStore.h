#pragma once

#include <QList>
#include <QPair>
#include <QSettings>
#include <QString>

#include "core/FanCurve.h"
#include "core/SceneDetector.h"
#include "core/Snapshot.h"

namespace dtb {

// Persistence for every user setting, one read/write pair per key group.
// All keys live under the `dtb/` prefix. Any corrupt or missing value falls
// back to the built-in defaults.
class ConfigStore {
public:
    explicit ConfigStore(const QString& iniPath);

    ThermalMode loadMode();
    void saveMode(ThermalMode m);

    FanCurve loadCurve(FanId fan);
    void saveCurve(FanId fan, const FanCurve& curve);
    void saveCurve(FanId fan, const QList<QPair<int, int>>& pts);
    int loadFanBoost(FanId fan); // 0 = follow the mode curve (auto)
    void saveFanBoost(FanId fan, int percent);

    SceneParams loadSceneParams();
    void saveSceneParams(const SceneParams& p);

    // Named manual power-limit draft profiles ("Profile 1", pl1/pl2 watts).
    struct ManualProfile {
        QString name;
        int pl1W = 45;
        int pl2W = 54;
    };
    QList<ManualProfile> loadManualProfiles();
    void saveManualProfiles(const QList<ManualProfile>& profiles);

    bool loadStartMinimized();
    void saveStartMinimized(bool on);
    bool loadPowerPlanSync(); // thermal profiles also switch the Windows power plan
    void savePowerPlanSync(bool on);

    bool loadForceControl(); // take over even when AWCC processes are detected
    void saveForceControl(bool on);

    bool loadAutostart();
    void saveAutostart(bool on);

    int loadLogLevel();
    void saveLogLevel(int level); // 0 debug, 1 info, 2 warn, 3 error

    // UI language: "system" (follow Windows), "zh_CN" or "en".
    QString loadLanguage();
    void saveLanguage(const QString& key);

    void resetToDefaults();

    static QList<QPair<int, int>> parsePointList(const QString& text);
    static QString formatPointList(const QList<QPair<int, int>>& pts);

private:
    QString readCommaString(const QString& key) const;
    QSettings m_s;
};

} // namespace dtb
