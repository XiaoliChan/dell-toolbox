#include "hal/win/WinHalFactory.h"

#include <windows.h>
#include <tlhelp32.h>

#include "hal/win/DellAcpiChannel.h"
#include "hal/win/WinBatteryHAL.h"
#include "hal/win/WinChargeHAL.h"
#include "hal/win/WinGpuHAL.h"
#include "hal/win/WinLoadHAL.h"
#include "hal/win/WinThermalHAL.h"
#include "hal/win/WmiConnection.h"

namespace dtb::win {
namespace {

// Detect resident official AWCC processes that write the same WMI thermal
// interface so Dell Toolbox can yield to passive monitor-only mode.
bool isAwccRunning() {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W entry = {};
    entry.dwSize = sizeof(entry);
    bool running = false;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            const QString name = QString::fromWCharArray(entry.szExeFile).toLower();
            if (name == QLatin1String("awcc.exe") || name == QLatin1String("awccservice.exe")
                || name == QLatin1String("awccscheduler.exe")
                || name.startsWith(QLatin1String("alienware"))) {
                running = true;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return running;
}

QString querySystemModel() {
    WmiConnection cimv2(L"ROOT\\CIMV2");
    if (!cimv2.valid())
        return {};
    QString model;
    cimv2.execQuery(L"SELECT Model FROM Win32_ComputerSystem", [&](IWbemClassObject* obj) {
        if (model.isEmpty())
            model = WmiConnection::readStringProp(obj, L"Model").value_or(QString());
    });
    return model;
}

} // namespace

WinHalSet::WinHalSet() = default;
WinHalSet::~WinHalSet() = default;
WinHalSet::WinHalSet(WinHalSet&&) noexcept = default;
WinHalSet& WinHalSet::operator=(WinHalSet&&) noexcept = default;

WinHalSet createHalSet() {
    WinHalSet out;
    out.wmiRoot = std::make_shared<WmiConnection>(L"ROOT\\WMI");
    out.acpi = std::make_shared<DellAcpiChannel>(out.wmiRoot);
    out.acpi->initialize();

    out.thermal = std::make_unique<WinThermalHAL>(out.wmiRoot, out.acpi);
    out.battery = std::make_unique<WinBatteryHAL>(out.wmiRoot);
    out.gpu = std::make_unique<WinGpuHAL>();
    out.load = std::make_unique<WinLoadHAL>();
    out.charge = std::make_unique<WinChargeHAL>(out.acpi);

    out.set.thermal = out.thermal.get();
    out.set.battery = out.battery.get();
    out.set.gpu = out.gpu.get();
    out.set.load = out.load.get();
    out.set.charge = out.charge.get();
    out.set.systemModel = querySystemModel();
    out.set.isConflictingAppRunning = &isAwccRunning;
    return out;
}

QStringList queryRelevantWmiClasses(const WinHalSet& halSet) {
    QStringList classes;
    if (!halSet.wmiRoot || !halSet.wmiRoot->valid())
        return classes;
    halSet.wmiRoot->execQuery(L"SELECT * FROM meta_class", [&](IWbemClassObject* obj) {
        const auto name = WmiConnection::readStringProp(obj, L"__CLASS");
        if (!name || name->isEmpty())
            return;
        const QString& n = *name;
        if (n.contains(QLatin1String("Battery"), Qt::CaseInsensitive)
            || n.contains(QLatin1String("Charge"), Qt::CaseInsensitive)
            || n.contains(QLatin1String("Thermal"), Qt::CaseInsensitive)
            || n == QLatin1String("BFn") || n == QLatin1String("BDat")
            || n == QLatin1String("WMI_Query") || n.contains(QLatin1String("AWCC")))
            classes.append(n);
    });
    classes.sort();
    return classes;
}

} // namespace dtb::win
