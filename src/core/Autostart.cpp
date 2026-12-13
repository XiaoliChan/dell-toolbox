#include "core/Autostart.h"

#include "core/Logger.h"

#ifdef Q_OS_WIN
#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#endif

namespace dtb {

#ifdef Q_OS_WIN

namespace {
constexpr const char* kTaskName = "DellToolbox";

QString exePathBackslashes() {
    return QCoreApplication::applicationFilePath().replace(QLatin1Char('/'), QLatin1Char('\\'));
}

QString processError(QProcess& proc, bool finished) {
    if (!finished)
        return QStringLiteral("timed out");
    const QString err = QString::fromLocal8Bit(proc.readAllStandardError()).trimmed();
    return err.isEmpty() ? QStringLiteral("exit code %1").arg(proc.exitCode()) : err;
}

bool runSchtasks(const QStringList& args, int timeoutMs, QString* errorOut = nullptr) {
    QProcess proc;
    proc.start(QStringLiteral("schtasks"), args);
    const bool finished = proc.waitForFinished(timeoutMs);
    if (!finished) {
        proc.kill();
        proc.waitForFinished(1000);
    }
    const bool ok = finished && proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
    if (!ok && errorOut)
        *errorOut = processError(proc, finished);
    return ok;
}

// Task XML in UTF-16 LE with BOM - the encoding Windows' own task exports
// use. schtasks' MSXML parser rejects UTF-8 declarations when paired with
// UTF-16 bytes; res/autostart-task.xml also sets StopIfGoingOnBatteries=false
// and ExecutionTimeLimit=PT0S, which schtasks CLI flags cannot express.
QString xmlForExe() {
    QFile templateFile(QStringLiteral(":/res/autostart-task.xml"));
    QString xml = templateFile.open(QIODevice::ReadOnly)
                      ? QString::fromUtf8(templateFile.readAll())
                      : QString();
    xml.replace(QStringLiteral("<!--EXE_FILE_PATH-->"), exePathBackslashes().toHtmlEscaped());
    xml.replace(QStringLiteral("encoding=\"UTF-8\""), QStringLiteral("encoding=\"UTF-16\""));
    return xml;
}

bool createViaXml(const QString& xml) {
    if (xml.isEmpty())
        return false;
    QTemporaryDir dir;
    if (!dir.isValid())
        return false;
    const QString xmlPath = dir.filePath(QStringLiteral("task.xml"));
    QFile out(xmlPath);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    // UTF-16 LE bytes + BOM; the declaration inside says UTF-16 to match.
    const QString text = QChar(0xFEFF) + xml;
    const qint64 byteLen = static_cast<qint64>(text.size()) * 2;
    if (out.write(reinterpret_cast<const char*>(text.constData()), byteLen) != byteLen || !out.flush())
        return false;
    out.close();
    QString err;
    if (runSchtasks({QStringLiteral("/create"), QStringLiteral("/tn"), kTaskName, QStringLiteral("/xml"),
                     xmlPath, QStringLiteral("/f")},
                    10000, &err))
        return true;
    dtbLog(warn) << "autostart: XML create failed:" << err;
    return false;
}
} // namespace

bool Autostart::setEnabled(bool on) {
    if (!on) {
        if (runSchtasks({QStringLiteral("/delete"), QStringLiteral("/tn"), kTaskName, QStringLiteral("/f")}, 5000))
            return true;
        // Treat an already-absent task as successfully disabled so UI toggles
        // and "Restore defaults" do not get stuck on Enabled.
        return !runSchtasks({QStringLiteral("/query"), QStringLiteral("/tn"), kTaskName}, 5000);
    }
    return createViaXml(xmlForExe());
}

#else

bool Autostart::setEnabled(bool) { return false; } // not applicable outside Windows

#endif

} // namespace dtb
