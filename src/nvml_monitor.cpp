#include "eagle/nvml_monitor.h"

#include <nvml.h>

#include <iostream>

namespace eagle {

NvmlMonitor::NvmlMonitor() = default;

NvmlMonitor::~NvmlMonitor() {
    shutdown();
}

bool NvmlMonitor::init() {
    nvmlReturn_t ret = nvmlInit_v2();
    if (ret != NVML_SUCCESS) {
        last_error_ = std::string("nvmlInit failed: ") + nvmlErrorString(ret);
        std::cerr << "[NVML] " << last_error_ << std::endl;
        nvml_available_ = false;
        return false;
    }

    // Verify we can access gpu_index=0 (P40, CUDA0)
    nvmlDevice_t device;
    ret = nvmlDeviceGetHandleByIndex(0, &device);
    if (ret != NVML_SUCCESS) {
        last_error_ = std::string("nvmlDeviceGetHandleByIndex(0) failed: ") + nvmlErrorString(ret);
        std::cerr << "[NVML] " << last_error_ << std::endl;
        nvmlShutdown();
        nvml_available_ = false;
        return false;
    }

    nvml_available_ = true;
    log_monitor("NVML initialized successfully");
    return true;
}

void NvmlMonitor::shutdown() {
    if (nvml_available_) {
        nvmlShutdown();
        nvml_available_ = false;
    }
}

std::optional<GpuMetrics> NvmlMonitor::read_metrics(int gpu_index) {
    if (!nvml_available_) {
        last_error_ = "NVML not initialized";
        return std::nullopt;
    }

    nvmlDevice_t device;
    nvmlReturn_t ret = nvmlDeviceGetHandleByIndex(gpu_index, &device);
    if (ret != NVML_SUCCESS) {
        last_error_ = std::string("nvmlDeviceGetHandleByIndex(") + std::to_string(gpu_index) +
                      ") failed: " + nvmlErrorString(ret);
        return std::nullopt;
    }

    GpuMetrics metrics;
    auto now = std::chrono::system_clock::now();
    metrics.timestamp = std::chrono::duration_cast<std::chrono::seconds>(
        now.time_since_epoch()).count();

    // Temperature
    unsigned int temp = 0;
    ret = nvmlDeviceGetTemperature(device, NVML_TEMPERATURE_GPU, &temp);
    metrics.temperature_c = (ret == NVML_SUCCESS) ? static_cast<float>(temp) : 0.0f;
    if (ret != NVML_SUCCESS) last_error_ = std::string("nvmlGetTemp: ") + nvmlErrorString(ret);

    // VRAM
    nvmlMemory_t mem_info{};
    ret = nvmlDeviceGetMemoryInfo(device, &mem_info);
    if (ret == NVML_SUCCESS) {
        metrics.vram_total_mb = mem_info.total / (1024 * 1024);
        metrics.vram_used_mb  = mem_info.used  / (1024 * 1024);
        metrics.vram_pct = metrics.vram_total_mb > 0
            ? (static_cast<float>(metrics.vram_used_mb) * 100.0f) / static_cast<float>(metrics.vram_total_mb)
            : 0.0f;
    } else {
        last_error_ = std::string("nvmlGetMemoryInfo: ") + nvmlErrorString(ret);
    }

    // Utilization (non-fatal: P40 might not support this)
    nvmlUtilization_t util_rates{};
    ret = nvmlDeviceGetUtilizationRates(device, &util_rates);
    if (ret == NVML_SUCCESS) {
        metrics.util_gpu_pct = static_cast<float>(util_rates.gpu);
        metrics.util_mem_pct = static_cast<float>(util_rates.memory);
    }

    // Power (non-fatal)
    unsigned int power = 0;
    ret = nvmlDeviceGetPowerUsage(device, &power);
    metrics.power_w = (ret == NVML_SUCCESS) ? static_cast<float>(power) / 1000.0f : 0.0f;
    if (ret != NVML_SUCCESS) last_error_ = std::string("nvmlGetPower: ") + nvmlErrorString(ret);

    unsigned int power_limit = 0;
    ret = nvmlDeviceGetPowerManagementLimit(device, &power_limit);
    if (ret != NVML_SUCCESS) {
        // Fallback: use default
        metrics.power_limit_w = 130.0f;
    } else {
        metrics.power_limit_w = static_cast<float>(power_limit) / 1000.0f;
    }

    // Clocks
    unsigned int gpu_clock = 0, mem_clock = 0;
    ret = nvmlDeviceGetClockInfo(device, NVML_CLOCK_GRAPHICS, &gpu_clock);
    if (ret == NVML_SUCCESS) {
        metrics.clock_gpu_mhz = static_cast<float>(gpu_clock);
    }
    ret = nvmlDeviceGetClockInfo(device, NVML_CLOCK_MEM, &mem_clock);
    if (ret == NVML_SUCCESS) {
        metrics.clock_mem_mhz = static_cast<float>(mem_clock);
    }

    log_monitor("GPU metrics read: temp=" + std::to_string(metrics.temperature_c) +
                "C vram=" + std::to_string(metrics.vram_pct) + "%" +
                " util=" + std::to_string(metrics.util_gpu_pct) + "%" +
                " power=" + std::to_string(metrics.power_w) + "W");

    return metrics;
}

} // namespace eagle
