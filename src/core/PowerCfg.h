#pragma once

#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QVector>

namespace dtb {

// One "GUID: <guid> (<name>) [*]" line of `powercfg /list` or
// `powercfg /getactivescheme` output.
struct PowerPlanEntry {
    QString guid;
    QString name;
    bool active = false;
};

// powercfg can take seconds: callers run it through QProcess asynchronously
// and feed readAllStandardOutput() here (never block the UI thread).
inline QVector<PowerPlanEntry> parsePowerPlans(const QString& powerCfgOutput) {
    // Match the GUID shape + "(name)" rather than the literal "GUID: " label:
    // localized powercfg output ("GUID du mode d'alimentation : ...",
    // "Energieschema-GUID: ...") does not contain the English label.
    static const QRegularExpression kPlanRe(QStringLiteral(
        "([0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12})\\s+\\(([^)]+)\\)"));
    QVector<PowerPlanEntry> plans;
    const QStringList lines = powerCfgOutput.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& rawLine : lines) {
        const QString trimmed = rawLine.trimmed();
        const auto m = kPlanRe.match(trimmed);
        if (m.hasMatch())
            plans.append({m.captured(1), m.captured(2), trimmed.endsWith(QLatin1Char('*'))});
    }
    return plans;
}

} // namespace dtb
