#include "eagle/params_optimizer.h"

#include <fstream>
#include <sstream>
#include <iostream>
#include <algorithm>

namespace eagle {

// ── JSON Parser helpers ──────────────────────────────────────────────────────

std::string ParamsOptimizer::skip_whitespace(const std::string& json, size_t& pos) {
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' ||
           json[pos] == '\n' || json[pos] == '\r')) {
        pos++;
    }
    return json.substr(pos, 1);
}

std::string ParamsOptimizer::parse_string(const std::string& json, size_t& pos) {
    // pos should be at opening quote
    pos++; // skip opening "
    std::string result;
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < json.size()) {
            pos++; // skip escape char
            switch (json[pos]) {
                case '"':  result += '"'; break;
                case '\\': result += '\\'; break;
                case '/':  result += '/'; break;
                case 'n':  result += '\n'; break;
                case 't':  result += '\t'; break;
                case 'r':  result += '\r'; break;
                default:   result += json[pos]; break;
            }
        } else {
            result += json[pos];
        }
        pos++;
    }
    if (pos < json.size()) pos++; // skip closing "
    return result;
}

ParamsOptimizer::JValue ParamsOptimizer::parse_json_value(const std::string& json, size_t& pos) {
    skip_whitespace(json, pos);
    if (pos >= json.size()) return JValue{JType::Null};

    char c = json[pos];

    // String
    if (c == '"') {
        pos++;
        JValue val;
        val.type = JType::String;
        val.str_val = parse_string(json, pos);
        return val;
    }

    // Number
    if (c == '-' || (c >= '0' && c <= '9')) {
        JValue val;
        val.type = JType::Number;
        size_t start = pos;
        if (json[pos] == '-') pos++;
        while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9') pos++;
        if (pos < json.size() && json[pos] == '.') {
            pos++;
            while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9') pos++;
        }
        val.num_val = std::stod(json.substr(start, pos - start));
        return val;
    }

    // Bool
    if (json.substr(pos, 4) == "true") {
        pos += 4;
        JValue val;
        val.type = JType::Bool;
        val.bool_val = true;
        return val;
    }
    if (json.substr(pos, 5) == "false") {
        pos += 5;
        JValue val;
        val.type = JType::Bool;
        val.bool_val = false;
        return val;
    }

    // Null
    if (json.substr(pos, 4) == "null") {
        pos += 4;
        return JValue{JType::Null};
    }

    return JValue{JType::Null};
}

// ── Simple JSON object lookup ────────────────────────────────────────────────

// Find a value by key in a flat JSON object (string or number).
static std::string json_find_string(const std::string& json, const std::string& key) {
    std::string search = "\"" + key + "\"";
    size_t pos = json.find(search);
    if (pos == std::string::npos) return "";

    pos = json.find(':', pos + search.size());
    if (pos == std::string::npos) return "";
    pos++;

    // skip whitespace
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' ||
           json[pos] == '\n' || json[pos] == '\r')) pos++;

    if (pos >= json.size() || json[pos] != '"') return "";
    pos++; // skip opening quote

    size_t end = json.find('"', pos);
    if (end == std::string::npos) return "";
    return json.substr(pos, end - pos);
}

static double json_find_number(const std::string& json, const std::string& key, double default_val = 0.0) {
    std::string search = "\"" + key + "\"";
    size_t pos = json.find(search);
    if (pos == std::string::npos) return default_val;

    pos = json.find(':', pos + search.size());
    if (pos == std::string::npos) return default_val;
    pos++;

    // skip whitespace
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' ||
           json[pos] == '\n' || json[pos] == '\r')) pos++;

    if (pos >= json.size()) return default_val;

    try {
        return std::stod(json.substr(pos));
    } catch (...) {
        return default_val;
    }
}

static int json_find_int(const std::string& json, const std::string& key, int default_val = 0) {
    double val = json_find_number(json, key, static_cast<double>(default_val));
    return static_cast<int>(val);
}

// ── Extract nested object by key ─────────────────────────────────────────────

// Find a nested JSON object by key and return its content between { }.
static std::string json_find_object(const std::string& json, const std::string& key) {
    std::string search = "\"" + key + "\"";
    size_t pos = json.find(search);
    if (pos == std::string::npos) return "";

    pos = json.find(':', pos + search.size());
    if (pos == std::string::npos) return "";
    pos++;

    // skip whitespace
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' ||
           json[pos] == '\n' || json[pos] == '\r')) pos++;

    if (pos >= json.size() || json[pos] != '{') return "";

    // Find matching closing brace
    int depth = 0;
    size_t start = pos;
    for (; pos < json.size(); pos++) {
        if (json[pos] == '{') depth++;
        else if (json[pos] == '}') {
            depth--;
            if (depth == 0) break;
        }
    }

    if (pos >= json.size()) return "";
    return json.substr(start, pos - start + 1);
}

// ── Config loader ────────────────────────────────────────────────────────────

ControllerConfig ParamsOptimizer::load_config(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        std::cerr << "[WARN] Config file not found: " << path
                  << " — using defaults." << std::endl;
        return ControllerConfig{};
    }

    std::stringstream ss;
    ss << file.rdbuf();
    std::string json = ss.str();

    ControllerConfig cfg;

    // Top-level values
    cfg.server_url = json_find_string(json, "server_url");
    if (cfg.server_url.empty()) cfg.server_url = "http://127.0.0.1:8090";

    cfg.poll_interval_ms = json_find_int(json, "poll_interval_ms", 2000);
    cfg.temp_warning_c = static_cast<float>(json_find_number(json, "temp_warning_c", 75.0));
    cfg.temp_critical_c = static_cast<float>(json_find_number(json, "temp_critical_c", 85.0));
    cfg.vram_warning_pct = static_cast<float>(json_find_number(json, "vram_warning_pct", 95.0));
    cfg.power_limit_w = static_cast<float>(json_find_number(json, "power_limit_w", 130.0));
    cfg.hysteresis_pct = static_cast<float>(json_find_number(json, "hysteresis_pct", 5.0));
    cfg.cooldown_steps = json_find_int(json, "cooldown_steps", 3);
    cfg.warmup_steps = json_find_int(json, "warmup_steps", 10);
    cfg.num_samples = json_find_int(json, "num_samples", 100);
    cfg.demo_duration_s = json_find_int(json, "demo_duration_s", 60);
    cfg.log_file = json_find_string(json, "log_file");
    if (cfg.log_file.empty()) cfg.log_file = "eagle-controller.log";
    cfg.output_file = json_find_string(json, "output_file");
    if (cfg.output_file.empty()) cfg.output_file = "eagle_params.json";

    // PID config
    cfg.pid.kp = json_find_number(json, "kp", 0.15);
    cfg.pid.ki = json_find_number(json, "ki", 0.02);
    cfg.pid.kd = json_find_number(json, "kd", 0.01);
    cfg.pid.setpoint = json_find_number(json, "setpoint", 42.0);

    // State configs
    auto states_obj = json_find_object(json, "states");
    if (!states_obj.empty()) {
        auto normal_obj = json_find_object(states_obj, "NORMAL");
        if (!normal_obj.empty()) {
            cfg.normal_params.num_draft = json_find_int(normal_obj, "num_draft", 8);
            cfg.normal_params.acceptance_threshold = json_find_number(normal_obj, "acceptance_threshold", 0.5);
            cfg.normal_params.draft_min_tokens = json_find_int(normal_obj, "draft_min_tokens", 3);
            cfg.normal_params.max_tokens = json_find_int(normal_obj, "max_tokens", 256);
        }

        auto stress_obj = json_find_object(states_obj, "STRESS");
        if (!stress_obj.empty()) {
            cfg.stress_params.num_draft = json_find_int(stress_obj, "num_draft", 4);
            cfg.stress_params.acceptance_threshold = json_find_number(stress_obj, "acceptance_threshold", 0.7);
            cfg.stress_params.draft_min_tokens = json_find_int(stress_obj, "draft_min_tokens", 2);
            cfg.stress_params.max_tokens = json_find_int(stress_obj, "max_tokens", 128);
        }

        auto idle_obj = json_find_object(states_obj, "IDLE");
        if (!idle_obj.empty()) {
            cfg.idle_params.num_draft = json_find_int(idle_obj, "num_draft", 16);
            cfg.idle_params.acceptance_threshold = json_find_number(idle_obj, "acceptance_threshold", 0.3);
            cfg.idle_params.draft_min_tokens = json_find_int(idle_obj, "draft_min_tokens", 5);
            cfg.idle_params.max_tokens = json_find_int(idle_obj, "max_tokens", 512);
        }

        auto critical_obj = json_find_object(states_obj, "CRITICAL");
        if (!critical_obj.empty()) {
            cfg.critical_params.num_draft = json_find_int(critical_obj, "num_draft", 2);
            cfg.critical_params.acceptance_threshold = json_find_number(critical_obj, "acceptance_threshold", 0.85);
            cfg.critical_params.draft_min_tokens = json_find_int(critical_obj, "draft_min_tokens", 1);
            cfg.critical_params.max_tokens = json_find_int(critical_obj, "max_tokens", 64);
        }
    }

    log_info("Config loaded from: " + path);
    return cfg;
}

// ── Params saver ─────────────────────────────────────────────────────────────

bool ParamsOptimizer::save_params(const std::string& path, const EagleParams& params, ControlState state) {
    std::ofstream file(path);
    if (!file.is_open()) {
        log_error("Cannot open output file: " + path);
        return false;
    }

    std::string state_str = state_to_string(state);

    file << "{\n"
         << "    \"state\": \"" << state_str << "\",\n"
         << "    \"timestamp\": " << std::time(nullptr) << ",\n"
         << "    \"params\": {\n"
         << "        \"num_draft\": " << params.num_draft << ",\n"
         << "        \"acceptance_threshold\": " << std::fixed << params.acceptance_threshold << ",\n"
         << "        \"draft_min_tokens\": " << params.draft_min_tokens << ",\n"
         << "        \"max_tokens\": " << params.max_tokens << "\n"
         << "    }\n"
         << "}\n";

    file.flush();
    file.close();

    log_params("Params saved to " + path + ": state=" + state_str +
               " draft=" + std::to_string(params.num_draft) +
               " thresh=" + std::to_string(params.acceptance_threshold));
    return true;
}

// ── Validation ───────────────────────────────────────────────────────────────

bool ParamsOptimizer::validate_params(const EagleParams& params) {
    if (params.num_draft < 1 || params.num_draft > 32) {
        log_error("Invalid num_draft: " + std::to_string(params.num_draft) + " (range: 1-32)");
        return false;
    }
    if (params.acceptance_threshold < 0.1 || params.acceptance_threshold > 0.95) {
        log_error("Invalid acceptance_threshold: " + std::to_string(params.acceptance_threshold) + " (range: 0.1-0.95)");
        return false;
    }
    if (params.draft_min_tokens < 1 || params.draft_min_tokens > 16) {
        log_error("Invalid draft_min_tokens: " + std::to_string(params.draft_min_tokens) + " (range: 1-16)");
        return false;
    }
    if (params.max_tokens < 32 || params.max_tokens > 1024) {
        log_error("Invalid max_tokens: " + std::to_string(params.max_tokens) + " (range: 32-1024)");
        return false;
    }
    return true;
}

// ── Clamping ─────────────────────────────────────────────────────────────────

EagleParams ParamsOptimizer::clamp_params(const EagleParams& params) {
    EagleParams clamped = params;
    clamped.num_draft = std::max(1, std::min(32, params.num_draft));
    clamped.acceptance_threshold = std::max(0.1, std::min(0.95, params.acceptance_threshold));
    clamped.draft_min_tokens = std::max(1, std::min(16, params.draft_min_tokens));
    clamped.max_tokens = std::max(32, std::min(1024, params.max_tokens));
    return clamped;
}

} // namespace eagle
