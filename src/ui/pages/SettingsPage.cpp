#include "ui/pages/SettingsPage.h"

#include <QComboBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include "core/AppInfo.h"
#include "core/Autostart.h"
#include "core/Language.h"
#include "core/Logger.h"
#include "ui/Theme.h"
#include "ui/widgets/Card.h"
#include "ui/widgets/WheelGuard.h"

namespace dtb::ui {

SettingsPage::SettingsPage(HalSet hal, Controller* controller, ConfigStore* config, QWidget* parent)
    : QWidget(parent), m_hal(hal), m_controller(controller), m_config(config) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(16);
    auto* title = new QLabel(tr("Settings"), this);
    title->setObjectName(QStringLiteral("pageTitle"));
    layout->addWidget(title);
    layout->addWidget(buildGeneralCard());
    layout->addWidget(buildAboutCard());
    layout->addStretch(1);
    // The log-level combo must not change under a scroll gesture, like every
    // other page's sliders/spin boxes/combos.
    WheelGuard::apply(this);
}

QWidget* SettingsPage::buildGeneralCard() {
    auto* box = new Card(tr("General"), this);
    auto* form = new QGridLayout;
    form->setHorizontalSpacing(16);

    auto* autostartLabel = new QLabel(tr("Start with Windows"), box);
    auto* autostart = new QPushButton(m_config->loadAutostart() ? tr("Enabled") : tr("Disabled"), box);
    autostart->setObjectName(QStringLiteral("ghostButton"));
    autostart->setCheckable(true);
    autostart->setChecked(m_config->loadAutostart());
    connect(autostart, &QPushButton::toggled, this, &SettingsPage::onAutostartToggled);

    auto* minLabel = new QLabel(tr("Start minimized to tray"), box);
    auto* startMin = new QPushButton(m_config->loadStartMinimized() ? tr("Enabled") : tr("Disabled"), box);
    startMin->setObjectName(QStringLiteral("ghostButton"));
    startMin->setCheckable(true);
    startMin->setChecked(m_config->loadStartMinimized());
    connect(startMin, &QPushButton::toggled, this, [this, startMin](bool on) {
        startMin->setText(on ? tr("Enabled") : tr("Disabled"));
        m_config->saveStartMinimized(on);
    });

    auto* languageLabel = new QLabel(tr("Interface language"), box);
    m_language = new QComboBox(box);
    m_language->addItem(Language::displayName(Language::Id::System), int(Language::Id::System));
    m_language->addItem(Language::displayName(Language::Id::Chinese), int(Language::Id::Chinese));
    m_language->addItem(Language::displayName(Language::Id::English), int(Language::Id::English));
    m_language->setCurrentIndex(
        m_language->findData(int(Language::idFromConfig(m_config->loadLanguage()))));
    connect(m_language, &QComboBox::currentIndexChanged, this, &SettingsPage::onLanguageChanged);

    auto* planSyncLabel = new QLabel(tr("Thermal profiles switch the Windows power plan"), box);
    auto* planSync = new QPushButton(m_config->loadPowerPlanSync() ? tr("Enabled") : tr("Disabled"), box);
    planSync->setObjectName(QStringLiteral("ghostButton"));
    planSync->setCheckable(true);
    planSync->setChecked(m_config->loadPowerPlanSync());
    connect(planSync, &QPushButton::toggled, this, [this, planSync](bool on) {
        planSync->setText(on ? tr("Enabled") : tr("Disabled"));
        m_config->savePowerPlanSync(on);
        m_controller->setPowerPlanSyncEnabled(on);
    });

    auto* takeControlLabel = new QLabel(tr("Take control even when AWCC is detected"), box);
    auto* takeControl = new QPushButton(m_config->loadForceControl() ? tr("Enabled") : tr("Disabled"), box);
    takeControl->setObjectName(QStringLiteral("ghostButton"));
    takeControl->setCheckable(true);
    takeControl->setChecked(m_config->loadForceControl());
    connect(takeControl, &QPushButton::toggled, this, [this, takeControl](bool on) {
        takeControl->setText(on ? tr("Enabled") : tr("Disabled"));
        m_config->saveForceControl(on);
        m_controller->notifyCoexistenceChanged();
    });

    connect(m_controller, &Controller::configReloaded, this, [this, autostart, startMin, planSync, takeControl] {
        const auto sync = [](QPushButton* button, bool on) {
            const QSignalBlocker block(button);
            button->setChecked(on);
            button->setText(on ? tr("Enabled") : tr("Disabled"));
        };
        sync(autostart, m_config->loadAutostart());
        sync(startMin, m_config->loadStartMinimized());
        sync(planSync, m_config->loadPowerPlanSync());
        sync(takeControl, m_config->loadForceControl());
    });

    auto* logLabel = new QLabel(tr("Log level"), box);
    m_logLevel = new QComboBox(box);
    m_logLevel->addItems({tr("Debug"), tr("Info"), tr("Warning"), tr("Error")});
    m_logLevel->setCurrentIndex(m_config->loadLogLevel());
    connect(m_logLevel, &QComboBox::currentIndexChanged, this, &SettingsPage::onLogLevelChanged);

    auto* resetLabel = new QLabel(tr("Configuration"), box);
    auto* reset = new QPushButton(tr("Restore defaults"), box);
    connect(reset, &QPushButton::clicked, this, &SettingsPage::onResetDefaults);

    form->addWidget(autostartLabel, 0, 0);
    form->addWidget(autostart, 0, 1);
    form->addWidget(minLabel, 1, 0);
    form->addWidget(startMin, 1, 1);
    form->addWidget(languageLabel, 2, 0);
    form->addWidget(m_language, 2, 1);
    form->addWidget(planSyncLabel, 3, 0);
    form->addWidget(planSync, 3, 1);
    form->addWidget(takeControlLabel, 4, 0);
    form->addWidget(takeControl, 4, 1);
    form->addWidget(logLabel, 5, 0);
    form->addWidget(m_logLevel, 5, 1);
    form->addWidget(resetLabel, 6, 0);
    form->addWidget(reset, 6, 1);
    form->setColumnStretch(2, 1);
    box->bodyLayout()->addLayout(form);
    return box;
}

QWidget* SettingsPage::buildAboutCard() {
    auto* box = new Card(tr("About"), this);
    auto* layout = box->bodyLayout();
    auto* name = new QLabel(
        QStringLiteral("%1 %2").arg(QLatin1String(dtb::app::kName), QLatin1String(dtb::app::kVersion)), box);
    name->setObjectName(QStringLiteral("cardValue"));
    auto* license = new QLabel(
        tr("GPLv3 - <a href=\"%1\">source</a>").arg(QLatin1String(dtb::app::kRepoUrl)), box);
    license->setOpenExternalLinks(true);
    auto* translation = new QLabel(
        tr("Unofficial Simplified Chinese localization. Based on %1 %2 by XiaoliChan.")
            .arg(QLatin1String(dtb::app::kName), QLatin1String(dtb::app::kVersion)),
        box);
    translation->setObjectName(QStringLiteral("cardCaption"));
    wrapLabel(translation);
    layout->addWidget(name);
    layout->addWidget(license);
    layout->addWidget(translation);
    return box;
}

void SettingsPage::onAutostartToggled(bool on) {
    auto* button = qobject_cast<QPushButton*>(sender());
    const bool previous = m_config->loadAutostart();
    const bool ok = dtb::Autostart::setEnabled(on);
    const bool actual = ok ? on : previous;
    if (button) {
        const QSignalBlocker block(button);
        button->setChecked(actual);
        button->setText(actual ? tr("Enabled") : tr("Disabled"));
        button->setToolTip(ok ? QString() : tr("Could not update Windows startup task."));
    }
    m_config->saveAutostart(actual);
}

void SettingsPage::onLanguageChanged(int index) {
    if (!m_language || index < 0)
        return;
    const auto id = static_cast<Language::Id>(m_language->itemData(index).toInt());
    dtbLog(info) << "ui: language set to" << Language::configKey(id);
    // Persists the choice, installs the catalog and emits languageChanged();
    // main() rebuilds the window so every string is re-evaluated.
    Language::instance().setId(id, m_config);
}

void SettingsPage::onLogLevelChanged(int index) {
    m_config->saveLogLevel(index);
    Logger::setLevel(static_cast<Logger::Level>(qBound(0, index, 3)));
    dtbLog(info) << "log level set to" << index;
}

void SettingsPage::onResetDefaults() {
    const bool previousAutostart = m_config->loadAutostart();
    const bool removed = !previousAutostart || dtb::Autostart::setEnabled(false);
    m_config->resetToDefaults();
    if (!removed) m_config->saveAutostart(previousAutostart);
    m_logLevel->setCurrentIndex(1);
    Logger::setLevel(Logger::info);
    // Re-reads mode/curves/boosts/scene into the running loop and
    // emits configReloaded() so every page refreshes its controls.
    m_controller->reloadFromConfig();
    // The reset also dropped the language choice: follow the system again
    // (rebuilds the window when the effective language changes).
    Language::instance().applyFromConfig(m_config);
}

} // namespace dtb::ui
