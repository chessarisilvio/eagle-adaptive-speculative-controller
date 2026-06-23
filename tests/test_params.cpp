#include "test_common.h"
#include "eagle/params_optimizer.h"
#include "eagle/state_machine.h"

#include <fstream>
#include <iostream>
#include <cmath>
#include <filesystem>

namespace fs = std::filesystem;

// ── Test: Config loading ────────────────────────────────────────────────────

static void test_config_loading() {
    run_test("Load config from JSON file", [] {
        // Create a test config file
        std::string test_path = "/tmp/eagle_test_config.json";
        std::ofstream f(test_path);
        f << R"({
            "server_url": "http://127.0.0.1:9999",
            "poll_interval_ms": 1000,
            "temp_warning_c": 70.0,
            "temp_critical_c": 80.0,
            "vram_warning_pct": 90.0,
            "power_limit_w": 100.0,
            "hysteresis_pct": 3.0,
            "cooldown_steps": 5,
            "warmup_steps": 15,
            "num_samples": 50,
            "demo_duration_s": 120,
            "log_file": "test.log",
            "output_file": "test_params.json",
            "pid": {
                "kp": 2.0,
                "ki": 0.2,
                "kd": 0.1,
                "setpoint": 50.0
            },
            "states": {
                "NORMAL": {
                    "num_draft": 10,
                    "acceptance_threshold": 0.6,
                    "draft_min_tokens": 4,
                    "max_tokens": 300
                },
                "STRESS": {
                    "num_draft": 5,
                    "acceptance_threshold": 0.8,
                    "draft_min_tokens": 2,
                    "max_tokens": 150
                },
                "IDLE": {
                    "num_draft": 20,
                    "acceptance_threshold": 0.4,
                    "draft_min_tokens": 6,
                    "max_tokens": 600
                },
                "CRITICAL": {
                    "num_draft": 1,
                    "acceptance_threshold": 0.9,
                    "draft_min_tokens": 1,
                    "max_tokens": 50
                }
            }
        })" << std::endl;
        f.close();

        eagle::ParamsOptimizer optimizer;
        eagle::ControllerConfig cfg = optimizer.load_config(test_path);

        ASSERT_EQ(cfg.server_url, "http://127.0.0.1:9999");
        ASSERT_EQ(cfg.poll_interval_ms, 1000);
        ASSERT_NEAR(cfg.temp_warning_c, 70.0f, 0.01f);
        ASSERT_NEAR(cfg.temp_critical_c, 80.0f, 0.01f);
        ASSERT_NEAR(cfg.vram_warning_pct, 90.0f, 0.01f);
        ASSERT_NEAR(cfg.power_limit_w, 100.0f, 0.01f);
        ASSERT_NEAR(cfg.hysteresis_pct, 3.0f, 0.01f);
        ASSERT_EQ(cfg.cooldown_steps, 5);
        ASSERT_EQ(cfg.warmup_steps, 15);
        ASSERT_EQ(cfg.num_samples, 50);
        ASSERT_EQ(cfg.demo_duration_s, 120);
        ASSERT_EQ(cfg.log_file, "test.log");
        ASSERT_EQ(cfg.output_file, "test_params.json");

        // PID
        ASSERT_NEAR(cfg.pid.kp, 2.0, 0.01);
        ASSERT_NEAR(cfg.pid.ki, 0.2, 0.01);
        ASSERT_NEAR(cfg.pid.kd, 0.1, 0.01);
        ASSERT_NEAR(cfg.pid.setpoint, 50.0, 0.01);

        // Normal params
        ASSERT_EQ(cfg.normal_params.num_draft, 10);
        ASSERT_NEAR(cfg.normal_params.acceptance_threshold, 0.6, 0.01);
        ASSERT_EQ(cfg.normal_params.draft_min_tokens, 4);
        ASSERT_EQ(cfg.normal_params.max_tokens, 300);

        // Stress params
        ASSERT_EQ(cfg.stress_params.num_draft, 5);
        ASSERT_NEAR(cfg.stress_params.acceptance_threshold, 0.8, 0.01);

        // Idle params
        ASSERT_EQ(cfg.idle_params.num_draft, 20);
        ASSERT_NEAR(cfg.idle_params.acceptance_threshold, 0.4, 0.01);

        // Critical params
        ASSERT_EQ(cfg.critical_params.num_draft, 1);
        ASSERT_NEAR(cfg.critical_params.acceptance_threshold, 0.9, 0.01);

        fs::remove(test_path);
    });

    run_test("Load config with missing fields uses defaults", [] {
        std::string test_path = "/tmp/eagle_test_config_minimal.json";
        std::ofstream f(test_path);
        f << R"({
            "server_url": "http://localhost:8080"
        })" << std::endl;
        f.close();

        eagle::ParamsOptimizer optimizer;
        eagle::ControllerConfig cfg = optimizer.load_config(test_path);

        ASSERT_EQ(cfg.server_url, "http://localhost:8080");
        ASSERT_EQ(cfg.poll_interval_ms, 2000); // default
        ASSERT_NEAR(cfg.temp_warning_c, 75.0f, 0.01f); // default
        ASSERT_NEAR(cfg.temp_critical_c, 85.0f, 0.01f); // default
        ASSERT_EQ(cfg.cooldown_steps, 3); // default
        ASSERT_EQ(cfg.warmup_steps, 10); // default

        // PID defaults
        ASSERT_NEAR(cfg.pid.kp, 0.15, 0.01);
        ASSERT_NEAR(cfg.pid.ki, 0.02, 0.01);
        ASSERT_NEAR(cfg.pid.kd, 0.01, 0.01);
        ASSERT_NEAR(cfg.pid.setpoint, 42.0, 0.01);

        fs::remove(test_path);
    });

    run_test("Load config from non-existent file returns defaults", [] {
        eagle::ParamsOptimizer optimizer;
        eagle::ControllerConfig cfg = optimizer.load_config("/tmp/nonexistent_eagle_config.json");

        ASSERT_EQ(cfg.server_url, "http://127.0.0.1:8090"); // default
        ASSERT_EQ(cfg.poll_interval_ms, 2000);
    });
}

// ── Test: Params validation ─────────────────────────────────────────────────

static void test_params_validation() {
    run_test("Valid params pass validation", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams valid = {8, 0.5, 3, 256};
        ASSERT_TRUE(optimizer.validate_params(valid));
    });

    run_test("Invalid num_draft fails validation", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams invalid = {0, 0.5, 3, 256}; // num_draft must be >= 1
        ASSERT_FALSE(optimizer.validate_params(invalid));

        eagle::EagleParams invalid2 = {64, 0.5, 3, 256}; // num_draft must be <= 32
        ASSERT_FALSE(optimizer.validate_params(invalid2));
    });

    run_test("Invalid acceptance_threshold fails validation", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams invalid = {8, 0.0, 3, 256}; // threshold must be > 0.1
        ASSERT_FALSE(optimizer.validate_params(invalid));

        eagle::EagleParams invalid2 = {8, 1.0, 3, 256}; // threshold must be < 0.95
        ASSERT_FALSE(optimizer.validate_params(invalid2));
    });

    run_test("Invalid draft_min_tokens fails validation", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams invalid = {8, 0.5, 0, 256}; // draft_min_tokens must be >= 1
        ASSERT_FALSE(optimizer.validate_params(invalid));

        eagle::EagleParams invalid2 = {8, 0.5, 100, 256}; // draft_min_tokens must be <= 16
        ASSERT_FALSE(optimizer.validate_params(invalid2));
    });

    run_test("Invalid max_tokens fails validation", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams invalid = {8, 0.5, 3, 1}; // max_tokens must be >= 32
        ASSERT_FALSE(optimizer.validate_params(invalid));

        eagle::EagleParams invalid2 = {8, 0.5, 3, 2048}; // max_tokens must be <= 1024
        ASSERT_FALSE(optimizer.validate_params(invalid2));
    });
}

// ── Test: Params clamping ───────────────────────────────────────────────────

static void test_params_clamping() {
    run_test("Clamp num_draft to [1, 32]", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams p = {0, 0.5, 3, 256};
        p = optimizer.clamp_params(p);
        ASSERT_EQ(p.num_draft, 1);

        eagle::EagleParams p2 = {64, 0.5, 3, 256};
        p2 = optimizer.clamp_params(p2);
        ASSERT_EQ(p2.num_draft, 32);

        eagle::EagleParams p3 = {8, 0.5, 3, 256};
        p3 = optimizer.clamp_params(p3);
        ASSERT_EQ(p3.num_draft, 8); // unchanged
    });

    run_test("Clamp acceptance_threshold to [0.1, 0.95]", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams p = {8, 0.0, 3, 256};
        p = optimizer.clamp_params(p);
        ASSERT_NEAR(p.acceptance_threshold, 0.1, 0.001);

        eagle::EagleParams p2 = {8, 1.0, 3, 256};
        p2 = optimizer.clamp_params(p2);
        ASSERT_NEAR(p2.acceptance_threshold, 0.95, 0.001);

        eagle::EagleParams p3 = {8, 0.5, 3, 256};
        p3 = optimizer.clamp_params(p3);
        ASSERT_NEAR(p3.acceptance_threshold, 0.5, 0.001); // unchanged
    });

    run_test("Clamp draft_min_tokens to [1, 16]", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams p = {8, 0.5, 0, 256};
        p = optimizer.clamp_params(p);
        ASSERT_EQ(p.draft_min_tokens, 1);

        eagle::EagleParams p2 = {8, 0.5, 100, 256};
        p2 = optimizer.clamp_params(p2);
        ASSERT_EQ(p2.draft_min_tokens, 16);
    });

    run_test("Clamp max_tokens to [32, 1024]", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams p = {8, 0.5, 3, 1};
        p = optimizer.clamp_params(p);
        ASSERT_EQ(p.max_tokens, 32);

        eagle::EagleParams p2 = {8, 0.5, 3, 4096};
        p2 = optimizer.clamp_params(p2);
        ASSERT_EQ(p2.max_tokens, 1024);
    });

    run_test("Clamp all fields at once", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams p = {0, 0.0, 0, 1};
        p = optimizer.clamp_params(p);
        ASSERT_EQ(p.num_draft, 1);
        ASSERT_NEAR(p.acceptance_threshold, 0.1, 0.001);
        ASSERT_EQ(p.draft_min_tokens, 1);
        ASSERT_EQ(p.max_tokens, 32);

        eagle::EagleParams p2 = {64, 1.0, 100, 4096};
        p2 = optimizer.clamp_params(p2);
        ASSERT_EQ(p2.num_draft, 32);
        ASSERT_NEAR(p2.acceptance_threshold, 0.95, 0.001);
        ASSERT_EQ(p2.draft_min_tokens, 16);
        ASSERT_EQ(p2.max_tokens, 1024);
    });
}

// ── Test: Save/Load params roundtrip ────────────────────────────────────────

static void test_save_load_params() {
    run_test("Save and load params roundtrip", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams params = {12, 0.65, 5, 512};
        eagle::ControlState state = eagle::ControlState::NORMAL;

        std::string test_path = "/tmp/eagle_test_params.json";
        bool saved = optimizer.save_params(test_path, params, state);
        ASSERT_TRUE(saved);

        // Verify file exists and has content
        std::ifstream f(test_path);
        std::string content((std::istreambuf_iterator<char>(f)),
                             std::istreambuf_iterator<char>());
        ASSERT_TRUE(content.find("num_draft") != std::string::npos);
        ASSERT_TRUE(content.find("acceptance_threshold") != std::string::npos);
        ASSERT_TRUE(content.find("state") != std::string::npos);
        ASSERT_TRUE(content.find("NORMAL") != std::string::npos);

        fs::remove(test_path);
    });

    run_test("Save params with different states", [] {
        eagle::ParamsOptimizer optimizer;

        eagle::EagleParams params = {8, 0.5, 3, 256};

        std::string test_path = "/tmp/eagle_test_params_state.json";

        // Save STRESS
        optimizer.save_params(test_path, params, eagle::ControlState::STRESS);
        std::ifstream f1(test_path);
        std::string content1((std::istreambuf_iterator<char>(f1)),
                              std::istreambuf_iterator<char>());
        ASSERT_TRUE(content1.find("STRESS") != std::string::npos);

        // Save IDLE
        optimizer.save_params(test_path, params, eagle::ControlState::IDLE);
        std::ifstream f2(test_path);
        std::string content2((std::istreambuf_iterator<char>(f2)),
                              std::istreambuf_iterator<char>());
        ASSERT_TRUE(content2.find("IDLE") != std::string::npos);

        // Save CRITICAL
        optimizer.save_params(test_path, params, eagle::ControlState::CRITICAL);
        std::ifstream f3(test_path);
        std::string content3((std::istreambuf_iterator<char>(f3)),
                              std::istreambuf_iterator<char>());
        ASSERT_TRUE(content3.find("CRITICAL") != std::string::npos);

        fs::remove(test_path);
    });
}

// ── Test: JSON parser edge cases ────────────────────────────────────────────

static void test_json_parser() {
    run_test("JSON parser handles nested objects", [] {
        std::string test_path = "/tmp/eagle_test_nested.json";
        std::ofstream f(test_path);
        f << R"({
            "pid": {
                "kp": 1.5,
                "ki": 0.15,
                "kd": 0.03,
                "setpoint": 38.0
            }
        })" << std::endl;
        f.close();

        eagle::ParamsOptimizer optimizer;
        eagle::ControllerConfig cfg = optimizer.load_config(test_path);

        ASSERT_NEAR(cfg.pid.kp, 1.5, 0.01);
        ASSERT_NEAR(cfg.pid.ki, 0.15, 0.01);
        ASSERT_NEAR(cfg.pid.kd, 0.03, 0.01);
        ASSERT_NEAR(cfg.pid.setpoint, 38.0, 0.01);

        fs::remove(test_path);
    });

    run_test("JSON parser handles whitespace variations", [] {
        std::string test_path = "/tmp/eagle_test_whitespace.json";
        std::ofstream f(test_path);
        f << "{\"server_url\":\"http://test:9999\",\"poll_interval_ms\":500}" << std::endl;
        f.close();

        eagle::ParamsOptimizer optimizer;
        eagle::ControllerConfig cfg = optimizer.load_config(test_path);

        ASSERT_EQ(cfg.server_url, "http://test:9999");
        ASSERT_EQ(cfg.poll_interval_ms, 500);

        fs::remove(test_path);
    });
}

// ── Main ────────────────────────────────────────────────────────────────────

#ifndef TEST_RUNNER
int main() {
    std::cout << "=== EAGLE ParamsOptimizer Unit Tests ===" << std::endl;

    test_config_loading();
    test_params_validation();
    test_params_clamping();
    test_save_load_params();
    test_json_parser();

    print_summary();

    return (g_test_failed > 0) ? 1 : 0;
}
#endif
