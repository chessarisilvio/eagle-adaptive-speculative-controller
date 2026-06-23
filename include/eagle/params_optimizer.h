#pragma once

#include "eagle/types.h"
#include <string>
#include <fstream>

namespace eagle {

class ParamsOptimizer {
public:
    ParamsOptimizer() = default;

    // Load config from JSON file (simple parser, no external deps).
    ControllerConfig load_config(const std::string& path);

    // Save current params to JSON file.
    bool save_params(const std::string& path, const EagleParams& params, ControlState state);

    // Validate params.
    bool validate_params(const EagleParams& params);

    // Clamp params to valid ranges.
    EagleParams clamp_params(const EagleParams& params);

private:
    // Simple JSON value types.
    enum class JType { Null, Bool, Number, String };
    struct JValue {
        JType type = JType::Null;
        bool bool_val = false;
        double num_val = 0.0;
        std::string str_val;
    };

    // Minimal JSON parser for flat/structured config.
    JValue parse_json_value(const std::string& json, size_t& pos);
    std::string skip_whitespace(const std::string& json, size_t& pos);
    std::string parse_string(const std::string& json, size_t& pos);
};

} // namespace eagle
