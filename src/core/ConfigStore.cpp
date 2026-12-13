#include "core/ConfigStore.h"

namespace dtb {

ConfigStore::ConfigStore(const QString& iniPath) : m_s(iniPath, QSettings::IniFormat) {}

QString ConfigStore::readCommaString(const QString& key) const {
    const QVariant v = m_s.value(key);
    // QSettings::IniFormat parses unquoted comma-separated values as QStringList;
    // QVariant(QStringList).toString() returns "", so join explicitly.
    if (v.typeId() == QMetaType::QStringList)
        return v.toStringList().join(QLatin1Char(','));
    return v.toString();
}

QList<QPair<int, int>> ConfigStore::parsePointList(const QString& text) {
    QList<QPair<int, int>> pts;
    const auto tokens = text.split(',', Qt::SkipEmptyParts);
    for (const QString& tok : tokens) {
        const int colon = tok.indexOf(':');
        if (colon <= 0)
            return {};
        bool okT = false, okP = false;
        const int t = tok.left(colon).toInt(&okT);
        const int p = tok.mid(colon + 1).toInt(&okP);
        if (!okT || !okP)
            return {};
        pts.append({t, p});
    }
    return pts;
}

QString ConfigStore::formatPointList(const QList<QPair<int, int>>& pts) {
    QStringList out;
    for (const auto& tp : pts)
        out.append(QString::number(tp.first) + ':' + QString::number(tp.second));
    return out.join(',');
}

ThermalMode ConfigStore::loadMode() {
    const int v = m_s.value("dtb/mode", 0).toInt();
    switch (v) {
    case 0:
        return ThermalMode::Balanced;
    case 1:
        return ThermalMode::GMode;
    case 2:
        return ThermalMode::Custom;
    case 3:
        return ThermalMode::Quiet;
    case 4:
        return ThermalMode::Cool;
    case 5:
        return ThermalMode::Performance;
    default:
        return ThermalMode::Balanced;
    }
}

void ConfigStore::saveMode(ThermalMode m) {
    int v = 0;
    switch (m) {
    case ThermalMode::GMode:
        v = 1;
        break;
    case ThermalMode::Custom:
        v = 2;
        break;
    case ThermalMode::Quiet:
        v = 3;
        break;
    case ThermalMode::Cool:
        v = 4;
        break;
    case ThermalMode::Performance:
        v = 5;
        break;
    default:
        v = 0;
        break;
    }
    m_s.setValue("dtb/mode", v);
}

int ConfigStore::loadFanBoost(FanId fan) {
    return qBound(0, m_s.value(QStringLiteral("dtb/fanboost/%1").arg(fan), 0).toInt(), 100);
}

void ConfigStore::saveFanBoost(FanId fan, int percent) {
    m_s.setValue(QStringLiteral("dtb/fanboost/%1").arg(fan), qBound(0, percent, 100));
}

FanCurve ConfigStore::loadCurve(FanId fan) {
    const QString key = "dtb/fan/" + QString::number(fan) + "/curve";
    const QString raw = readCommaString(key);
    if (!raw.isEmpty()) {
        FanCurve c;
        c.setPoints(parsePointList(raw));
        if (c.valid())
            return c;
    }
    return FanCurve::defaultCurve();
}

void ConfigStore::saveCurve(FanId fan, const FanCurve& curve) {
    if (!curve.valid())
        return; // never persist an invalid curve
    m_s.setValue("dtb/fan/" + QString::number(fan) + "/curve", formatPointList(curve.points()));
}

void ConfigStore::saveCurve(FanId fan, const QList<QPair<int, int>>& pts) {
    FanCurve c;
    c.setPoints(pts);
    saveCurve(fan, c);
}

SceneParams ConfigStore::loadSceneParams() {
    SceneParams p;
    auto readClampedInt = [&](const char* key, int def, int lo, int hi) {
        const QVariant v = m_s.value(key);
        if (!v.isValid())
            return def;
        bool ok = false;
        const int parsed = v.toInt(&ok);
        return ok ? qBound(lo, parsed, hi) : def;
    };
    p.enabled = m_s.value("dtb/scene/enabled", p.enabled).toBool();
    p.gpuEnterThreshold = readClampedInt("dtb/scene/gpuEnter", p.gpuEnterThreshold, 20, 100);
    p.gpuExitThreshold = readClampedInt("dtb/scene/gpuExit", p.gpuExitThreshold, 10, 95);
    if (p.gpuExitThreshold > p.gpuEnterThreshold)
        p.gpuExitThreshold = p.gpuEnterThreshold;
    p.enterDebounceS = readClampedInt("dtb/scene/enterDebounce", p.enterDebounceS, 1, 600);
    p.exitDebounceS = readClampedInt("dtb/scene/exitDebounce", p.exitDebounceS, 1, 600);
    p.gameProcesses = readCommaString(QStringLiteral("dtb/scene/processes")).split(QLatin1Char(','), Qt::SkipEmptyParts);
    return p;
}

void ConfigStore::saveSceneParams(const SceneParams& p) {
    m_s.setValue("dtb/scene/enabled", p.enabled);
    m_s.setValue("dtb/scene/gpuEnter", p.gpuEnterThreshold);
    m_s.setValue("dtb/scene/gpuExit", p.gpuExitThreshold);
    m_s.setValue("dtb/scene/enterDebounce", p.enterDebounceS);
    m_s.setValue("dtb/scene/exitDebounce", p.exitDebounceS);
    m_s.setValue("dtb/scene/processes", p.gameProcesses.join(','));
}

QList<ConfigStore::ManualProfile> ConfigStore::loadManualProfiles() {
    QList<ManualProfile> out;
    const QStringList raw = m_s.value("dtb/manual/profiles").toString().split(';', Qt::SkipEmptyParts);
    for (const QString& entry : raw) {
        const QStringList parts = entry.split('|');
        if (parts.size() != 3)
            continue;
        ManualProfile p;
        p.name = parts[0];
        p.pl1W = parts[1].toInt();
        p.pl2W = parts[2].toInt();
        if (!p.name.isEmpty() && p.pl1W > 0 && p.pl2W > 0)
            out.append(p);
    }
    return out;
}

void ConfigStore::saveManualProfiles(const QList<ManualProfile>& profiles) {
    QStringList raw;
    for (const ManualProfile& p : profiles)
        raw.append(QStringLiteral("%1|%2|%3").arg(p.name).arg(p.pl1W).arg(p.pl2W));
    m_s.setValue("dtb/manual/profiles", raw.join(';'));
}

bool ConfigStore::loadStartMinimized() { return m_s.value("dtb/startMinimized", false).toBool(); }

void ConfigStore::saveStartMinimized(bool on) { m_s.setValue("dtb/startMinimized", on); }

bool ConfigStore::loadPowerPlanSync() { return m_s.value("dtb/powerPlanSync", true).toBool(); }

void ConfigStore::savePowerPlanSync(bool on) { m_s.setValue("dtb/powerPlanSync", on); }

bool ConfigStore::loadForceControl() { return m_s.value("dtb/forceControl", false).toBool(); }

void ConfigStore::saveForceControl(bool on) { m_s.setValue("dtb/forceControl", on); }

bool ConfigStore::loadAutostart() { return m_s.value("dtb/autostart", false).toBool(); }

void ConfigStore::saveAutostart(bool on) { m_s.setValue("dtb/autostart", on); }

int ConfigStore::loadLogLevel() { return qBound(0, m_s.value("dtb/logLevel", 1).toInt(), 3); }

void ConfigStore::saveLogLevel(int level) { m_s.setValue("dtb/logLevel", qBound(0, level, 3)); }

QString ConfigStore::loadLanguage() {
    const QString v = m_s.value("dtb/language", QStringLiteral("system")).toString();
    return (v == QLatin1String("zh_CN") || v == QLatin1String("en")) ? v : QStringLiteral("system");
}

void ConfigStore::saveLanguage(const QString& key) { m_s.setValue("dtb/language", key); }

void ConfigStore::resetToDefaults() {
    m_s.clear();
    m_s.sync();
}

} // namespace dtb
