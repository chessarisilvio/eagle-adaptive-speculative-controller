#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <optional>
#include <chrono>

namespace eagle {

// ── GPU Metrics ──────────────────────────────────────────────────────────────
struct GpuMetrics {
    double timestamp;           // epoch seconds
    float  temperature_c;       // GPU temp (°C)
    uint64_t vram_used_mb;      // VRAM used (MB)
    uint64_t vram_total_mb;     // VRAM total (MB)
    float  vram_pct;            // VRAM usage %
    float  util_gpu_pct;        // GPU utilization %
    float  util_mem_pct;        // Memory utilization %
    float  power_w;             // Power draw (W)
    float  power_limit_w;       // Power limit (W)
    float  clock_gpu_mhz;       // GPU clock
    float  clock_mem_mhz;       // Memory clock
};

// ── Server Metrics ───────────────────────────────────────────────────────────
struct ServerMetrics {
    double timestamp;
    bool   healthy;
    double tok_s;               // tokens per second
    int    prompt_tokens;
    int    completion_tokens;
    int    total_tokens;
    int    queue_length;
    double time_per_token_ms;
    double time_to_first_token_ms;
};

// ── EAGLE Parameters ────────────────────────────────────────────────────────
struct EagleParams {
    int    num_draft;
    double acceptance_threshold;
    int    draft_min_tokens;
    int    max_tokens;
};

// ── Controller State ────────────────────────────────────────────────────────
enum class ControlState {
    WARMUP,     // collecting baseline
    NORMAL,     // standard operation
    STRESS,     // thermal/memory pressure
    IDLE,       // underutilized — push harder
    CRITICAL    // near throttle — minimize load
};

std::string state_to_string(ControlState s);
ControlState string_to_state(const std::string& s);

// ── PID Controller ──────────────────────────────────────────────────────────
struct PidState {
    double kp;
    double ki;
    double kd;
    double setpoint;
    double integral;
    double prev_error;
    double output;
};

// ── Controller Config ───────────────────────────────────────────────────────
struct ControllerConfig {
    std::string server_url = "http://127.0.0.1:8090";
    int poll_interval_ms = 2000;

    float temp_warning_c = 75.0f;
    float temp_critical_c = 85.0f;
    float vram_warning_pct = 95.0f;
    float power_limit_w = 130.0f;

    EagleParams normal_params  = {8, 0.5, 3, 256};
    EagleParams stress_params  = {4, 0.7, 2, 128};
    EagleParams idle_params    = {16, 0.3, 5, 512};
    EagleParams critical_params = {2, 0.85, 1, 64};

    PidState pid = {0.15, 0.02, 0.01, 42.0, 0.0, 0.0, 0.0};

    float hysteresis_pct = 5.0f;
    int cooldown_steps = 3;
    int warmup_steps = 10;
    int num_samples = 100;
    int demo_duration_s = 60;

    std::string log_file = "eagle-controller.log";
    std::string output_file = "eagle_params.json";
};

// ── Log Entry ───────────────────────────────────────────────────────────────
struct LogEntry {
    std::chrono::system_clock::time_point time;
    std::string level;    // INFO, WARN, ERROR, STATE, PARAMS, MONITOR
    std::string message;
};

// ── Logger ──────────────────────────────────────────────────────────────────
void init_logger(const std::string& log_file, bool to_stdout = true);
void log_info(const std::string& msg);
void log_warn(const std::string& msg);
void log_error(const std::string& msg);
void log_state(const std::string& msg);
void log_params(const std::string& msg);
void log_monitor(const std::string& msg);

} // namespace eagle
