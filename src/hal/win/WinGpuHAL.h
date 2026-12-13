#pragma once

#include <QElapsedTimer>
#include <QString>

#include "core/Snapshot.h"
#include "hal/HalInterfaces.h"
#include "hal/win/NvApiTypes.h"

namespace dtb::win {

// NVIDIA GPU readings via nvapi64.dll / nvml.dll loaded strictly from System32.
// Power-limit writes are not implemented in v1.
class WinGpuHAL : public IGpuHAL {
public:
    WinGpuHAL();
    ~WinGpuHAL() override;

    GpuInfo read() override;
    bool setPowerLimitW(int watts) override;
    bool available() override;

private:
    bool ensureLoaded();
    int readPowerW();

    using NvmlInitV2_t = int (*)();
    using NvmlShutdown_t = int (*)();
    using NvmlDeviceGetHandleByIndexV2_t = int (*)(unsigned int, void**);
    using NvmlDeviceGetPowerUsage_t = int (*)(void*, unsigned int*);

    void* m_nvapi = nullptr;
    void* m_gpuHandle = nullptr;
    bool m_nvapiMissing = false;
    bool m_nvapiInited = false;
    QElapsedTimer m_nvapiRetryTimer;
    NvApi_GetDynamicPstatesInfoEx_t m_fnPstates = nullptr;
    NvApi_GetThermalSettings_t m_fnThermal = nullptr;
    int (*m_fnUnload)() = nullptr;

    void* m_nvml = nullptr;
    bool m_nvmlMissing = false;
    bool m_nvmlInited = false;
    QElapsedTimer m_nvmlRetryTimer;
    NvmlInitV2_t m_fnNvmlInit = nullptr;
    NvmlShutdown_t m_fnNvmlShutdown = nullptr;
    NvmlDeviceGetHandleByIndexV2_t m_fnNvmlHandle = nullptr;
    NvmlDeviceGetPowerUsage_t m_fnNvmlPower = nullptr;
};

} // namespace dtb::win
