#include "test_common.h"
#include "eagle/controller.h"
#include "eagle/state_machine.h"

#include <iostream>
#include <cmath>

using eagle::EagleParams;

// ── Test: Controller initialization ─────────────────────────────────────────

static void test_controller_init() {
    run_test("Controller initialization", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 3;
        cfg.cooldown_steps = 2;
        cfg.hysteresis_pct = 5.0f;

        eagle::Controller ctrl(cfg);

        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::WARMUP);
        ASSERT_EQ(ctrl.get_params().num_draft, cfg.normal_params.num_draft);
        ASSERT_NEAR(ctrl.get_params().acceptance_threshold,
                    cfg.normal_params.acceptance_threshold, 0.001);
    });
}

// ── Test: State determination ───────────────────────────────────────────────

static void test_determine_state() {
    run_test("State determination - NORMAL", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.temp_warning_c = 75.0f;
        cfg.temp_critical_c = 85.0f;
        cfg.vram_warning_pct = 95.0f;
        cfg.power_limit_w = 130.0f;

        eagle::Controller ctrl(cfg);

        // Normal GPU metrics
        auto gpu = make_gpu(60.0f, 80.0f, 50.0f, 60.0f, 100.0f);
        auto srv = make_server(42.0);

        EagleParams params = ctrl.tick(gpu, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::NORMAL);
    });

    run_test("State determination - STRESS (high temp)", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.temp_warning_c = 75.0f;
        cfg.temp_critical_c = 85.0f;

        eagle::Controller ctrl(cfg);

        auto gpu = make_gpu(78.0f, 90.0f, 60.0f, 70.0f, 110.0f);
        auto srv = make_server(35.0);

        EagleParams params = ctrl.tick(gpu, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::STRESS);
    });

    run_test("State determination - STRESS (high VRAM)", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.temp_warning_c = 75.0f;
        cfg.temp_critical_c = 85.0f;

        eagle::Controller ctrl(cfg);

        auto gpu = make_gpu(65.0f, 85.0f, 50.0f, 92.0f, 100.0f);
        auto srv = make_server(40.0);

        EagleParams params = ctrl.tick(gpu, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::STRESS);
    });

    run_test("State determination - CRITICAL (temp)", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.temp_warning_c = 75.0f;
        cfg.temp_critical_c = 85.0f;
        cfg.vram_warning_pct = 95.0f;
        cfg.power_limit_w = 130.0f;

        eagle::Controller ctrl(cfg);

        auto gpu = make_gpu(87.0f, 95.0f, 70.0f, 80.0f, 125.0f);
        auto srv = make_server(30.0);

        EagleParams params = ctrl.tick(gpu, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::CRITICAL);
    });

    run_test("State determination - CRITICAL (VRAM)", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.temp_warning_c = 75.0f;
        cfg.temp_critical_c = 85.0f;
        cfg.vram_warning_pct = 95.0f;
        cfg.power_limit_w = 130.0f;

        eagle::Controller ctrl(cfg);

        auto gpu = make_gpu(70.0f, 90.0f, 60.0f, 96.0f, 110.0f);
        auto srv = make_server(38.0);

        EagleParams params = ctrl.tick(gpu, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::CRITICAL);
    });

    run_test("State determination - CRITICAL (power)", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.temp_warning_c = 75.0f;
        cfg.temp_critical_c = 85.0f;
        cfg.vram_warning_pct = 95.0f;
        cfg.power_limit_w = 130.0f;

        eagle::Controller ctrl(cfg);

        // Power at 95% of limit = 123.5W
        auto gpu = make_gpu(70.0f, 80.0f, 50.0f, 70.0f, 124.0f);
        auto srv = make_server(40.0);

        EagleParams params = ctrl.tick(gpu, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::CRITICAL);
    });

    run_test("State determination - IDLE (low util)", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.temp_warning_c = 75.0f;
        cfg.temp_critical_c = 85.0f;

        eagle::Controller ctrl(cfg);

        auto gpu = make_gpu(40.0f, 20.0f, 10.0f, 30.0f, 30.0f);
        auto srv = make_server(10.0);

        EagleParams params = ctrl.tick(gpu, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::IDLE);
    });
}

// ── Test: Warmup phase ──────────────────────────────────────────────────────

static void test_warmup() {
    run_test("Warmup phase collects samples", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 5;
        cfg.cooldown_steps = 2;

        eagle::Controller ctrl(cfg);

        // During warmup, state should remain WARMUP
        for (int i = 0; i < 4; i++) {
            auto gpu = make_gpu(60.0f, 80.0f, 50.0f, 60.0f, 100.0f);
            auto srv = make_server(40.0 + i);
            ctrl.tick(gpu, srv);
            ASSERT_EQ(ctrl.get_state(), eagle::ControlState::WARMUP);
        }
    });

    run_test("Warmup exits after warmup_steps", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 3;
        cfg.cooldown_steps = 2;

        eagle::Controller ctrl(cfg);

        for (int i = 0; i < 3; i++) {
            auto gpu = make_gpu(60.0f, 80.0f, 50.0f, 60.0f, 100.0f);
            auto srv = make_server(40.0);
            ctrl.tick(gpu, srv);
        }

        // After 3 warmup ticks, should transition to NORMAL
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::NORMAL);
    });
}

// ── Test: State transitions ─────────────────────────────────────────────────

static void test_transitions() {
    run_test("NORMAL -> STRESS transition", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.cooldown_steps = 1;
        cfg.temp_warning_c = 75.0f;

        eagle::Controller ctrl(cfg);

        // Start in NORMAL
        auto gpu_normal = make_gpu(60.0f, 80.0f, 50.0f, 60.0f, 100.0f);
        auto srv = make_server(42.0);
        ctrl.tick(gpu_normal, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::NORMAL);

        // Now push to STRESS
        auto gpu_stress = make_gpu(78.0f, 90.0f, 60.0f, 70.0f, 110.0f);
        ctrl.tick(gpu_stress, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::STRESS);
    });

    run_test("STRESS -> NORMAL with hysteresis", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.cooldown_steps = 2;  // 2 cooldown ticks match the 2 ticks exercised below
        cfg.temp_warning_c = 75.0f;
        cfg.hysteresis_pct = 5.0f;

        eagle::Controller ctrl(cfg);

        // Start in NORMAL
        auto gpu_normal = make_gpu(60.0f, 80.0f, 50.0f, 60.0f, 100.0f);
        auto srv = make_server(42.0);
        ctrl.tick(gpu_normal, srv);

        // Go to STRESS
        auto gpu_stress = make_gpu(78.0f, 90.0f, 60.0f, 70.0f, 110.0f);
        ctrl.tick(gpu_stress, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::STRESS);

        // Return to normal metrics but temp still above threshold - hysteresis
        auto gpu_normal2 = make_gpu(73.0f, 80.0f, 50.0f, 60.0f, 100.0f);
        ctrl.tick(gpu_normal2, srv);
        // Should still be STRESS due to hysteresis (73 > 75-5=70)
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::STRESS);

        // Temp drops below hysteresis threshold
        auto gpu_cool = make_gpu(68.0f, 80.0f, 50.0f, 60.0f, 100.0f);
        ctrl.tick(gpu_cool, srv);
        // 68 < 70, hysteresis cleared, should transition
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::NORMAL);
    });

    run_test("CRITICAL -> NORMAL via cooldown", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.cooldown_steps = 2;  // 2-tick cooldown before returning to NORMAL
        cfg.temp_critical_c = 85.0f;
        cfg.temp_warning_c = 75.0f;
        cfg.hysteresis_pct = 5.0f;

        eagle::Controller ctrl(cfg);

        // Start in NORMAL
        auto gpu_normal = make_gpu(60.0f, 80.0f, 50.0f, 60.0f, 100.0f);
        auto srv = make_server(42.0);
        ctrl.tick(gpu_normal, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::NORMAL);

        // Go to CRITICAL
        auto gpu_crit = make_gpu(87.0f, 95.0f, 70.0f, 80.0f, 125.0f);
        ctrl.tick(gpu_crit, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::CRITICAL);

        // Temp drops to NORMAL zone — cooldown blocks first tick (1/2)
        auto gpu_cool = make_gpu(60.0f, 80.0f, 50.0f, 60.0f, 100.0f);
        ctrl.tick(gpu_cool, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::CRITICAL);

        // Cooldown expires — should transition to NORMAL
        ctrl.tick(gpu_cool, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::NORMAL);
    });
}

// ── Test: Params for states ─────────────────────────────────────────────────

static void test_params_for_state() {
    run_test("Params match state config", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.cooldown_steps = 1;

        eagle::Controller ctrl(cfg);

        auto gpu = make_gpu(60.0f, 80.0f, 50.0f, 60.0f, 100.0f);
        auto srv = make_server(42.0);
        ctrl.tick(gpu, srv);

        // NORMAL params
        ASSERT_EQ(ctrl.get_params().num_draft, cfg.normal_params.num_draft);
        ASSERT_NEAR(ctrl.get_params().acceptance_threshold,
                    cfg.normal_params.acceptance_threshold, 0.001);

        // Go to STRESS
        auto gpu_stress = make_gpu(78.0f, 90.0f, 60.0f, 70.0f, 110.0f);
        ctrl.tick(gpu_stress, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::STRESS);
        ASSERT_EQ(ctrl.get_params().num_draft, cfg.stress_params.num_draft);
        ASSERT_NEAR(ctrl.get_params().acceptance_threshold,
                    cfg.stress_params.acceptance_threshold, 0.001);

        // Go to IDLE
        auto gpu_idle = make_gpu(40.0f, 20.0f, 10.0f, 30.0f, 30.0f);
        ctrl.tick(gpu_idle, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::IDLE);
        ASSERT_EQ(ctrl.get_params().num_draft, cfg.idle_params.num_draft);
        ASSERT_NEAR(ctrl.get_params().acceptance_threshold,
                    cfg.idle_params.acceptance_threshold, 0.001);

        // Go to CRITICAL
        auto gpu_crit = make_gpu(87.0f, 95.0f, 70.0f, 80.0f, 125.0f);
        ctrl.tick(gpu_crit, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::CRITICAL);
        ASSERT_EQ(ctrl.get_params().num_draft, cfg.critical_params.num_draft);
        ASSERT_NEAR(ctrl.get_params().acceptance_threshold,
                    cfg.critical_params.acceptance_threshold, 0.001);
    });
}

// ── Test: PID adjustment ────────────────────────────────────────────────────

static void test_pid_adjustment() {
    run_test("PID adjusts params in NORMAL state", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.cooldown_steps = 1;
        cfg.pid.kp = 1.0;
        cfg.pid.ki = 0.1;
        cfg.pid.kd = 0.05;
        cfg.pid.setpoint = 42.0;

        eagle::Controller ctrl(cfg);

        auto gpu = make_gpu(60.0f, 80.0f, 50.0f, 60.0f, 100.0f);
        auto srv = make_server(42.0);
        ctrl.tick(gpu, srv);
        ASSERT_EQ(ctrl.get_state(), eagle::ControlState::NORMAL);

        double initial_threshold = ctrl.get_params().acceptance_threshold;
        int initial_draft = ctrl.get_params().num_draft;

        // Feed below setpoint -> PID positive -> increase params
        for (int i = 0; i < 5; i++) {
            auto srv_slow = make_server(35.0);
            ctrl.tick(gpu, srv_slow);
        }

        // Threshold should have changed
        ASSERT_TRUE(ctrl.get_params().acceptance_threshold != initial_threshold ||
                    ctrl.get_params().num_draft != initial_draft);
    });

    run_test("PID integral clamping", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.cooldown_steps = 1;
        cfg.pid.kp = 1.0;
        cfg.pid.ki = 0.1;
        cfg.pid.kd = 0.05;
        cfg.pid.setpoint = 42.0;

        eagle::Controller ctrl(cfg);

        auto gpu = make_gpu(60.0f, 80.0f, 50.0f, 60.0f, 100.0f);

        // Feed very low tok/s to saturate integral
        auto srv_slow = make_server(5.0);
        ctrl.tick(gpu, srv_slow);

        // Feed very high tok/s to reverse
        auto srv_fast = make_server(80.0);
        ctrl.tick(gpu, srv_fast);

        // Params should still be in valid range
        ASSERT_GE(ctrl.get_params().acceptance_threshold, 0.1);
        ASSERT_LE(ctrl.get_params().acceptance_threshold, 0.95);
        ASSERT_GE(ctrl.get_params().num_draft, 1);
        ASSERT_LE(ctrl.get_params().num_draft, 32);
    });
}

// ── Test: Throughput history ────────────────────────────────────────────────

static void test_throughput_history() {
    run_test("Throughput history bounded", [] {
        eagle::ControllerConfig cfg;
        cfg.warmup_steps = 1;
        cfg.cooldown_steps = 1;
        cfg.num_samples = 10;

        eagle::Controller ctrl(cfg);

        auto gpu = make_gpu(60.0f, 80.0f, 50.0f, 60.0f, 100.0f);

        // Feed 20 samples
        for (int i = 0; i < 20; i++) {
            auto srv = make_server(30.0 + i);
            ctrl.tick(gpu, srv);
        }

        // History should be bounded to num_samples
        ASSERT_LE(ctrl.get_throughput_history().size(),
                  static_cast<size_t>(cfg.num_samples));
    });
}

// ── Test: State string conversion ───────────────────────────────────────────

static void test_state_strings() {
    run_test("State string conversion", [] {
        ASSERT_EQ(eagle::state_to_string(eagle::ControlState::WARMUP), "WARMUP");
        ASSERT_EQ(eagle::state_to_string(eagle::ControlState::NORMAL), "NORMAL");
        ASSERT_EQ(eagle::state_to_string(eagle::ControlState::STRESS), "STRESS");
        ASSERT_EQ(eagle::state_to_string(eagle::ControlState::IDLE), "IDLE");
        ASSERT_EQ(eagle::state_to_string(eagle::ControlState::CRITICAL), "CRITICAL");
        ASSERT_EQ(eagle::state_to_string(static_cast<eagle::ControlState>(99)), "UNKNOWN");
    });

    run_test("State string parsing", [] {
        ASSERT_EQ(eagle::string_to_state("WARMUP"), eagle::ControlState::WARMUP);
        ASSERT_EQ(eagle::string_to_state("NORMAL"), eagle::ControlState::NORMAL);
        ASSERT_EQ(eagle::string_to_state("STRESS"), eagle::ControlState::STRESS);
        ASSERT_EQ(eagle::string_to_state("IDLE"), eagle::ControlState::IDLE);
        ASSERT_EQ(eagle::string_to_state("CRITICAL"), eagle::ControlState::CRITICAL);
        ASSERT_EQ(eagle::string_to_state("INVALID"), eagle::ControlState::NORMAL);
    });
}

// ── Main ────────────────────────────────────────────────────────────────────

#ifndef TEST_RUNNER
int main() {
    std::cout << "=== EAGLE Controller Unit Tests ===" << std::endl;

    test_controller_init();
    test_determine_state();
    test_warmup();
    test_transitions();
    test_params_for_state();
    test_pid_adjustment();
    test_throughput_history();
    test_state_strings();

    print_summary();

    return (g_test_failed > 0) ? 1 : 0;
}
#endif
