#include "hal/win/WinGpuHAL.h"

#include <windows.h>

namespace dtb::win {
namespace {
constexpr qint64 kRetryBackoffMs = 30'000;
constexpr unsigned int kNvApiThermalTargetAll = 15u;
constexpr int kNvmlErrorUninitialized = 1;
constexpr int kNvmlErrorGpuIsLost = 15;

template <typename Fn>
Fn query(void* module, unsigned int id) {
    const auto queryInterface = reinterpret_cast<NvApi_QueryInterface_t>(
        GetProcAddress(static_cast<HMODULE>(module), "nvapi_QueryInterface"));
    if (!queryInterface)
        return nullptr;
    return reinterpret_cast<Fn>(queryInterface(id));
}
} // namespace

WinGpuHAL::WinGpuHAL() = default;

WinGpuHAL::~WinGpuHAL() {
    if (m_nvml) {
        if (m_nvmlInited && m_fnNvmlShutdown)
            m_fnNvmlShutdown();
        FreeLibrary(static_cast<HMODULE>(m_nvml));
    }
    if (m_nvapi) {
        if (m_nvapiInited && m_fnUnload)
            m_fnUnload();
        FreeLibrary(static_cast<HMODULE>(m_nvapi));
    }
}

bool WinGpuHAL::available() { return ensureLoaded(); }

bool WinGpuHAL::ensureLoaded() {
    if (m_gpuHandle)
        return true;
    if (m_nvapiMissing)
        return false;
    if (m_nvapiRetryTimer.isValid() && m_nvapiRetryTimer.elapsed() < kRetryBackoffMs)
        return false;

    if (!m_nvapi) {
        HMODULE module = LoadLibraryExW(L"nvapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) {
            m_nvapiMissing = true;
            return false; // no NVIDIA driver present; not an error on hybrid GPUs
        }
        m_nvapi = module;
    }

    if (!m_nvapiInited) {
        auto init = query<NvApi_Initialize_t>(m_nvapi, kIdInitialize);
        if (!init || init() != 0) {
            m_nvapiRetryTimer.start();
            return false;
        }
        m_nvapiInited = true;
        m_fnUnload = query<int (*)()>(m_nvapi, kIdUnload);
        m_fnPstates = query<NvApi_GetDynamicPstatesInfoEx_t>(m_nvapi, kIdGetDynamicPstatesInfoEx);
        m_fnThermal = query<NvApi_GetThermalSettings_t>(m_nvapi, kIdGetThermalSettings);
    }

    auto enumerate = query<NvApi_EnumPhysicalGPUs_t>(m_nvapi, kIdEnumPhysicalGPUs);
    if (!enumerate) {
        m_nvapiRetryTimer.start();
        return false;
    }
    void* handles[64] = {};
    unsigned int count = 0;
    if (enumerate(handles, &count) != 0 || count == 0) {
        m_nvapiRetryTimer.start();
        return false;
    }
    m_gpuHandle = handles[0];
    return true;
}

GpuInfo WinGpuHAL::read() {
    GpuInfo info;
    if (!ensureLoaded())
        return info;

    if (m_fnPstates) {
        NvGpuDynamicPstatesInfoEx ex = {};
        ex.version = sizeof(ex) | 0x10000; // MAKE_NVAPI_VERSION(..., 1)
        if (m_fnPstates(m_gpuHandle, &ex) == 0 && (ex.util[0].present & 1u) && ex.util[0].percentage <= 100)
            info.utilPercent = static_cast<int>(ex.util[0].percentage);
    }
    if (m_fnThermal) {
        NvGpuThermalSettings ts = {};
        ts.version = sizeof(ts) | 0x20000; // MAKE_NVAPI_VERSION(..., 2)
        if (m_fnThermal(m_gpuHandle, kNvApiThermalTargetAll, &ts) == 0 && ts.count >= 1 && ts.count <= 3) {
            for (unsigned int i = 0; i < ts.count; ++i) {
                if (ts.sensor[i].target == 1) {
                    info.tempC = ts.sensor[i].currentTemp;
                    break;
                }
            }
        }
    }
    info.powerW = readPowerW();
    return info;
}

// Power draw comes from NVML (nvml.dll ships with the NVIDIA driver).
int WinGpuHAL::readPowerW() {
    if (m_nvmlMissing)
        return -1;
    if (!m_nvmlInited && m_nvmlRetryTimer.isValid() && m_nvmlRetryTimer.elapsed() < kRetryBackoffMs)
        return -1;
    if (!m_nvml) {
        m_nvml = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!m_nvml) {
            m_nvmlMissing = true;
            return -1;
        }
        auto mod = static_cast<HMODULE>(m_nvml);
        m_fnNvmlInit = reinterpret_cast<NvmlInitV2_t>(GetProcAddress(mod, "nvmlInit_v2"));
        m_fnNvmlShutdown = reinterpret_cast<NvmlShutdown_t>(GetProcAddress(mod, "nvmlShutdown"));
        m_fnNvmlHandle = reinterpret_cast<NvmlDeviceGetHandleByIndexV2_t>(
            GetProcAddress(mod, "nvmlDeviceGetHandleByIndex_v2"));
        m_fnNvmlPower = reinterpret_cast<NvmlDeviceGetPowerUsage_t>(
            GetProcAddress(mod, "nvmlDeviceGetPowerUsage"));
        if (!m_fnNvmlInit || !m_fnNvmlHandle || !m_fnNvmlPower) {
            m_nvmlMissing = true;
            return -1;
        }
    }
    if (!m_nvmlInited) {
        if (m_fnNvmlInit() != 0) {
            m_nvmlRetryTimer.start();
            return -1;
        }
        m_nvmlInited = true;
    }
    void* device = nullptr;
    int rc = m_fnNvmlHandle(0, &device);
    if (rc != 0) {
        if (rc == kNvmlErrorUninitialized || rc == kNvmlErrorGpuIsLost) {
            if (m_fnNvmlShutdown)
                m_fnNvmlShutdown();
            m_nvmlInited = false;
            m_nvmlRetryTimer.start();
        }
        return -1;
    }
    unsigned int milliwatts = 0;
    rc = m_fnNvmlPower(device, &milliwatts);
    if (rc != 0) {
        if (rc == kNvmlErrorUninitialized || rc == kNvmlErrorGpuIsLost) {
            if (m_fnNvmlShutdown)
                m_fnNvmlShutdown();
            m_nvmlInited = false;
            m_nvmlRetryTimer.start();
        }
        return -1;
    }
    return static_cast<int>(milliwatts / 1000);
}

bool WinGpuHAL::setPowerLimitW(int watts) {
    Q_UNUSED(watts);
    return false; // v1: read-only GPU backend
}

} // namespace dtb::win
