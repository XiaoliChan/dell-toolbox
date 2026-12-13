#include <QApplication>
#include <QIcon>
#include <QStringList>
#include <QTimer>
#include <cstdio>
#include <cstring>
#include <memory>

#include "core/AppInfo.h"
#include "core/ConfigStore.h"
#include "core/Controller.h"
#include "core/Language.h"
#include "core/Logger.h"
#include "ui/MainWindow.h"
#include "ui/Names.h"
#include "ui/Theme.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <shobjidl_core.h>

#include <string>

namespace {
// Windows requires AppUserModelID to be set before any HWND / tray icon is created.
void ensureAppUserModelId() {
    SetCurrentProcessExplicitAppUserModelID(L"dtb.delltoolbox");
}

// Register a friendly display name and icon for the toast source.
void registerToastIdentity() {
    wchar_t exePath[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH)
        return;
    const std::wstring subkey = L"Software\\Classes\\AppUserModelId\\dtb.delltoolbox";
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                        &key, nullptr) != ERROR_SUCCESS)
        return;
    const std::wstring displayName = L"Dell Toolbox";
    RegSetValueExW(key, L"DisplayName", 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(displayName.c_str()),
                   static_cast<DWORD>((displayName.size() + 1) * sizeof(wchar_t)));
    const std::wstring iconUri = std::wstring(exePath, len) + L",0";
    RegSetValueExW(key, L"IconUri", 0, REG_SZ, reinterpret_cast<const BYTE*>(iconUri.c_str()),
                   static_cast<DWORD>((iconUri.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
}

// GUI-subsystem executable: attach to parent console for CLI queries without
// clobbering redirected file/pipe handles (e.g. `--doctor > doctor.txt`).
void attachParentConsole() {
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    FILE* dummy = nullptr;
    if (GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_UNKNOWN)
        freopen_s(&dummy, "CONOUT$", "w", stdout);
    if (GetFileType(GetStdHandle(STD_ERROR_HANDLE)) == FILE_TYPE_UNKNOWN)
        freopen_s(&dummy, "CONOUT$", "w", stderr);
    if (GetFileType(GetStdHandle(STD_INPUT_HANDLE)) == FILE_TYPE_UNKNOWN)
        freopen_s(&dummy, "CONIN$", "r", stdin);
}

struct SingleInstanceGuard {
    HANDLE mutex = nullptr;
    bool acquired = false;
    SingleInstanceGuard() {
        mutex = CreateMutexW(nullptr, FALSE, L"Local\\dtb.delltoolbox.singleinstance");
        acquired = mutex != nullptr && GetLastError() != ERROR_ALREADY_EXISTS;
    }
    ~SingleInstanceGuard() {
        if (mutex)
            CloseHandle(mutex);
    }
    SingleInstanceGuard(const SingleInstanceGuard&) = delete;
    SingleInstanceGuard& operator=(const SingleInstanceGuard&) = delete;
};
} // namespace

#endif

#ifdef DTB_HAL_WIN
#include "hal/win/WinHalFactory.h"
#else
#include "hal/mock/MockHal.h"
#endif

namespace {
bool hasCliArg(int argc, char* argv[], const char* flag) {
    for (int i = 1; i < argc; ++i)
        if (std::strcmp(argv[i], flag) == 0)
            return true;
    return false;
}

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
    // Ensure at least one system timer tick elapsed since WinLoadHAL primed PDH.
    Sleep(50);
    pass(halOwner.set.load && halOwner.set.load->cpuLoadPercent() >= 0, "load (PDH)");
    auto* charge = halOwner.set.charge;
    // Probe currentMode() before reporting availability so runtime cctk BIOS
    // password blocks populate unavailableReason() and flip available() to false.
    const QString curCharge = (charge && charge->available()) ? charge->currentMode() : QString();
    const bool chargeOk = charge && charge->available();
    pass(chargeOk, "charging modes", charge ? charge->sourceName() : QString());
    if (charge && !chargeOk) {
        const QString reason = charge->unavailableReason();
        if (!reason.isEmpty())
            std::printf("    reason: %s\n", reason.toUtf8().constData());
    }
    if (chargeOk) {
        std::printf("  %-24s: %s\n", "current charging mode",
                    curCharge.isEmpty() ? "unknown (no readback)" : curCharge.toUtf8().constData());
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
    const bool cliOnly = hasCliArg(argc, argv, "--version") || hasCliArg(argc, argv, "--doctor");
#ifdef Q_OS_WIN
    ensureAppUserModelId();
    if (cliOnly)
        attachParentConsole();
#endif
    QApplication app(argc, argv);
    QApplication::setApplicationName(dtb::app::kId);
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

#ifdef Q_OS_WIN
    SingleInstanceGuard singleInstance;
    if (!singleInstance.acquired)
        return 0;
    registerToastIdentity();
#endif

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

    // Translation catalogs must be installed before the first widget is built.
    dtb::Language::instance().applyFromConfig(&config);

    const bool startMinimized = args.contains(QStringLiteral("--minimized")) || config.loadStartMinimized();

    auto makeWindow = [&]() { return new dtb::ui::MainWindow(hal, &controller, &config); };
    std::unique_ptr<dtb::ui::MainWindow> window(makeWindow());
    dtbLog(info) << "ui ready";

    // Language switch: rebuild the whole window so every label/tr() string is
    // re-evaluated against the freshly installed catalog. Deferred to the next
    // event-loop turn because the request originates inside a widget that is
    // about to be destroyed.
    QObject::connect(&dtb::Language::instance(), &dtb::Language::languageChanged, &app, [&] {
        QTimer::singleShot(0, &app, [&] {
            dtb::ui::MainWindow* fresh = makeWindow();
            fresh->show();
            window->hide();
            window->deleteLater();
            window.reset(fresh);
            dtbLog(info) << "language switched to" << dtb::Language::instance().effectiveLocale();
        });
    });

    if (!startMinimized)
        window->show();
    controller.start(1000);

    const int rc = app.exec();
    controller.stop();
    controller.restoreBalancedOnExit();
    dtb::Logger::shutdown();
    return rc;
}
