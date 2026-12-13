#include <QApplication>
#include <QIcon>
#include <QStringList>
#include <cstdio>

#include "core/AppInfo.h"
#include "core/ConfigStore.h"
#include "core/Controller.h"
#include "core/Logger.h"
#include "ui/MainWindow.h"
#include "ui/Names.h"
#include "ui/Theme.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <shobjidl_core.h>

#include <string>

namespace {
// Windows silently drops tray balloons/toasts for Win32 apps without an
// explicit AppUserModelID. Call it before anything creates a tray icon.
void ensureAppUserModelId() {
    SetCurrentProcessExplicitAppUserModelID(L"dtb.delltoolbox");
}

// Register a friendly display name and icon for the toast source. Without
// this, Windows shows the raw AppUserModelID ("dtb.delltoolbox") on every
// notification instead of "Dell Toolbox".
void registerToastIdentity() {
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const std::wstring subkey = L"Software\\Classes\\AppUserModelId\\dtb.delltoolbox";
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                        &key, nullptr) != ERROR_SUCCESS)
        return;
    const std::wstring displayName = L"Dell Toolbox";
    RegSetValueExW(key, L"DisplayName", 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(displayName.c_str()),
                   static_cast<DWORD>((displayName.size() + 1) * sizeof(wchar_t)));
    const std::wstring iconUri = std::wstring(exePath) + L",0";
    RegSetValueExW(key, L"IconUri", 0, REG_SZ, reinterpret_cast<const BYTE*>(iconUri.c_str()),
                   static_cast<DWORD>((iconUri.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}

// This is a GUI-subsystem executable: cmd.exe starts it without console
// handles, so --doctor/--version printf output would vanish. Reattach to the
// parent console when there is one (nothing to do when launched from Explorer).
void attachParentConsole() {
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    FILE* dummy = nullptr;
    freopen_s(&dummy, "CONOUT$", "w", stdout);
    freopen_s(&dummy, "CONOUT$", "w", stderr);
    freopen_s(&dummy, "CONIN$", "r", stdin);
}
} // namespace

#endif

#ifdef DTB_HAL_WIN
#include "hal/win/WinHalFactory.h"
#else
#include "hal/mock/MockHal.h"
#endif

namespace {
void printDoctor() {
#ifdef DTB_HAL_WIN
    auto halOwner = dtb::win::createHalSet();
    const auto pass = [](bool ok, const char* name, const QString& note = {}) {
        std::printf("  %-24s: %s%s\n", name, ok ? "PASS" : "FAIL",
                    note.isEmpty() ? "" : (" (" + note + ")").toUtf8().constData());
    };
    BOOL isAdmin = FALSE;
    PSID adminGroup = nullptr;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&ntAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                 0, 0, 0, 0, 0, 0, &adminGroup)) {
        CheckTokenMembership(nullptr, adminGroup, &isAdmin);
        FreeSid(adminGroup);
    }
    pass(isAdmin, "administrator");
    const bool thermalOk = halOwner.set.thermal && halOwner.set.thermal->available();
    const int fanCount = thermalOk ? halOwner.set.thermal->enumerateFans().size() : 0;
    pass(thermalOk && fanCount > 0, "thermal (AWCC WMI)",
         thermalOk ? QStringLiteral("fans: %1").arg(fanCount) : QStringLiteral("WMI class missing"));
    if (thermalOk) {
        const auto cur = halOwner.set.thermal->readCurrentProfile();
        const QByteArray modeUtf8 =
            cur ? dtb::ui::thermalModeName(*cur).toUtf8() : QByteArrayLiteral("unknown (no readback)");
        std::printf("  %-24s: %s\n", "current thermal profile", modeUtf8.constData());
        std::printf("  %-24s: %d\n", "game shift latch", halOwner.set.thermal->readGameShiftLatch());
    }
    pass(halOwner.set.battery && halOwner.set.battery->available(), "battery (WMI)");
    pass(halOwner.set.gpu && halOwner.set.gpu->available(), "gpu (NVAPI)");
    pass(halOwner.set.load && halOwner.set.load->cpuLoadPercent() >= 0, "load (PDH)");
    auto* charge = halOwner.set.charge;
    pass(charge && charge->available(), "charging modes", charge ? charge->sourceName() : QString());
    if (charge && !charge->available()) {
        const QString reason = charge->unavailableReason();
        if (!reason.isEmpty())
            std::printf("    reason: %s\n", reason.toUtf8().constData());
    }
    if (charge && charge->available()) {
        const QString cur = charge->currentMode();
        std::printf("  %-24s: %s\n", "current charging mode",
                    cur.isEmpty() ? "unknown (no readback)" : cur.toUtf8().constData());
    }
    const QStringList classes = dtb::win::queryRelevantWmiClasses(halOwner);
    std::printf("  root\\WMI classes (battery/charge/thermal)\n");
    for (const QString& n : classes)
        std::printf("    %s\n", n.toUtf8().constData());
    if (classes.isEmpty())
        std::printf("    (none matched)\n");
    std::fflush(stdout);
#else
    std::printf("doctor: mock backend\n");
    std::printf("  thermal (AWCC WMI)   : SKIPPED (mock)\n");
    std::printf("  battery              : SKIPPED (mock)\n");
    std::printf("  gpu (NVAPI)          : SKIPPED (mock)\n");
    std::printf("  load (PDH)           : SKIPPED (mock)\n");
    std::printf("  charging modes       : SKIPPED (mock)\n");
    std::printf("  administrator        : SKIPPED (mock)\n");
#endif
}
} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
#ifdef Q_OS_WIN
    attachParentConsole();
    ensureAppUserModelId();
#endif
    QApplication::setApplicationName(dtb::app::kId);
#ifdef Q_OS_WIN
    registerToastIdentity();
#endif
    QApplication::setApplicationVersion(dtb::app::kVersion);
    QApplication::setOrganizationName(dtb::app::kId);
    const QStringList args = app.arguments();

    if (args.contains(QStringLiteral("--version"))) {
        std::printf("%s %s\n", dtb::app::kName, dtb::app::kVersion);
        return 0;
    }
    if (args.contains(QStringLiteral("--doctor"))) {
        printDoctor();
        return 0;
    }

    // Portable build: everything lives next to the executable.
    const QString base = QApplication::applicationDirPath();
    const bool verbose = args.contains(QStringLiteral("--verbose"));
    dtb::Logger::init(base + "/dell-toolbox.log", verbose ? dtb::Logger::debug : dtb::Logger::info);
    dtb::ConfigStore config(base + "/dell-toolbox.ini");
    if (!verbose)
        dtb::Logger::setLevel(static_cast<dtb::Logger::Level>(config.loadLogLevel()));
    dtbLog(info) << dtb::app::kName << dtb::app::kVersion << "starting";

#ifdef DTB_HAL_WIN
    auto halOwner = dtb::win::createHalSet();
    dtb::HalSet hal = halOwner.set;
#else
    // Linux dev/demo mode: scripted fake hardware.
    auto halOwner = std::make_unique<dtb::MockHal>();
    halOwner->setScenario([](dtb::SystemSnapshot& s, int tick) {
        s.sensors.push_back({0x01, 55 + (tick % 20)});
        s.sensors.push_back({0x06, 45 + (tick % 25)});
        s.fans.push_back({0x33, 2400});
        s.fans.push_back({0x32, 2100});
        s.gpu.utilPercent = 30 + (tick % 40);
        s.gpu.powerW = 28 + (tick % 22);
        s.cpuLoadPercent = 20 + (tick % 30);
        s.battery.present = true;
        s.battery.acOnline = true;
        s.battery.percent = 88;
        s.battery.healthPercent = 92;
        s.battery.cycleCount = 143;
        s.battery.designCapacityMWh = 51000;
        s.battery.fullChargeCapacityMWh = 46900;
        s.battery.remainingCapacityMWh = 44880;
        s.battery.voltageMV = 12500;
        s.battery.rateMW = -12400;
        s.battery.deviceName = "DELL PN1VN95";
        s.battery.vendor = "SMP";
    });
    halOwner->enableAutoAdvance(1000);
    dtb::HalSet hal = halOwner->makeSet();
#endif

    dtbLog(info) << "HAL ready";
    dtb::Controller controller(hal, &config);
    dtbLog(info) << "controller ready";
    dtb::ui::applyTheme(app);
    app.setWindowIcon(QIcon(QStringLiteral(":/res/icon-256.png")));
    dtb::ui::MainWindow window(hal, &controller, &config);
    dtbLog(info) << "ui ready";

    // Start minimized when requested via flag or the Settings toggle: keep the
    // window hidden (tray-only), matching the "Start minimized to tray" label
    // and the old --minimized behavior. showMinimized() would park a live
    // taskbar button instead; the tray's double-click showNormal() restores.
    const bool startMinimized = args.contains(QStringLiteral("--minimized")) || config.loadStartMinimized();
    if (!startMinimized)
        window.show();
    controller.start(1000);

    const int rc = app.exec();
    controller.stop();
    return rc;
}
