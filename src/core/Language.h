#pragma once

#include <QObject>
#include <QString>
#include <QTranslator>

namespace dtb {

class ConfigStore;

// Loads the Qt translation catalogs (.qm) at runtime and switches between the
// system language and an explicit user choice.
//
// The catalogs are compiled into the executable as Qt resources
// (":/i18n/dell-toolbox_<locale>.qm"); Qt's own base translations
// (qtbase_<locale>.qm, deployed next to the executable by windeployqt) are
// loaded as well so standard dialog buttons are localised too. English is the
// source language, so it needs no catalog.
class Language : public QObject {
    Q_OBJECT
public:
    enum class Id {
        System = 0, // follow the Windows UI language
        Chinese = 1,
        English = 2,
    };

    static Language& instance();

    // Reads the persisted choice and installs the matching catalogs.
    // Emits languageChanged() when the effective UI language differs from the
    // one currently installed.
    void applyFromConfig(ConfigStore* config);

    // Persists `id`, installs its catalogs and emits languageChanged() when the
    // effective UI language actually changes.
    void setId(Id id, ConfigStore* config);

    Id id() const { return m_id; }

    // Locale name of the language currently in effect ("zh_CN" or "en").
    QString effectiveLocale() const { return m_effective; }

    // Label for the Settings combo box, translated into the UI language that is
    // currently loaded.
    static QString displayName(Id id);

    static const char* configKey(Id id); // persisted value for ConfigStore
    static Id idFromConfig(const QString& key);

signals:
    void languageChanged();

private:
    explicit Language(QObject* parent = nullptr) : QObject(parent) {}

    // Installs the catalogs for `locale` ("en" removes every translator).
    // Returns true when the requested locale is now active.
    bool install(const QString& locale);
    static QString resolve(const QString& requested); // System -> OS language

    Id m_id = Id::System;
    QString m_effective;
    QTranslator* m_appTranslator = nullptr;
    QTranslator* m_qtTranslator = nullptr;
    bool m_installedOnce = false;
};

} // namespace dtb
