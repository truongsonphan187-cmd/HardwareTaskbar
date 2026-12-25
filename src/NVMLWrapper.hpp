#pragma once

#include "Common.hpp"
#include <string>

class NVMLWrapper {
public:
    NVMLWrapper();
    ~NVMLWrapper();

    // Non-copyable, non-movable RAII wrapper
    NVMLWrapper(const NVMLWrapper&) = delete;
    NVMLWrapper& operator=(const NVMLWrapper&) = delete;

    bool Initialize();
    void Shutdown();
    void PrepareForReinit();

    bool IsAvailable() const { return m_initialized; }
    const std::wstring& GetDeviceName() const { return m_deviceName; }

    bool QueryMetrics(GpuMetrics& metrics);

private:
    static bool IsFatalNvmlError(int rc);
    void HandleSehFault();
    void ScheduleRetry(ULONGLONG minDelayMs);

    HMODULE m_hModule = nullptr;
    bool m_nvmlInited = false;
    bool m_initialized = false;
    bool m_moduleTainted = false;
    bool m_circuitBroken = false;
    void* m_deviceHandle = nullptr;
    std::wstring m_deviceName;

    uint32_t m_consecutiveErrors = 0;
    uint32_t m_consecutiveSehCrashes = 0;
    ULONGLONG m_retryDelayMs = 6000;
    ULONGLONG m_nextRetryMs = 0;

    static constexpr uint32_t MAX_SEH_CRASHES = 3;
    static constexpr ULONGLONG INITIAL_RETRY_DELAY_MS = 6000;
    static constexpr ULONGLONG SEH_RETRY_DELAY_MS = 8000;
    static constexpr ULONGLONG MAX_RETRY_DELAY_MS = 30000;

    // NVML return codes
    enum nvmlReturn_t {
        NVML_SUCCESS = 0,
        NVML_ERROR_UNINITIALIZED = 1,
        NVML_ERROR_INVALID_ARGUMENT = 2,
        NVML_ERROR_NOT_FOUND = 6,
        NVML_ERROR_OPERATING_SYSTEM = 12,
        NVML_ERROR_GPU_IS_LOST = 15,
        NVML_ERROR_RESET_REQUIRED = 21,
        NVML_ERROR_UNKNOWN = 999
    };

    struct nvmlUtilization_t {
        unsigned int gpu;
        unsigned int memory;
    };

    // Function pointer types
    using nvmlInit_t = int (*)();
    using nvmlShutdown_t = int (*)();
    using nvmlDeviceGetHandleByIndex_t = int (*)(unsigned int index, void** device);
    using nvmlDeviceGetUtilizationRates_t = int (*)(void* device, nvmlUtilization_t* utilization);
    using nvmlDeviceGetTemperature_t = int (*)(void* device, int sensorType, unsigned int* temp);
    using nvmlDeviceGetName_t = int (*)(void* device, char* name, unsigned int length);

    // Dynamic entry points
    nvmlInit_t m_pfnInit = nullptr;
    nvmlShutdown_t m_pfnShutdown = nullptr;
    nvmlDeviceGetHandleByIndex_t m_pfnGetHandle = nullptr;
    nvmlDeviceGetUtilizationRates_t m_pfnGetUtilization = nullptr;
    nvmlDeviceGetTemperature_t m_pfnGetTemperature = nullptr;
    nvmlDeviceGetName_t m_pfnGetName = nullptr;
};
