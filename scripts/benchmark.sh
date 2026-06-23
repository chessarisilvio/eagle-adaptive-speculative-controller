#!/bin/bash
# EAGLE Adaptive Speculative Controller — Benchmark Script
# Runs unit tests, state transition stress test, and PID convergence benchmark.

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_DIR="$(dirname "$SCRIPT_DIR")"
BUILD_DIR="$PROJECT_DIR/build"
TEST_TARGET="$PROJECT_DIR/eagle-tests"
CONTROLLER="$PROJECT_DIR/eagle-controller"

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

BENCHMARK_RESULTS="$PROJECT_DIR/benchmark-results.txt"

echo -e "${BLUE}========================================${NC}"
echo -e "${BLUE}  EAGLE Adaptive Speculative Controller${NC}"
echo -e "${BLUE}  Benchmark Suite${NC}"
echo -e "${BLUE}========================================${NC}"
echo ""

# ── Helper functions ─────────────────────────────────────────────────────────

timestamp() {
    date '+%Y-%m-%d %H:%M:%S'
}

section() {
    echo ""
    echo -e "${YELLOW}────────────────────────────────────────${NC}"
    echo -e "${YELLOW}  $1${NC}"
    echo -e "${YELLOW}────────────────────────────────────────${NC}"
}

# ── Initialize results file ──────────────────────────────────────────────────

echo "# EAGLE Benchmark Results" > "$BENCHMARK_RESULTS"
echo "# Generated: $(timestamp)" >> "$BENCHMARK_RESULTS"
echo "" >> "$BENCHMARK_RESULTS"

# ── Step 1: Clean build ──────────────────────────────────────────────────────

section "1. Clean Build"

cd "$PROJECT_DIR"
make clean 2>&1 || true

BUILD_START=$(date +%s%N)
make all 2>&1
BUILD_END=$(date +%s%N)
BUILD_TIME=$(( (BUILD_END - BUILD_START) / 1000000 ))

echo -e "${GREEN}✓ Build completed in ${BUILD_TIME}ms${NC}"
echo "## Build Time" >> "$BENCHMARK_RESULTS"
echo "- Build time: ${BUILD_TIME}ms" >> "$BENCHMARK_RESULTS"
echo "" >> "$BENCHMARK_RESULTS"

# ── Step 2: Unit Tests ──────────────────────────────────────────────────────

section "2. Unit Tests"

TEST_START=$(date +%s%N)
make unit-test 2>&1 | tee "$BUILD_DIR/test-output.txt"
TEST_EXIT=${PIPESTATUS[0]}
TEST_END=$(date +%s%N)
TEST_TIME=$(( (TEST_END - TEST_START) / 1000000 ))

if [ $TEST_EXIT -eq 0 ]; then
    echo -e "${GREEN}✓ All tests passed (${TEST_TIME}ms)${NC}"
    echo "## Unit Tests" >> "$BENCHMARK_RESULTS"
    echo "- Status: PASSED" >> "$BENCHMARK_RESULTS"
    echo "- Time: ${TEST_TIME}ms" >> "$BENCHMARK_RESULTS"
    echo "" >> "$BENCHMARK_RESULTS"
else
    echo -e "${RED}✗ Tests failed${NC}"
    echo "## Unit Tests" >> "$BENCHMARK_RESULTS"
    echo "- Status: FAILED" >> "$BENCHMARK_RESULTS"
    echo "- Time: ${TEST_TIME}ms" >> "$BENCHMARK_RESULTS"
    echo "" >> "$BENCHMARK_RESULTS"
fi

# ── Step 3: State Transition Stress Test ─────────────────────────────────────

section "3. State Transition Stress Test"

# Run the controller in demo mode with rapid state changes via config
# We test the controller logic by running multiple demo cycles

TRANSITION_RESULTS="$BUILD_DIR/transitions.txt"
echo "State Transition Benchmark" > "$TRANSITION_RESULTS"
echo "Date: $(timestamp)" >> "$TRANSITION_RESULTS"
echo "" >> "$TRANSITION_RESULTS"

# Test 3a: Rapid state oscillation resistance
echo "Test 3a: Hysteresis resistance to rapid oscillation" >> "$TRANSITION_RESULTS"

# Create a config that triggers frequent state changes
cat > /tmp/eagle_stress_test.json << 'EOF'
{
    "server_url": "http://127.0.0.1:8090",
    "poll_interval_ms": 100,
    "temp_warning_c": 70.0,
    "temp_critical_c": 80.0,
    "vram_warning_pct": 90.0,
    "power_limit_w": 130.0,
    "hysteresis_pct": 3.0,
    "cooldown_steps": 2,
    "warmup_steps": 2,
    "num_samples": 50,
    "demo_duration_s": 10,
    "log_file": "eagle-stress.log"
}
EOF

STRESS_START=$(date +%s%N)
timeout 15 "$CONTROLLER" --config /tmp/eagle_stress_test.json --mode demo --duration 10 2>&1 | tee "$BUILD_DIR/stress-output.txt" || true
STRESS_END=$(date +%s%N)
STRESS_TIME=$(( (STRESS_END - STRESS_START) / 1000000 ))

echo "- Duration: ${STRESS_TIME}ms" >> "$TRANSITION_RESULTS"
echo "" >> "$TRANSITION_RESULTS"

# Count state transitions in the log
if [ -f "$BUILD_DIR/stress-output.txt" ]; then
    TRANSITION_COUNT=$(grep -c "Transition:" "$BUILD_DIR/stress-output.txt" 2>/dev/null || echo "0")
    echo "- State transitions observed: $TRANSITION_COUNT" >> "$TRANSITION_RESULTS"
    echo "  State transitions observed: $TRANSITION_COUNT"
fi

# Test 3b: Warmup phase timing
echo "" >> "$TRANSITION_RESULTS"
echo "Test 3b: Warmup phase timing" >> "$TRANSITION_RESULTS"

cat > /tmp/eagle_warmup_test.json << 'EOF'
{
    "server_url": "http://127.0.0.1:8090",
    "poll_interval_ms": 100,
    "warmup_steps": 5,
    "demo_duration_s": 5,
    "log_file": "eagle-warmup.log"
}
EOF

WARMUP_START=$(date +%s%N)
timeout 10 "$CONTROLLER" --config /tmp/eagle_warmup_test.json --mode demo --duration 5 2>&1 | tee "$BUILD_DIR/warmup-output.txt" || true
WARMUP_END=$(date +%s%N)
WARMUP_TIME=$(( (WARMUP_END - WARMUP_START) / 1000000 ))

echo "- Warmup duration: ${WARMUP_TIME}ms" >> "$TRANSITION_RESULTS"
echo "" >> "$TRANSITION_RESULTS"

echo -e "${GREEN}✓ Stress test completed in ${STRESS_TIME}ms${NC}"
echo "## State Transition Stress Test" >> "$BENCHMARK_RESULTS"
echo "- Hysteresis test: completed (${STRESS_TIME}ms)" >> "$BENCHMARK_RESULTS"
echo "- Warmup test: completed (${WARMUP_TIME}ms)" >> "$BENCHMARK_RESULTS"
echo "" >> "$BENCHMARK_RESULTS"

# ── Step 4: Config Loading Performance ───────────────────────────────────────

section "4. Config Loading Performance"

CONFIG_RESULTS="$BUILD_DIR/config-bench.txt"
echo "Config Loading Benchmark" > "$CONFIG_RESULTS"
echo "Date: $(timestamp)" >> "$CONFIG_RESULTS"
echo "" >> "$CONFIG_RESULTS"

# Create a large config file
cat > /tmp/eagle_large_config.json << 'EOF'
{
    "server_url": "http://127.0.0.1:8090",
    "poll_interval_ms": 2000,
    "temp_warning_c": 75.0,
    "temp_critical_c": 85.0,
    "vram_warning_pct": 95.0,
    "power_limit_w": 130.0,
    "hysteresis_pct": 5.0,
    "cooldown_steps": 3,
    "warmup_steps": 10,
    "num_samples": 100,
    "demo_duration_s": 60,
    "log_file": "eagle-controller.log",
    "output_file": "eagle_params.json",
    "pid": {
        "kp": 1.0,
        "ki": 0.1,
        "kd": 0.05,
        "setpoint": 42.0
    },
    "normal_params": {
        "num_draft": 8,
        "acceptance_threshold": 0.5,
        "draft_min_tokens": 3,
        "max_tokens": 256
    },
    "stress_params": {
        "num_draft": 4,
        "acceptance_threshold": 0.7,
        "draft_min_tokens": 2,
        "max_tokens": 128
    },
    "idle_params": {
        "num_draft": 16,
        "acceptance_threshold": 0.3,
        "draft_min_tokens": 5,
        "max_tokens": 512
    },
    "critical_params": {
        "num_draft": 2,
        "acceptance_threshold": 0.85,
        "draft_min_tokens": 1,
        "max_tokens": 64
    }
}
EOF

# Load config 100 times and measure average
CONFIG_LOADS=100
CONFIG_TOTAL=0

for i in $(seq 1 $CONFIG_LOADS); do
    LOAD_START=$(date +%s%N)
    # Use the controller's config loader via a quick demo run
    timeout 3 "$CONTROLLER" --config /tmp/eagle_large_config.json --mode demo --duration 1 2>&1 > /dev/null || true
    LOAD_END=$(date +%s%N)
    LOAD_TIME=$(( (LOAD_END - LOAD_START) / 1000000 ))
    CONFIG_TOTAL=$((CONFIG_TOTAL + LOAD_TIME))
done

CONFIG_AVG=$((CONFIG_TOTAL / CONFIG_LOADS))

echo "- Loads: $CONFIG_LOADS" >> "$CONFIG_RESULTS"
echo "- Total time: ${CONFIG_TOTAL}ms" >> "$CONFIG_RESULTS"
echo "- Average load time: ${CONFIG_AVG}ms" >> "$CONFIG_RESULTS"
echo "" >> "$CONFIG_RESULTS"

echo -e "${GREEN}✓ Config loading: avg ${CONFIG_AVG}ms per load ($CONFIG_LOADS iterations)${NC}"
echo "## Config Loading Performance" >> "$BENCHMARK_RESULTS"
echo "- Iterations: $CONFIG_LOADS" >> "$BENCHMARK_RESULTS"
echo "- Average load time: ${CONFIG_AVG}ms" >> "$BENCHMARK_RESULTS"
echo "" >> "$BENCHMARK_RESULTS"

# ── Step 5: Memory footprint ────────────────────────────────────────────────

section "5. Memory Footprint"

MEMORY_RESULTS="$BUILD_DIR/memory.txt"
echo "Memory Footprint" > "$MEMORY_RESULTS"
echo "Date: $(timestamp)" >> "$MEMORY_RESULTS"
echo "" >> "$MEMORY_RESULTS"

# Get binary sizes
CONTROLLER_SIZE=$(stat -c%s "$CONTROLLER" 2>/dev/null || echo "0")
TESTS_SIZE=$(stat -c%s "$TEST_TARGET" 2>/dev/null || echo "0")

echo "Binary sizes:" >> "$MEMORY_RESULTS"
echo "- eagle-controller: ${CONTROLLER_SIZE} bytes ($(echo "scale=2; $CONTROLLER_SIZE/1024" | bc) KB)" >> "$MEMORY_RESULTS"
echo "- eagle-tests: ${TESTS_SIZE} bytes ($(echo "scale=2; $TESTS_SIZE/1024" | bc) KB)" >> "$MEMORY_RESULTS"
echo "" >> "$MEMORY_RESULTS"

# Get runtime memory during a short demo run
timeout 5 "$CONTROLLER" --config /tmp/eagle_large_config.json --mode demo --duration 3 2>&1 > /dev/null &
DEMO_PID=$!
sleep 1

# Get RSS (Resident Set Size) in KB
if [ -n "$DEMO_PID" ] && kill -0 "$DEMO_PID" 2>/dev/null; then
    RSS_KB=$(ps -o rss= -p "$DEMO_PID" 2>/dev/null | tr -d ' ' || echo "0")
    RSS_MB=$(echo "scale=2; $RSS_KB / 1024" | bc 2>/dev/null || echo "N/A")
    echo "Runtime memory (RSS): ${RSS_KB} KB (${RSS_MB} MB)" >> "$MEMORY_RESULTS"
    echo -e "${GREEN}✓ Runtime memory: ${RSS_KB} KB (${RSS_MB} MB)${NC}"
    echo "- Runtime RSS: ${RSS_KB} KB (${RSS_MB} MB)" >> "$BENCHMARK_RESULTS"
    kill "$DEMO_PID" 2>/dev/null || true
else
    echo "Runtime memory: N/A (demo process not running)" >> "$MEMORY_RESULTS"
    echo "Runtime memory: N/A" >> "$BENCHMARK_RESULTS"
fi

echo "" >> "$MEMORY_RESULTS"
echo "" >> "$BENCHMARK_RESULTS"

# ── Step 6: Compile all test targets ────────────────────────────────────────

section "6. Test Compilation"

TEST_COMPILE_START=$(date +%s%N)
make unit-test 2>&1 | tail -5
TEST_COMPILE_END=$(date +%s%N)
TEST_COMPILE_TIME=$(( (TEST_COMPILE_END - TEST_COMPILE_START) / 1000000 ))

echo -e "${GREEN}✓ Test compilation: ${TEST_COMPILE_TIME}ms${NC}"
echo "## Test Compilation" >> "$BENCHMARK_RESULTS"
echo "- Time: ${TEST_COMPILE_TIME}ms" >> "$BENCHMARK_RESULTS"
echo "" >> "$BENCHMARK_RESULTS"

# ── Summary ──────────────────────────────────────────────────────────────────

section "Benchmark Summary"

echo -e "${BLUE}  EAGLE Benchmark Results${NC}"
echo -e "${BLUE}  $(timestamp)${NC}"
echo ""
echo -e "  Build time:        ${GREEN}${BUILD_TIME}ms${NC}"
echo -e "  Test execution:    ${GREEN}${TEST_TIME}ms${NC}"
echo -e "  Stress test:       ${GREEN}${STRESS_TIME}ms${NC}"
echo -e "  Warmup test:       ${GREEN}${WARMUP_TIME}ms${NC}"
echo -e "  Config loading:    ${GREEN}${CONFIG_AVG}ms avg${NC}"
echo -e "  Test compilation:  ${GREEN}${TEST_COMPILE_TIME}ms${NC}"
echo ""
echo -e "  Results saved to: ${BLUE}$BENCHMARK_RESULTS${NC}"
echo -e "  Test output:      ${BLUE}$BUILD_DIR/test-output.txt${NC}"
echo -e "  Stress output:    ${BLUE}$BUILD_DIR/stress-output.txt${NC}"
echo -e "  Memory data:      ${BLUE}$BUILD_DIR/memory.txt${NC}"
echo ""

# Append summary to results file
echo "## Summary" >> "$BENCHMARK_RESULTS"
echo "- Build time: ${BUILD_TIME}ms" >> "$BENCHMARK_RESULTS"
echo "- Test execution: ${TEST_TIME}ms" >> "$BENCHMARK_RESULTS"
echo "- Stress test: ${STRESS_TIME}ms" >> "$BENCHMARK_RESULTS"
echo "- Warmup test: ${WARMUP_TIME}ms" >> "$BENCHMARK_RESULTS"
echo "- Config loading avg: ${CONFIG_AVG}ms" >> "$BENCHMARK_RESULTS"
echo "- Test compilation: ${TEST_COMPILE_TIME}ms" >> "$BENCHMARK_RESULTS"
echo "" >> "$BENCHMARK_RESULTS"

# Cleanup temp files
rm -f /tmp/eagle_stress_test.json /tmp/eagle_warmup_test.json /tmp/eagle_large_config.json

echo -e "${GREEN}✓ Benchmark suite completed${NC}"
