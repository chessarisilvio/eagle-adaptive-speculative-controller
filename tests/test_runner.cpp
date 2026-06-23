// Unified test runner — unity build, no system deps (no NVML, no libcurl)
#define TEST_RUNNER
#include "test_controller.cpp"
#include "test_params.cpp"

int main() {
    std::cout << "=== EAGLE Unit Test Suite ===" << std::endl;

    std::cout << "\n-- Controller Tests --" << std::endl;
    test_controller_init();
    test_determine_state();
    test_warmup();
    test_transitions();
    test_params_for_state();
    test_pid_adjustment();
    test_throughput_history();
    test_state_strings();

    std::cout << "\n-- ParamsOptimizer Tests --" << std::endl;
    test_config_loading();
    test_params_validation();
    test_params_clamping();
    test_save_load_params();
    test_json_parser();

    int total_failures = 0;
    for (const auto& r : g_results) {
        if (!r.passed) total_failures++;
    }

    std::cout << "\n=== Suite Summary ===" << std::endl;
    if (total_failures == 0) {
        std::cout << "All tests PASSED" << std::endl;
    } else {
        std::cout << total_failures << " assertion(s) FAILED:" << std::endl;
        for (const auto& r : g_results) {
            if (!r.passed) {
                std::cout << "  - " << r.name;
                if (!r.detail.empty()) std::cout << " [" << r.detail << "]";
                std::cout << std::endl;
            }
        }
    }
    std::cout << "=====================" << std::endl;

    return total_failures > 0 ? 1 : 0;
}
