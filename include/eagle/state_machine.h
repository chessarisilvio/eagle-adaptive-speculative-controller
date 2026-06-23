#pragma once

#include "eagle/types.h"
#include <string>

namespace eagle {

// Convert ControlState to human-readable string.
inline std::string state_to_string(ControlState s) {
    switch (s) {
        case ControlState::WARMUP:   return "WARMUP";
        case ControlState::NORMAL:   return "NORMAL";
        case ControlState::STRESS:   return "STRESS";
        case ControlState::IDLE:     return "IDLE";
        case ControlState::CRITICAL: return "CRITICAL";
    }
    return "UNKNOWN";
}

// Parse string to ControlState.
inline ControlState string_to_state(const std::string& s) {
    if (s == "WARMUP")   return ControlState::WARMUP;
    if (s == "NORMAL")   return ControlState::NORMAL;
    if (s == "STRESS")   return ControlState::STRESS;
    if (s == "IDLE")     return ControlState::IDLE;
    if (s == "CRITICAL") return ControlState::CRITICAL;
    return ControlState::NORMAL;
}

} // namespace eagle
