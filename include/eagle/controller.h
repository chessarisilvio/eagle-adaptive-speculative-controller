#pragma once

#include "eagle/types.h"
#include <vector>
#include <deque>
#include <memory>

namespace eagle {

class NvmlMonitor;
class HttpMonitor;

class Controller {
public:
    Controller(const ControllerConfig& config);

    // Main control loop iteration. Returns current EagleParams.
    EagleParams tick(const GpuMetrics& gpu, const ServerMetrics& server);

    // Get current control state.
    ControlState get_state() const { return state_; }

    // Get current parameters.
    EagleParams get_params() const { return current_params_; }

    // Get PID state for debugging.
    const PidState& get_pid_state() const { return pid_; }

    // Get sample history for analysis.
    const std::deque<double>& get_throughput_history() const { return throughput_history_; }

private:
    ControllerConfig config_;
    ControlState state_ = ControlState::WARMUP;
    EagleParams current_params_;
    PidState pid_;

    std::deque<double> throughput_history_;
    int warmup_count_ = 0;
    int cooldown_counter_ = 0;
    ControlState prev_state_ = ControlState::WARMUP;

    // PID computation.
    double compute_pid(double current_tok_s);

    // State transition logic.
    ControlState determine_state(const GpuMetrics& gpu, const ServerMetrics& server);

    // Get params for a given state.
    EagleParams get_params_for_state(ControlState s);

    // Apply hysteresis to prevent oscillation.
    bool should_transition(ControlState current, ControlState candidate, const GpuMetrics& gpu);
};

} // namespace eagle
