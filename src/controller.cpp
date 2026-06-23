#include "eagle/controller.h"
#include "eagle/state_machine.h"

#include <algorithm>
#include <cmath>
#include <iostream>

namespace eagle {

Controller::Controller(const ControllerConfig& config)
    : config_(config), current_params_(config.normal_params) {
    pid_ = config.pid;
    state_ = ControlState::WARMUP;
    prev_state_ = ControlState::WARMUP;
    log_params("Controller initialized with config");
}

double Controller::compute_pid(double current_tok_s) {
    double error = pid_.setpoint - current_tok_s;

    // Integral
    pid_.integral += error;
    // Clamp integral to prevent windup
    const double max_integral = 100.0;
    if (pid_.integral > max_integral) pid_.integral = max_integral;
    if (pid_.integral < -max_integral) pid_.integral = -max_integral;

    // Derivative
    double derivative = error - pid_.prev_error;

    // PID output
    double output = pid_.kp * error + pid_.ki * pid_.integral + pid_.kd * derivative;

    // Clamp output to [-10, 10]
    if (output > 10.0) output = 10.0;
    if (output < -10.0) output = -10.0;

    pid_.output = output;
    pid_.prev_error = error;

    return output;
}

ControlState Controller::determine_state(const GpuMetrics& gpu, const ServerMetrics& server) {
    // ── CRITICAL: near throttle ──
    if (gpu.temperature_c >= config_.temp_critical_c ||
        gpu.vram_pct >= config_.vram_warning_pct ||
        gpu.power_w >= config_.power_limit_w * 0.95f) {
        return ControlState::CRITICAL;
    }

    // ── STRESS: thermal/memory pressure ──
    if (gpu.temperature_c >= config_.temp_warning_c ||
        gpu.vram_pct >= 90.0f ||
        gpu.util_gpu_pct >= 95.0f) {
        return ControlState::STRESS;
    }

    // ── IDLE: underutilized ──
    if (gpu.util_gpu_pct < 30.0f && gpu.util_mem_pct < 20.0f) {
        return ControlState::IDLE;
    }

    // ── NORMAL: standard operation ──
    return ControlState::NORMAL;
}

bool Controller::should_transition(ControlState current, ControlState candidate, const GpuMetrics& gpu) {
    if (current == candidate) return false;

    // Hysteresis: don't transition back too quickly
    if (candidate == prev_state_) {
        cooldown_counter_++;
        if (cooldown_counter_ < config_.cooldown_steps) {
            log_monitor("Hysteresis blocking transition " +
                        state_to_string(prev_state_) + " -> " + state_to_string(candidate) +
                        " (cooldown: " + std::to_string(cooldown_counter_) + "/" +
                        std::to_string(config_.cooldown_steps) + ")");
            return false;
        }
        cooldown_counter_ = 0;
    } else {
        cooldown_counter_ = 0;
    }

    // Hysteresis on temperature: if going to a lower-load state,
    // require temperature to drop below threshold - hysteresis
    if (candidate == ControlState::NORMAL && current == ControlState::STRESS) {
        if (gpu.temperature_c > config_.temp_warning_c - config_.hysteresis_pct) {
            log_monitor("Temp hysteresis blocking STRESS->NORMAL: " +
                        std::to_string(gpu.temperature_c) + "C > " +
                        std::to_string(config_.temp_warning_c - config_.hysteresis_pct) + "C");
            return false;
        }
    }

    if (candidate == ControlState::NORMAL && current == ControlState::CRITICAL) {
        if (gpu.temperature_c > config_.temp_critical_c - config_.hysteresis_pct) {
            log_monitor("Temp hysteresis blocking CRITICAL->NORMAL: " +
                        std::to_string(gpu.temperature_c) + "C > " +
                        std::to_string(config_.temp_critical_c - config_.hysteresis_pct) + "C");
            return false;
        }
    }

    return true;
}

EagleParams Controller::get_params_for_state(ControlState s) {
    switch (s) {
        case ControlState::WARMUP:
            return config_.normal_params; // conservative during warmup
        case ControlState::NORMAL:
            return config_.normal_params;
        case ControlState::STRESS:
            return config_.stress_params;
        case ControlState::IDLE:
            return config_.idle_params;
        case ControlState::CRITICAL:
            return config_.critical_params;
    }
    return config_.normal_params;
}

EagleParams Controller::tick(const GpuMetrics& gpu, const ServerMetrics& server) {
    // ── WARMUP phase ──
    if (state_ == ControlState::WARMUP) {
        warmup_count_++;
        throughput_history_.push_back(server.tok_s);

        // Keep history bounded
        while (throughput_history_.size() > static_cast<size_t>(config_.num_samples)) {
            throughput_history_.pop_front();
        }

        if (warmup_count_ >= config_.warmup_steps) {
            ControlState next = determine_state(gpu, server);
            if (should_transition(state_, next, gpu)) {
                state_ = next;
                prev_state_ = next;
                current_params_ = get_params_for_state(next);
                log_state("WARMUP -> " + state_to_string(next));
            }
        } else {
            log_monitor("WARMUP: sample " + std::to_string(warmup_count_) +
                        "/" + std::to_string(config_.warmup_steps) +
                        " tok/s=" + std::to_string(server.tok_s));
        }
        return current_params_;
    }

    // ── Determine candidate state ──
    ControlState candidate = determine_state(gpu, server);

    // ── PID adjustment for NORMAL state ──
    if (state_ == ControlState::NORMAL && server.tok_s > 0) {
        double pid_output = compute_pid(server.tok_s);

        // threshold: slow drift, ±0.01 per tick max
        double threshold_delta = pid_output * 0.01;
        current_params_.acceptance_threshold =
            std::max(0.1, std::min(0.95,
                current_params_.acceptance_threshold + threshold_delta));

        // draft: rate-limited to ±1 per tick to prevent runaway
        int draft_delta = (pid_output > 0.5) ? 1 : (pid_output < -0.5) ? -1 : 0;
        current_params_.num_draft = std::max(1,
            std::min(32, current_params_.num_draft + draft_delta));

        log_params("PID adjustment: output=" + std::to_string(pid_output) +
                   " draft=" + std::to_string(current_params_.num_draft) +
                   " thresh=" + std::to_string(current_params_.acceptance_threshold));
    }

    // ── State transition ──
    if (candidate != state_) {
        if (should_transition(state_, candidate, gpu)) {
            prev_state_ = state_;
            state_ = candidate;
            current_params_ = get_params_for_state(candidate);
            // reset PID integral to avoid carry-over windup across state changes
            pid_.integral = 0.0;
            pid_.prev_error = 0.0;
            log_state("Transition: " + state_to_string(prev_state_) +
                      " -> " + state_to_string(state_) +
                      " temp=" + std::to_string(gpu.temperature_c) + "C " +
                      "vram=" + std::to_string(gpu.vram_pct) + "% " +
                      "util=" + std::to_string(gpu.util_gpu_pct) + "%");
        }
    }

    return current_params_;
}

} // namespace eagle
