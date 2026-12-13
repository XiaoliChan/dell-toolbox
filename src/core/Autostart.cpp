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

QString createError(QProcess& proc) {
    const QString err = proc.readAllStandardError().trimmed();
    return err.isEmpty() ? QStringLiteral("exit code %1").arg(proc.exitCode()) : err;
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
    const QString xmlPath = dir.filePath(QStringLiteral("task.xml"));
    QFile out(xmlPath);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    // UTF-16 LE bytes + BOM; the declaration inside says UTF-16 to match.
    const QString text = QChar(0xFEFF) + xml;
    out.write(reinterpret_cast<const char*>(text.constData()),
              int(text.size() * 2));
    out.close();
    QProcess create;
    create.start(QStringLiteral("schtasks"),
                 {QStringLiteral("/create"), QStringLiteral("/tn"), kTaskName, QStringLiteral("/xml"), xmlPath,
                  QStringLiteral("/f")});
    const bool finished = create.waitForFinished(10000);
    if (finished && create.exitStatus() == QProcess::NormalExit && create.exitCode() == 0)
        return true;
    dtbLog(warn) << "autostart: XML create failed:" << createError(create);
    return false;
}
} // namespace

bool Autostart::setEnabled(bool on) {
    if (!on) {
        QProcess remove;
        remove.start(QStringLiteral("schtasks"),
                     {QStringLiteral("/delete"), QStringLiteral("/tn"), kTaskName, QStringLiteral("/f")});
        return remove.waitForFinished(5000) && remove.exitStatus() == QProcess::NormalExit
               && remove.exitCode() == 0;
    }
    return createViaXml(xmlForExe());
}

#else

bool Autostart::setEnabled(bool) { return false; } // not applicable outside Windows

#endif

} // namespace dtb
