#include "NVMLWrapper.hpp"
#include <algorithm>

namespace {
    // Plain C-style SEH wrappers (no C++ objects with destructors so MSVC /EHsc allows __try/__except cleanly).
    // Protects against Access Violations (0xc0000005) inside nvml.dll when nvlddmkm performs a TDR reset or loses the GPU.
    int SafeNvmlInit(int (*pfnInit)(), bool* outCrashed) {
        *outCrashed = false;
        __try {
            return pfnInit();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            *outCrashed = true;
            return -1;
        }
    }

    int SafeNvmlShutdown(int (*pfnShutdown)(), bool* outCrashed) {
        *outCrashed = false;
        __try {
            return pfnShutdown();
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            *outCrashed = true;
            return -1;
        }
    }

    int SafeNvmlGetHandle(int (*pfnGetHandle)(unsigned int, void**), unsigned int index,
                          void** outHandle, bool* outCrashed) {
        *outCrashed = false;
        *outHandle = nullptr;
        __try {
            return pfnGetHandle(index, outHandle);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            *outHandle = nullptr;
            *outCrashed = true;
            return -1;
        }
    }

    int SafeNvmlGetName(int (*pfnGetName)(void*, char*, unsigned int), void* handle,
                        char* buf, unsigned int bufLen, bool* outCrashed) {
        *outCrashed = false;
        __try {
            return pfnGetName(handle, buf, bufLen);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            *outCrashed = true;
            return -1;
        }
    }

    int SafeNvmlQuery(int (*pfnUtil)(void*, void*), int (*pfnTemp)(void*, int, unsigned int*),
                      void* handle, void* outUtil, unsigned int* outTemp, bool* outCrashed) {
        *outCrashed = false;
        *outTemp = 0;
        __try {
            int rc = pfnUtil(handle, outUtil);
            if (rc != 0) {
                return rc;
            }
            if (pfnTemp(handle, 0, outTemp) != 0) {
                *outTemp = 0;
            }
            return 0;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            *outTemp = 0;
            *outCrashed = true;
            return -1;
        }
    }
}

NVMLWrapper::NVMLWrapper() = default;

NVMLWrapper::~NVMLWrapper() {
    Shutdown();
}

bool NVMLWrapper::IsFatalNvmlError(int rc) {
    switch (rc) {
        case NVML_ERROR_UNINITIALIZED:
        case NVML_ERROR_INVALID_ARGUMENT:
        case NVML_ERROR_NOT_FOUND:
        case NVML_ERROR_OPERATING_SYSTEM:
        case NVML_ERROR_GPU_IS_LOST:
        case NVML_ERROR_RESET_REQUIRED:
        case NVML_ERROR_UNKNOWN:
            return true;
        default:
            return false;
    }
}

void NVMLWrapper::ScheduleRetry(ULONGLONG minDelayMs) {
    ULONGLONG delay = std::max(m_retryDelayMs, minDelayMs);
    m_nextRetryMs = GetTickCount64() + delay;
    m_retryDelayMs = std::min(delay * 2, MAX_RETRY_DELAY_MS);
}

void NVMLWrapper::HandleSehFault() {
    // Do NOT call nvmlShutdown() or FreeLibrary() after an SEH fault inside nvml.dll,
    // because the faulting thread may have left an internal DLL lock held or corrupted state.
    m_moduleTainted = true;
    m_initialized = false;
    m_nvmlInited = false;
    m_deviceHandle = nullptr;
    ++m_consecutiveSehCrashes;

    if (m_consecutiveSehCrashes >= MAX_SEH_CRASHES) {
        m_circuitBroken = true;
    } else {
        ScheduleRetry(SEH_RETRY_DELAY_MS);
    }
}

void NVMLWrapper::PrepareForReinit() {
    m_circuitBroken = false;
    m_consecutiveErrors = 0;
    m_consecutiveSehCrashes = 0;
    m_retryDelayMs = INITIAL_RETRY_DELAY_MS;
    m_nextRetryMs = 0;

    if (m_moduleTainted) {
        // Keep the module pinned; only clear handles so Initialize() re-acquires fresh state under SEH
        m_initialized = false;
        m_nvmlInited = false;
        m_deviceHandle = nullptr;
    } else if (m_hModule || m_nvmlInited || m_initialized) {
        Shutdown();
    }
}

bool NVMLWrapper::Initialize() {
    if (m_initialized && m_deviceHandle) {
        return true;
    }
    if (m_circuitBroken) {
        return false;
    }

    if (!m_hModule) {
        // Try loading nvml.dll from standard system paths first
        m_hModule = LoadLibraryW(L"nvml.dll");
        if (!m_hModule) {
            // Fallback to default NVIDIA NVSMI installation folder
            m_hModule = LoadLibraryW(L"C:\\Program Files\\NVIDIA Corporation\\NVSMI\\nvml.dll");
        }
        if (!m_hModule) {
            ScheduleRetry(MAX_RETRY_DELAY_MS);
            return false;
        }

        // Resolve function addresses
        m_pfnInit = reinterpret_cast<nvmlInit_t>(GetProcAddress(m_hModule, "nvmlInit_v2"));
        if (!m_pfnInit) {
            m_pfnInit = reinterpret_cast<nvmlInit_t>(GetProcAddress(m_hModule, "nvmlInit"));
        }

        m_pfnShutdown = reinterpret_cast<nvmlShutdown_t>(GetProcAddress(m_hModule, "nvmlShutdown"));

        m_pfnGetHandle = reinterpret_cast<nvmlDeviceGetHandleByIndex_t>(GetProcAddress(m_hModule, "nvmlDeviceGetHandleByIndex_v2"));
        if (!m_pfnGetHandle) {
            m_pfnGetHandle = reinterpret_cast<nvmlDeviceGetHandleByIndex_t>(GetProcAddress(m_hModule, "nvmlDeviceGetHandleByIndex"));
        }

        m_pfnGetUtilization = reinterpret_cast<nvmlDeviceGetUtilizationRates_t>(GetProcAddress(m_hModule, "nvmlDeviceGetUtilizationRates"));
        m_pfnGetTemperature = reinterpret_cast<nvmlDeviceGetTemperature_t>(GetProcAddress(m_hModule, "nvmlDeviceGetTemperature"));
        m_pfnGetName = reinterpret_cast<nvmlDeviceGetName_t>(GetProcAddress(m_hModule, "nvmlDeviceGetName"));

        if (!m_pfnInit || !m_pfnShutdown || !m_pfnGetHandle || !m_pfnGetUtilization || !m_pfnGetTemperature) {
            Shutdown();
            ScheduleRetry(MAX_RETRY_DELAY_MS);
            return false;
        }
    }

    // Initialize NVML library under SEH protection
    bool crashed = false;
    int rc = SafeNvmlInit(m_pfnInit, &crashed);
    if (crashed) {
        HandleSehFault();
        return false;
    }
    if (rc != NVML_SUCCESS) {
        if (!m_moduleTainted) {
            Shutdown();
        }
        ScheduleRetry(INITIAL_RETRY_DELAY_MS);
        return false;
    }

    // Track NVML session immediately so Shutdown() always invokes nvmlShutdown() even if GetHandle fails
    m_nvmlInited = true;

    // Acquire primary GPU device handle (index 0)
    void* handle = nullptr;
    rc = SafeNvmlGetHandle(m_pfnGetHandle, 0, &handle, &crashed);
    if (crashed) {
        HandleSehFault();
        return false;
    }
    if (rc != NVML_SUCCESS || !handle) {
        if (!m_moduleTainted) {
            Shutdown();
        } else {
            m_nvmlInited = false;
            m_deviceHandle = nullptr;
        }
        ScheduleRetry(INITIAL_RETRY_DELAY_MS);
        return false;
    }
    m_deviceHandle = handle;

    // Retrieve device name
    m_deviceName.clear();
    if (m_pfnGetName) {
        char nameBuf[128] = {0};
        rc = SafeNvmlGetName(m_pfnGetName, m_deviceHandle, nameBuf, sizeof(nameBuf), &crashed);
        if (crashed) {
            HandleSehFault();
            return false;
        }
        if (rc == NVML_SUCCESS) {
            int wideLen = MultiByteToWideChar(CP_UTF8, 0, nameBuf, -1, nullptr, 0);
            if (wideLen > 0) {
                std::wstring name(wideLen - 1, 0);
                MultiByteToWideChar(CP_UTF8, 0, nameBuf, -1, &name[0], wideLen);
                m_deviceName = std::move(name);
            }
        }
    }

    if (m_deviceName.empty()) {
        m_deviceName = L"NVIDIA GPU";
    }

    m_initialized = true;
    m_consecutiveErrors = 0;
    m_consecutiveSehCrashes = 0;
    m_retryDelayMs = INITIAL_RETRY_DELAY_MS;
    m_nextRetryMs = 0;
    return true;
}

void NVMLWrapper::Shutdown() {
    m_initialized = false;
    m_deviceHandle = nullptr;
    m_deviceName.clear();

    // If nvml.dll previously faulted with SEH, do not call nvmlShutdown or FreeLibrary
    if (m_moduleTainted) {
        m_nvmlInited = false;
        return;
    }

    if (m_nvmlInited && m_pfnShutdown) {
        bool crashed = false;
        SafeNvmlShutdown(m_pfnShutdown, &crashed);
        m_nvmlInited = false;
        if (crashed) {
            m_moduleTainted = true;
            return;
        }
    }

    if (m_hModule) {
        FreeLibrary(m_hModule);
        m_hModule = nullptr;
    }

    m_pfnInit = nullptr;
    m_pfnShutdown = nullptr;
    m_pfnGetHandle = nullptr;
    m_pfnGetUtilization = nullptr;
    m_pfnGetTemperature = nullptr;
    m_pfnGetName = nullptr;
}

bool NVMLWrapper::QueryMetrics(GpuMetrics& metrics) {
    auto clearMetrics = [&]() {
        metrics.isAvailable = false;
        metrics.deviceName = L"GPU: Not Detected";
        metrics.utilizationPercent = 0;
        metrics.temperatureC = 0;
        metrics.vramUsedGb = 0.0;
        metrics.vramTotalGb = 0.0;
    };

    // Lazy init / auto-recovery after cooldown
    if (!m_initialized || !m_deviceHandle) {
        if (m_circuitBroken || GetTickCount64() < m_nextRetryMs) {
            clearMetrics();
            return false;
        }
        if (!Initialize()) {
            clearMetrics();
            return false;
        }
    }

    nvmlUtilization_t util = {0, 0};
    unsigned int temp = 0;
    bool crashed = false;
    int rc = SafeNvmlQuery(
        reinterpret_cast<int (*)(void*, void*)>(m_pfnGetUtilization),
        m_pfnGetTemperature,
        m_deviceHandle,
        &util,
        &temp,
        &crashed);

    if (crashed) {
        HandleSehFault();
        clearMetrics();
        return false;
    }

    if (rc != NVML_SUCCESS) {
        ++m_consecutiveErrors;
        if (IsFatalNvmlError(rc) || m_consecutiveErrors >= 3) {
            if (m_moduleTainted) {
                m_initialized = false;
                m_nvmlInited = false;
                m_deviceHandle = nullptr;
            } else {
                Shutdown();
            }
            ScheduleRetry(INITIAL_RETRY_DELAY_MS);
        }
        clearMetrics();
        return false;
    }

    m_consecutiveErrors = 0;
    m_consecutiveSehCrashes = 0;
    m_retryDelayMs = INITIAL_RETRY_DELAY_MS;

    metrics.isAvailable = true;
    metrics.deviceName = m_deviceName;
    metrics.utilizationPercent = util.gpu;
    metrics.temperatureC = temp;
    metrics.vramUsedGb = 0.0;
    metrics.vramTotalGb = 0.0;

    return true;
}
