#pragma once

#include "eagle/types.h"
#include <string>
#include <optional>

namespace eagle {

class HttpMonitor {
public:
    HttpMonitor();

    // Initialize with server URL.
    void init(const std::string& url);

    // Read server metrics via llama-server API. Returns nullopt on failure.
    std::optional<ServerMetrics> read_metrics();

    // Health check only.
    bool health_check();

    // Get last error message.
    std::string last_error() const { return last_error_; }

private:
    std::string server_url_;
    std::string last_error_;
};

} // namespace eagle
