#include "test_common.h"
#include "eagle/nvml_monitor.h"
#include "eagle/http_monitor.h"
#include "eagle/state_machine.h"

#include <iostream>

// ── Test: NVML Monitor availability ─────────────────────────────────────────

static void test_nvml_monitor() {
    run_test("NVML monitor init (may fail if no GPU access)", [] {
        eagle::NvmlMonitor monitor;

        bool init_ok = monitor.init();
        if (init_ok) {
            ASSERT_TRUE(monitor.is_available());
            ASSERT_EQ(monitor.last_error(), "");

            auto metrics = monitor.read_metrics();
            ASSERT_TRUE(metrics.has_value());

            // Verify metrics structure
            ASSERT_GT(metrics->temperature_c, 0.0f);
            ASSERT_GT(metrics->vram_total_mb, 0);
            ASSERT_LE(metrics->vram_used_mb, metrics->vram_total_mb);
            ASSERT_GE(metrics->vram_pct, 0.0f);
            ASSERT_LE(metrics->vram_pct, 100.0f);
            ASSERT_GE(metrics->util_gpu_pct, 0.0f);
            ASSERT_LE(metrics->util_gpu_pct, 100.0f);
            ASSERT_GE(metrics->power_w, 0.0f);

            monitor.shutdown();
            ASSERT_FALSE(monitor.is_available());
        } else {
            // NVML not available (expected in CI/container)
            ASSERT_FALSE(monitor.is_available());
            ASSERT_FALSE(monitor.last_error().empty());
        }
    });

    run_test("NVML monitor read_metrics returns nullopt when not initialized", [] {
        eagle::NvmlMonitor monitor;
        auto metrics = monitor.read_metrics();
        ASSERT_FALSE(metrics.has_value());
        ASSERT_FALSE(monitor.last_error().empty());
    });
}

// ── Test: HTTP Monitor health check ─────────────────────────────────────────

static void test_http_monitor() {
    run_test("HTTP monitor health check (may fail if no server)", [] {
        eagle::HttpMonitor monitor;
        monitor.init("http://127.0.0.1:8090");

        bool healthy = monitor.health_check();
        if (healthy) {
            ASSERT_EQ(monitor.last_error(), "");
        } else {
            // Server not running (expected in CI)
            ASSERT_FALSE(monitor.last_error().empty());
        }
    });

    run_test("HTTP monitor last_error after init", [] {
        eagle::HttpMonitor monitor;
        monitor.init("http://127.0.0.1:12345");
        // Should not crash, error message should be set after failed read
        auto metrics = monitor.read_metrics();
        ASSERT_FALSE(metrics.has_value());
        ASSERT_FALSE(monitor.last_error().empty());
    });
}

// ── Test: Metrics structure validity ────────────────────────────────────────

static void test_metrics_structures() {
    run_test("GpuMetrics default construction", [] {
        eagle::GpuMetrics m;
        // Just verify it compiles and doesn't crash
        ASSERT_GT(m.timestamp, 0.0);
    });

    run_test("ServerMetrics default construction", [] {
        eagle::ServerMetrics m;
        ASSERT_GT(m.timestamp, 0.0);
    });
}

// ── Test: EagleParams structure ─────────────────────────────────────────────

static void test_eagle_params() {
    run_test("EagleParams default values", [] {
        eagle::ControllerConfig cfg;
        ASSERT_GT(cfg.normal_params.num_draft, 0);
        ASSERT_GT(cfg.normal_params.acceptance_threshold, 0.0);
        ASSERT_GT(cfg.normal_params.max_tokens, 0);
    });

    run_test("All state params are distinct", [] {
        eagle::ControllerConfig cfg;
        // Verify each state has different params
        ASSERT_NE(cfg.normal_params.num_draft, cfg.stress_params.num_draft);
        ASSERT_NE(cfg.normal_params.num_draft, cfg.idle_params.num_draft);
        ASSERT_NE(cfg.normal_params.num_draft, cfg.critical_params.num_draft);
    });
}

// ── Main ────────────────────────────────────────────────────────────────────

int main() {
    std::cout << "=== EAGLE Monitor Unit Tests ===" << std::endl;

    test_nvml_monitor();
    test_http_monitor();
    test_metrics_structures();
    test_eagle_params();

    print_summary();

    return (g_test_failed > 0) ? 1 : 0;
}
