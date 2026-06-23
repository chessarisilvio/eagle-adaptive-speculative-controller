#pragma once

#include "eagle/types.h"
#include <string>
#include <optional>

namespace eagle {

class NvmlMonitor {
public:
    NvmlMonitor();
    ~NvmlMonitor();

    // Initialize NVML library. Returns true on success.
    bool init();

    // Shutdown NVML library.
    void shutdown();

    // Read GPU metrics. Returns nullopt on failure.
    std::optional<GpuMetrics> read_metrics(int gpu_index = 0); // default: CUDA0 = P40

    // Check if NVML is available.
    bool is_available() const { return nvml_available_; }

    // Get last error message.
    std::string last_error() const { return last_error_; }

private:
    bool nvml_available_ = false;
    std::string last_error_;
};

} // namespace eagle
