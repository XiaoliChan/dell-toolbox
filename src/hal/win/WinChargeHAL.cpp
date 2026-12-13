#include "hal/win/WinChargeHAL.h"

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>

#include "core/Logger.h"

namespace dtb::win {
namespace {

bool isPasswordBlocked(int exitCode) {
    return exitCode == 65 || exitCode == 58 || exitCode == 66 || exitCode == 67;
}

QString acpiModeToKey(unsigned char m) {
    switch (m) {
    case DellAcpiChannel::ChargeStandard:
        return QStringLiteral("standard");
    case DellAcpiChannel::ChargeExpress:
        return QStringLiteral("express");
    case DellAcpiChannel::ChargePredominatelyAc:
        return QStringLiteral("primacuse");
    case DellAcpiChannel::ChargeAuto:
        return QStringLiteral("adaptive");
    case DellAcpiChannel::ChargeCustom:
        return QStringLiteral("custom");
    case DellAcpiChannel::ChargeLongLife:
        return QStringLiteral("longlife");
    case DellAcpiChannel::ChargeAdvanced:
        return QStringLiteral("advanced");
    default:
        return {};
    }
}

unsigned char keyToAcpiMode(const QString& key) {
    if (key == QLatin1String("standard"))
        return DellAcpiChannel::ChargeStandard;
    if (key == QLatin1String("express"))
        return DellAcpiChannel::ChargeExpress;
    if (key == QLatin1String("primacuse"))
        return DellAcpiChannel::ChargePredominatelyAc;
    if (key == QLatin1String("adaptive"))
        return DellAcpiChannel::ChargeAuto;
    if (key == QLatin1String("custom"))
        return DellAcpiChannel::ChargeCustom;
    return 0;
}
} // namespace

WinChargeHAL::WinChargeHAL(std::shared_ptr<DellAcpiChannel> acpi)
    : m_acpi(acpi ? std::move(acpi) : std::make_shared<DellAcpiChannel>()) {
    m_acpi->initialize();
    if (m_acpi->valid()) {
        m_source = QStringLiteral("dell-acpi");
        return;
    }
    QStringList roots;
    for (const char* env : {"ProgramFiles(x86)", "ProgramFiles"}) {
        const QString base = qEnvironmentVariable(env);
        if (!base.isEmpty())
            roots.append(QDir::cleanPath(base + QStringLiteral("/Dell/Command Configure/X86_64")));
    }
    for (const QString& root : roots) {
        const QString candidate = root + "/cctk.exe";
        if (QFile::exists(candidate)) {
            m_cctkPath = candidate;
            m_source = QStringLiteral("cctk");
            return;
        }
    }
    m_reason = QStringLiteral(
        "No Dell ACPI-WMI channel and no Dell Command Configure (cctk) found; "
        "charging modes unavailable on this machine");
}

QList<IChargeThresholdHAL::Mode> WinChargeHAL::modes() {
    if (m_modesCached)
        return m_cachedModes;
    QList<Mode> all = {{"Adaptive", "adaptive"},
                       {"Standard", "standard"},
                       {"Express", "express"},
                       {"Primarily AC Use", "primacuse"},
                       {"Custom", "custom"}};
    if (m_source == QLatin1String("dell-acpi")) {
        // Keep only modes the BIOS reports as supported.
        DellAcpiChannel::ChargeState state;
        if (m_acpi->getChargeState(state) && state.error == 0 && state.capability != 0) {
            QList<Mode> filtered;
            for (const Mode& entry : all) {
                const unsigned char byte = keyToAcpiMode(entry.cctkValue);
                unsigned int bit = 0;
                switch (byte) {
                case DellAcpiChannel::ChargeStandard:
                    bit = DellAcpiChannel::CapStandard;
                    break;
                case DellAcpiChannel::ChargeExpress:
                    bit = DellAcpiChannel::CapExpress;
                    break;
                case DellAcpiChannel::ChargePredominatelyAc:
                    bit = DellAcpiChannel::CapPredominatelyAc;
                    break;
                case DellAcpiChannel::ChargeAuto:
                    bit = DellAcpiChannel::CapAuto;
                    break;
                case DellAcpiChannel::ChargeCustom:
                    bit = DellAcpiChannel::CapCustom;
                    break;
                default:
                    break;
                }
                if (bit == 0 || (state.capability & bit))
                    filtered.append(entry);
            }
            if (!filtered.isEmpty()) {
                m_cachedModes = filtered;
                m_modesCached = true;
                return m_cachedModes;
            }
        }
        // Do not negatively cache the unfiltered fallback if ACPI read failed transiently.
        return all;
    }
    m_cachedModes = all;
    m_modesCached = true;
    return m_cachedModes;
}

int WinChargeHAL::runCctk(const QStringList& args, QString* stdoutText) {
    QProcess process;
    process.start(m_cctkPath, args);
    if (!process.waitForFinished(15000))
        return -1;
    if (stdoutText)
        *stdoutText = QString::fromUtf8(process.readAllStandardOutput());
    return process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
}

QString WinChargeHAL::currentMode() {
    if (m_source == QLatin1String("dell-acpi")) {
        DellAcpiChannel::ChargeState state;
        if (!m_acpi->getChargeState(state) || state.error != 0) {
            dtbLog(warn) << "charge state read failed: ok=" << m_acpi->valid()
                         << "error=" << state.error << "mode=" << state.mode;
            return {};
        }
        const QString key = acpiModeToKey(static_cast<unsigned char>(state.mode));
        if (key.isEmpty()) {
            dtbLog(info) << "unmapped current charging mode byte:" << state.mode;
        }
        return key;
    }
    if (m_source == QLatin1String("cctk")) {
        if (!m_cctkUsable)
            return {};
        QString out;
        const int code = runCctk({"--PrimaryBattChargeCfg"}, &out);
        if (isPasswordBlocked(code)) {
            m_reason = QStringLiteral("BIOS setup password blocks cctk changes");
            m_cctkUsable = false;
            return {};
        }
        if (code != 0)
            return {};
        static const QRegularExpression re("PrimaryBattChargeCfg\\s*=\\s*([A-Za-z]+)");
        const auto match = re.match(out);
        return match.hasMatch() ? match.captured(1).toLower() : QString();
    }
    return {};
}

bool WinChargeHAL::setMode(const QString& value) {
    QString key = value;
    int start = 0, stop = 0;
    if (value.startsWith(QLatin1String("custom:"))) {
        const auto match = QRegularExpression("^custom:([0-9]{1,3})-([0-9]{1,3})$").match(value);
        if (!match.hasMatch())
            return false;
        key = QStringLiteral("custom");
        start = match.captured(1).toInt();
        stop = match.captured(2).toInt();
        if (start < 50 || start > 95 || stop > 100 || stop - start < 5)
            return false;
    } else if (key == QLatin1String("custom")) {
        return false; // Never write zero/uninitialized custom thresholds.
    }
    const unsigned char mode = keyToAcpiMode(key);
    if (mode == 0)
        return false;
    if (m_source == QLatin1String("dell-acpi"))
        return m_acpi->setChargeMode(mode, start, stop);
    if (m_source == QLatin1String("cctk")) {
        if (!m_cctkUsable)
            return false;
        const int code = runCctk({"--PrimaryBattChargeCfg=" + value}, nullptr);
        if (isPasswordBlocked(code)) {
            m_reason = QStringLiteral("BIOS setup password blocks cctk changes");
            m_cctkUsable = false;
            return false;
        }
        return code == 0;
    }
    return false;
}

QString WinChargeHAL::sourceName() const {
    if (m_source == QLatin1String("dell-acpi"))
        return QStringLiteral("dell-acpi (%1)").arg(m_acpi->transport());
    return m_source;
}

bool WinChargeHAL::available() {
    return m_source == QLatin1String("dell-acpi") || (m_source == QLatin1String("cctk") && m_cctkUsable);
}

} // namespace dtb::win
