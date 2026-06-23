#pragma once

// Shared test utilities for EAGLE unit tests.
// Provides mock metrics, assertion helpers, and a minimal test runner.

#include <iostream>
#include <string>
#include <vector>
#include <cmath>
#include <sstream>
#include <iomanip>
#include <cassert>
#include <functional>
#include <chrono>

// ── Assertion helpers ────────────────────────────────────────────────────────

static int g_test_passed = 0;
static int g_test_failed = 0;
static int g_test_total = 0;

struct TestResult {
    std::string name;
    bool passed;
    std::string detail;
};

static std::vector<TestResult> g_results;

static void assert_eq_impl(bool cond, const std::string& expr,
                           const std::string& file, int line,
                           const std::string& detail = "") {
    g_test_total++;
    if (cond) {
        g_test_passed++;
    } else {
        g_test_failed++;
        std::ostringstream oss;
        oss << "  FAIL " << file << ":" << line << " " << expr;
        if (!detail.empty()) oss << "  [" << detail << "]";
        std::cerr << oss.str() << std::endl;
        g_results.push_back({expr, false, detail});
    }
}

#define ASSERT_EQ(a, b) assert_eq_impl((a) == (b), #a " == " #b, __FILE__, __LINE__)
#define ASSERT_NE(a, b) assert_eq_impl((a) != (b), #a " != " #b, __FILE__, __LINE__)
#define ASSERT_TRUE(a)  assert_eq_impl((a), #a, __FILE__, __LINE__)
#define ASSERT_FALSE(a) assert_eq_impl(!(a), "!" #a, __FILE__, __LINE__)
#define ASSERT_NEAR(a, b, eps) \
    assert_eq_impl(std::fabs((a) - (b)) < (eps), \
                   #a " ~= " #b " (eps=" #eps ")", __FILE__, __LINE__, \
                   std::to_string(a) + " vs " + std::to_string(b))
#define ASSERT_GT(a, b) assert_eq_impl((a) > (b), #a " > " #b, __FILE__, __LINE__)
#define ASSERT_LT(a, b) assert_eq_impl((a) < (b), #a " < " #b, __FILE__, __LINE__)
#define ASSERT_GE(a, b) assert_eq_impl((a) >= (b), #a " >= " #b, __FILE__, __LINE__)
#define ASSERT_LE(a, b) assert_eq_impl((a) <= (b), #a " <= " #b, __FILE__, __LINE__)

// ── Test runner ──────────────────────────────────────────────────────────────

static void run_test(const std::string& name, std::function<void()> fn) {
    std::cout << "  Test: " << name << " ... ";
    g_test_total = 0;
    g_test_passed = 0;
    g_test_failed = 0;
    fn();
    if (g_test_failed == 0) {
        std::cout << "OK (" << g_test_passed << " assertions)" << std::endl;
    } else {
        std::cout << "FAIL (" << g_test_failed << " failures)" << std::endl;
    }
}

static void print_summary() {
    std::cout << "\n=== Test Summary ===" << std::endl;
    int total = g_test_total;
    int passed = g_test_passed;
    int failed = g_test_failed;
    std::cout << "Total assertions: " << total << std::endl;
    std::cout << "Passed:           " << passed << std::endl;
    std::cout << "Failed:           " << failed << std::endl;

    // Print failed details
    if (!g_results.empty()) {
        std::cout << "\nFailed assertions:" << std::endl;
        for (const auto& r : g_results) {
            if (!r.passed) {
                std::cout << "  - " << r.name;
                if (!r.detail.empty()) std::cout << " [" << r.detail << "]";
                std::cout << std::endl;
            }
        }
    }
    std::cout << "====================" << std::endl;
}

// ── Mock metrics generators ──────────────────────────────────────────────────

#include "eagle/types.h"

static eagle::GpuMetrics make_gpu(float temp, float util_gpu, float util_mem,
                                   float vram_pct, float power_w,
                                   uint64_t vram_used = 12000,
                                   uint64_t vram_total = 24576) {
    eagle::GpuMetrics m{};  // zero-init to avoid uninitialized fields
    m.timestamp = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    m.temperature_c = temp;
    m.util_gpu_pct = util_gpu;
    m.util_mem_pct = util_mem;
    m.power_w = power_w;
    m.power_limit_w = 130.0f;
    m.vram_used_mb = vram_used;
    m.vram_total_mb = vram_total;
    m.vram_pct = vram_pct;
    m.clock_gpu_mhz = 1500.0f;
    m.clock_mem_mhz = 7000.0f;
    return m;
}

static eagle::ServerMetrics make_server(double tok_s, int queue = 0,
                                         bool healthy = true,
                                         int prompt = 100,
                                         int completion = 50,
                                         double tppt = 2.5,
                                         double ttft = 150.0) {
    eagle::ServerMetrics m;
    m.timestamp = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    m.healthy = healthy;
    m.tok_s = tok_s;
    m.prompt_tokens = prompt;
    m.completion_tokens = completion;
    m.total_tokens = prompt + completion;
    m.queue_length = queue;
    m.time_per_token_ms = tppt;
    m.time_to_first_token_ms = ttft;
    return m;
}
