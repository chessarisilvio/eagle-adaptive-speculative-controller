#include "eagle/types.h"
#include "eagle/controller.h"
#include "eagle/nvml_monitor.h"
#include "eagle/http_monitor.h"
#include "eagle/params_optimizer.h"
#include "eagle/state_machine.h"

#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <chrono>
#include <thread>
#include <csignal>
#include <cstdlib>
#include <cmath>
#include <array>
#include <iomanip>

static volatile bool g_running = true;

static void signal_handler(int) {
    g_running = false;
}

// ── Session statistics ────────────────────────────────────────────────────────

struct SessionStats {
    int total_ticks = 0;
    int n_transitions = 0;
    double sum_tok_s = 0.0;
    double min_tok_s = 1e9;
    double max_tok_s = 0.0;
    int min_draft = 32;
    int max_draft = 1;
    // Seconds spent in each state (index = ControlState ordinal)
    std::array<int, 5> ticks_in_state{};

    void update(eagle::ControlState state, double tok_s, int draft) {
        total_ticks++;
        int idx = static_cast<int>(state);
        if (idx >= 0 && idx < 5) ticks_in_state[idx]++;
        if (tok_s > 0) {
            sum_tok_s += tok_s;
            if (tok_s < min_tok_s) min_tok_s = tok_s;
            if (tok_s > max_tok_s) max_tok_s = tok_s;
        }
        if (draft < min_draft) min_draft = draft;
        if (draft > max_draft) max_draft = draft;
    }
};

static void print_session_summary(const SessionStats& s, const eagle::EagleParams& final_params,
                                   eagle::ControlState final_state, int poll_ms) {
    double avg_tok_s = s.total_ticks > 0 ? s.sum_tok_s / s.total_ticks : 0.0;

    std::cout << "\n=== Session Summary ===" << std::endl;
    std::cout << "  Ticks:           " << s.total_ticks << std::endl;
    std::cout << "  Transitions:     " << s.n_transitions << std::endl;
    std::cout << "  Avg tok/s:       " << std::fixed << std::setprecision(1) << avg_tok_s << std::endl;
    std::cout << "  tok/s range:     [" << s.min_tok_s << ", " << s.max_tok_s << "]" << std::endl;
    std::cout << "  draft range:     [" << s.min_draft << ", " << s.max_draft << "]" << std::endl;
    std::cout << "  Final state:     " << eagle::state_to_string(final_state) << std::endl;
    std::cout << "  Final params:    draft=" << final_params.num_draft
              << " thresh=" << std::setprecision(3) << final_params.acceptance_threshold << std::endl;

    const char* state_names[] = {"WARMUP", "NORMAL", "STRESS", "IDLE", "CRITICAL"};
    std::cout << "  Time per state:" << std::endl;
    for (int i = 0; i < 5; i++) {
        if (s.ticks_in_state[i] > 0) {
            int secs = s.ticks_in_state[i] * poll_ms / 1000;
            std::cout << "    " << std::left << std::setw(10) << state_names[i]
                      << " " << secs << "s (" << s.ticks_in_state[i] << " ticks)" << std::endl;
        }
    }
    std::cout << "=======================" << std::endl;
}

// ── Minimal JSON parser helpers ──────────────────────────────────────────────

static std::string trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\n\r");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\n\r");
    return s.substr(start, end - start + 1);
}

static std::string extract_json_value(const std::string& json, const std::string& key) {
    std::string search = "\"" + key + "\"";
    size_t pos = json.find(search);
    if (pos == std::string::npos) return "";

    pos = json.find(':', pos + search.size());
    if (pos == std::string::npos) return "";
    pos++;

    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' ||
           json[pos] == '\n' || json[pos] == '\r'))
        pos++;

    if (pos >= json.size()) return "";

    if (json[pos] == '"') {
        pos++;
        size_t end = json.find('"', pos);
        if (end == std::string::npos) return "";
        return json.substr(pos, end - pos);
    } else {
        size_t end = pos;
        while (end < json.size() && json[end] != ',' && json[end] != '}' && json[end] != '\n')
            end++;
        return trim(json.substr(pos, end - pos));
    }
}

// ── Config loader ────────────────────────────────────────────────────────────

static eagle::ControllerConfig load_config_file(const std::string& path) {
    eagle::ControllerConfig cfg;

    std::ifstream file(path);
    if (!file.is_open()) {
        std::cerr << "[WARN] Config file not found: " << path
                  << " — using defaults." << std::endl;
        return cfg;
    }

    std::stringstream ss;
    ss << file.rdbuf();
    std::string json = ss.str();

    cfg.server_url = extract_json_value(json, "server_url");
    if (cfg.server_url.empty()) cfg.server_url = "http://127.0.0.1:8090";

    std::string val;
    auto set_int   = [&](const char* k, int& f)   { val = extract_json_value(json, k); if (!val.empty()) f = std::stoi(val); };
    auto set_float = [&](const char* k, float& f)  { val = extract_json_value(json, k); if (!val.empty()) f = std::stof(val); };
    auto set_double= [&](const char* k, double& f) { val = extract_json_value(json, k); if (!val.empty()) f = std::stod(val); };
    auto set_str   = [&](const char* k, std::string& f) { val = extract_json_value(json, k); if (!val.empty()) f = val; };

    set_int("poll_interval_ms", cfg.poll_interval_ms);
    set_float("temp_warning_c", cfg.temp_warning_c);
    set_float("temp_critical_c", cfg.temp_critical_c);
    set_float("vram_warning_pct", cfg.vram_warning_pct);
    set_float("power_limit_w", cfg.power_limit_w);
    set_float("hysteresis_pct", cfg.hysteresis_pct);
    set_int("cooldown_steps", cfg.cooldown_steps);
    set_int("warmup_steps", cfg.warmup_steps);
    set_int("num_samples", cfg.num_samples);
    set_int("demo_duration_s", cfg.demo_duration_s);
    set_str("log_file", cfg.log_file);
    set_str("output_file", cfg.output_file);
    set_double("kp", cfg.pid.kp);
    set_double("ki", cfg.pid.ki);
    set_double("kd", cfg.pid.kd);
    set_double("setpoint", cfg.pid.setpoint);

    std::cout << "[INFO] Config loaded from: " << path << std::endl;
    return cfg;
}

// ── Demo mode: phased scenario ───────────────────────────────────────────────
// Scenario: warmup (normal) → thermal ramp (STRESS) → cool-down (NORMAL) → idle

static eagle::GpuMetrics simulate_gpu(double elapsed_s, int duration_s) {
    eagle::GpuMetrics m{};
    m.timestamp = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    double phase = elapsed_s / (double)duration_s;

    // Temperature: starts at 55°C, ramps to 80°C at 40% duration, drops to 42°C at 80%
    float temp;
    if (phase < 0.4) {
        temp = 55.0f + 25.0f * (float)(phase / 0.4);         // 55 → 80°C
    } else if (phase < 0.7) {
        temp = 80.0f - 20.0f * (float)((phase - 0.4) / 0.3); // 80 → 60°C
    } else {
        temp = 60.0f - 18.0f * (float)((phase - 0.7) / 0.3); // 60 → 42°C
    }
    // Small noise
    temp += 1.5f * (float)sin(elapsed_s * 3.1);
    m.temperature_c = temp;

    // VRAM: 73% baseline, spike to 92% at 50-60% of run (simulates context growth)
    float vram;
    if (phase >= 0.5 && phase <= 0.6) {
        vram = 73.0f + 19.0f * (float)((phase - 0.5) / 0.1);  // 73 → 92%
    } else if (phase > 0.6 && phase <= 0.7) {
        vram = 92.0f - 19.0f * (float)((phase - 0.6) / 0.1);  // 92 → 73%
    } else {
        vram = 73.0f;
    }
    m.vram_pct = vram;
    m.vram_total_mb = 24576;
    m.vram_used_mb = (uint64_t)(vram * m.vram_total_mb / 100.0f);

    // GPU util: correlated with temp
    m.util_gpu_pct = 40.0f + 0.8f * (temp - 55.0f);
    m.util_mem_pct = 50.0f;

    // Power: proportional to util
    m.power_w = 60.0f + 0.5f * m.util_gpu_pct;
    m.power_limit_w = 130.0f;
    m.clock_gpu_mhz = 1700.0f;
    m.clock_mem_mhz = 3800.0f;

    return m;
}

static eagle::ServerMetrics simulate_server(double elapsed_s, int duration_s) {
    eagle::ServerMetrics m{};
    m.timestamp = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    m.healthy = true;

    double phase = elapsed_s / (double)duration_s;
    // tok/s: higher during NORMAL/IDLE, lower under STRESS
    double base = 38.0;
    if (phase >= 0.2 && phase <= 0.6) {
        base = 26.0 + 12.0 * (1.0 - fabs(phase - 0.4) / 0.2);  // dip during stress
    } else if (phase > 0.7) {
        base = 42.0 + 8.0 * (phase - 0.7);  // recovery/IDLE boost
    }
    m.tok_s = base + 4.0 * sin(elapsed_s * 0.7);
    m.prompt_tokens = 128;
    m.completion_tokens = 64;
    m.total_tokens = 192;
    m.queue_length = 0;
    m.time_per_token_ms = (m.tok_s > 0) ? 1000.0 / m.tok_s : 99.0;
    m.time_to_first_token_ms = 150.0;

    return m;
}

// ── Print usage ──────────────────────────────────────────────────────────────

static void print_usage(const char* prog) {
    std::cout << "Usage: " << prog << " [OPTIONS]\n"
              << "Options:\n"
              << "  --config <path>      Path to config.json (default: config.json)\n"
              << "  --mode <mode>        Mode: live, demo (default: live)\n"
              << "  --duration <seconds> Run duration in seconds (default: 60)\n"
              << "  --help               Show this help\n"
              << std::endl;
}

// ── Main ─────────────────────────────────────────────────────────────────────

int main(int argc, char* argv[]) {
    std::signal(SIGINT, signal_handler);
    std::signal(SIGTERM, signal_handler);

    std::string config_path = "config.json";
    std::string mode = "live";
    int duration_s = 60;

    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            return 0;
        } else if (arg == "--config" && i + 1 < argc) {
            config_path = argv[++i];
        } else if (arg == "--mode" && i + 1 < argc) {
            mode = argv[++i];
        } else if (arg == "--duration" && i + 1 < argc) {
            duration_s = std::stoi(argv[++i]);
        }
    }

    eagle::ControllerConfig cfg = load_config_file(config_path);
    eagle::init_logger(cfg.log_file, true);
    eagle::log_info("EAGLE Adaptive Controller starting");
    eagle::log_info("Mode: " + mode + " | Config: " + config_path);

    eagle::ParamsOptimizer optimizer;
    SessionStats stats;
    eagle::EagleParams last_params{};
    eagle::ControlState last_state = eagle::ControlState::WARMUP;

    // ── Demo mode ─────────────────────────────────────────────────────────────
    if (mode == "demo") {
        std::cout << "[DEMO] Duration: " << duration_s << "s | simulated metrics" << std::endl;

        eagle::Controller ctrl(cfg);
        auto start = std::chrono::steady_clock::now();
        eagle::ControlState prev_state = eagle::ControlState::WARMUP;

        while (g_running) {
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start).count();
            int elapsed_s = (int)(elapsed / 1000);
            if (elapsed_s >= duration_s) break;

            auto gpu    = simulate_gpu((double)elapsed_s, duration_s);
            auto server = simulate_server((double)elapsed_s, duration_s);

            last_params = ctrl.tick(gpu, server);
            last_state  = ctrl.get_state();

            if (last_state != prev_state) {
                stats.n_transitions++;
                prev_state = last_state;
            }
            stats.update(last_state, server.tok_s, last_params.num_draft);

            std::cout << "[" << std::setw(3) << elapsed_s << "s] "
                      << std::setw(8) << eagle::state_to_string(last_state) << " "
                      << "temp=" << std::fixed << std::setprecision(1) << gpu.temperature_c << "C "
                      << "vram=" << std::setprecision(1) << gpu.vram_pct << "% "
                      << "tok/s=" << std::setprecision(1) << server.tok_s << " "
                      << "draft=" << last_params.num_draft
                      << " thr=" << std::setprecision(3) << last_params.acceptance_threshold
                      << std::endl;

            std::this_thread::sleep_for(std::chrono::milliseconds(cfg.poll_interval_ms));
        }

        optimizer.save_params(cfg.output_file, last_params, last_state);
        print_session_summary(stats, last_params, last_state, cfg.poll_interval_ms);
        return 0;
    }

    // ── Live mode ─────────────────────────────────────────────────────────────
    std::cout << "[LIVE] Running in live mode (real GPU + HTTP metrics)" << std::endl;

    eagle::NvmlMonitor nvml;
    bool nvml_ok = nvml.init();
    if (!nvml_ok) {
        std::cerr << "[WARN] NVML init failed: " << nvml.last_error()
                  << " — using simulated GPU metrics" << std::endl;
    }

    eagle::HttpMonitor http;
    http.init(cfg.server_url);

    eagle::Controller ctrl(cfg);
    eagle::ControlState prev_state = eagle::ControlState::WARMUP;
    auto start = std::chrono::steady_clock::now();
    int last_save_s = -10;

    while (g_running) {
        auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - start).count();
        int elapsed_s = (int)(elapsed_ms / 1000);
        if (elapsed_s >= duration_s) break;

        // GPU metrics
        auto gpu_opt = nvml_ok ? nvml.read_metrics() : std::optional<eagle::GpuMetrics>{};
        if (!gpu_opt.has_value()) {
            gpu_opt = simulate_gpu((double)elapsed_s, duration_s);
            if (nvml_ok) {
                std::cerr << "[WARN] NVML read failed: " << nvml.last_error() << std::endl;
                nvml_ok = false;
            }
        }
        auto& gpu = *gpu_opt;

        // Server metrics
        auto srv_opt = http.read_metrics();
        if (!srv_opt.has_value()) {
            srv_opt = simulate_server((double)elapsed_s, duration_s);
        }
        auto& server = *srv_opt;

        last_params = ctrl.tick(gpu, server);
        last_state  = ctrl.get_state();

        if (last_state != prev_state) {
            stats.n_transitions++;
            eagle::log_state("State changed to " + eagle::state_to_string(last_state) +
                             " (temp=" + std::to_string((int)gpu.temperature_c) + "C" +
                             " vram=" + std::to_string((int)gpu.vram_pct) + "%" +
                             " util=" + std::to_string((int)gpu.util_gpu_pct) + "%)");
            prev_state = last_state;
        }
        stats.update(last_state, server.tok_s, last_params.num_draft);

        std::cout << "[" << std::setw(4) << elapsed_s << "s] "
                  << std::setw(8) << eagle::state_to_string(last_state) << " "
                  << "temp=" << std::fixed << std::setprecision(1) << gpu.temperature_c << "C "
                  << "vram=" << std::setprecision(1) << gpu.vram_pct << "% "
                  << "pow=" << std::setprecision(0) << gpu.power_w << "W "
                  << "tok/s=" << std::setprecision(1) << server.tok_s << " "
                  << "draft=" << last_params.num_draft
                  << " thr=" << std::setprecision(3) << last_params.acceptance_threshold
                  << std::endl;

        // Save params every 10s
        if (elapsed_s - last_save_s >= 10) {
            optimizer.save_params(cfg.output_file, last_params, last_state);
            last_save_s = elapsed_s;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(cfg.poll_interval_ms));
    }

    // Final save and summary
    optimizer.save_params(cfg.output_file, last_params, last_state);
    print_session_summary(stats, last_params, last_state, cfg.poll_interval_ms);
    eagle::log_info("Session ended. Transitions: " + std::to_string(stats.n_transitions));
    return 0;
}
