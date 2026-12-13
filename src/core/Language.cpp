#include "core/Language.h"

#include <QCoreApplication>
#include <QDir>
#include <QLocale>

#include "core/ConfigStore.h"
#include "core/Logger.h"

namespace dtb {

Language& Language::instance() {
    static Language language;
    return language;
}

const char* Language::configKey(Id id) {
    switch (id) {
    case Id::Chinese:
        return "zh_CN";
    case Id::English:
        return "en";
    case Id::System:
        break;
    }
    return "system";
}

Language::Id Language::idFromConfig(const QString& key) {
    if (key == QLatin1String("zh_CN"))
        return Id::Chinese;
    if (key == QLatin1String("en"))
        return Id::English;
    return Id::System;
}

QString Language::resolve(const QString& requested) {
    if (requested == QLatin1String("zh_CN") || requested == QLatin1String("en"))
        return requested;
    // Follow the Windows UI language: any Chinese variant (zh_CN, zh_SG,
    // zh_Hans_*) gets the Simplified Chinese catalog, everything else English.
    const QString system = QLocale::system().name();
    return system.startsWith(QLatin1String("zh")) ? QStringLiteral("zh_CN") : QStringLiteral("en");
}

QString Language::displayName(Id id) {
    switch (id) {
    case Id::Chinese:
        return tr("Simplified Chinese");
    case Id::English:
        return tr("English");
    case Id::System:
        break;
    }
    return tr("Follow system");
}

bool Language::install(const QString& locale) {
    if (m_appTranslator) {
        QCoreApplication::removeTranslator(m_appTranslator);
        delete m_appTranslator;
        m_appTranslator = nullptr;
    }
    if (m_qtTranslator) {
        QCoreApplication::removeTranslator(m_qtTranslator);
        delete m_qtTranslator;
        m_qtTranslator = nullptr;
    }
    m_effective = locale;

    if (locale == QLatin1String("en")) {
        // Source language: no catalog needed, just normalise number/date formats.
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
        return true;
    }

    auto* appTranslator = new QTranslator;
    if (!appTranslator->load(QStringLiteral(":/i18n/dell-toolbox_%1.qm").arg(locale))) {
        delete appTranslator;
        dtbLog(warn) << "language: application catalog missing for" << locale;
        return false;
    }
    QCoreApplication::installTranslator(appTranslator);
    m_appTranslator = appTranslator;

    // Qt's own strings: standard buttons in QMessageBox / QInputDialog, plus
    // the widgets' built-in context menus. windeployqt ships either the split
    // "qtbase_<locale>.qm" or the merged "qt_<locale>.qm" - accept both.
    auto* qtTranslator = new QTranslator;
    const QDir exeDir(QCoreApplication::applicationDirPath());
    const QString translationsDir = exeDir.filePath(QStringLiteral("translations"));
    const bool qtLoaded =
        qtTranslator->load(QStringLiteral("qtbase_%1").arg(locale), translationsDir)
        || qtTranslator->load(QStringLiteral("qt_%1").arg(locale), translationsDir);
    if (qtLoaded) {
        QCoreApplication::installTranslator(qtTranslator);
        m_qtTranslator = qtTranslator;
    } else {
        delete qtTranslator; // optional: the app catalog alone is still usable
    }

    QLocale::setDefault(QLocale(locale));
    return true;
}

void Language::applyFromConfig(ConfigStore* config) {
    const Id wanted = config ? Language::idFromConfig(config->loadLanguage()) : Id::System;
    const QString target = resolve(Language::configKey(wanted));
    const bool changed = !m_installedOnce || target != m_effective;
    m_id = wanted;
    m_installedOnce = true;
    if (!install(target)) {
        // Fall back to the source language rather than mixing catalogs.
        install(QStringLiteral("en"));
    }
    if (changed)
        emit languageChanged();
}

void Language::setId(Id id, ConfigStore* config) {
    if (config)
        config->saveLanguage(configKey(id));
    m_id = id;
    const QString wanted = resolve(configKey(id));
    const bool changed = wanted != m_effective;
    if (!install(wanted)) {
        install(QStringLiteral("en"));
    }
    m_installedOnce = true;
    if (changed)
        emit languageChanged();
}

} // namespace dtb
