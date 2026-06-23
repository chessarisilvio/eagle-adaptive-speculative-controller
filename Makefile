# EAGLE Adaptive Speculative Controller — Makefile

CXX      := g++
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wpedantic -Iinclude
LDFLAGS  := -l:libnvidia-ml.so.1 -lcurl

SRCDIR   := src
BUILDDIR := build
TESTDIR  := tests
BINDIR   := .

SRCS := $(SRCDIR)/main.cpp \
        $(SRCDIR)/nvml_monitor.cpp \
        $(SRCDIR)/http_monitor.cpp \
        $(SRCDIR)/controller.cpp \
        $(SRCDIR)/params_optimizer.cpp \
        $(SRCDIR)/logger.cpp

OBJS := $(patsubst $(SRCDIR)/%.cpp,$(BUILDDIR)/%.o,$(SRCS))

# Unity-build test runner (controller + params, no system deps)
TEST_RUNNER_OBJ := $(BUILDDIR)/test_runner.o

# Objects needed for unit test binary
UNIT_TEST_OBJS := $(TEST_RUNNER_OBJ) \
                  $(BUILDDIR)/controller.o \
                  $(BUILDDIR)/params_optimizer.o \
                  $(BUILDDIR)/logger.o

# Objects for monitor test binary (needs libnvidia-ml, libcurl)
MONITOR_TEST_OBJS := $(BUILDDIR)/test_monitor.o \
                     $(BUILDDIR)/nvml_monitor.o \
                     $(BUILDDIR)/http_monitor.o \
                     $(BUILDDIR)/logger.o

MONITOR_TEST_BIN := build/eagle-monitor-tests

TARGET := eagle-controller
TEST_TARGET := eagle-tests

.PHONY: all clean test unit-test integration-test

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)
	@echo "Build completato: $(TARGET)"

$(BUILDDIR)/%.o: $(SRCDIR)/%.cpp | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -I$(SRCDIR) -c -o $@ $<

$(BUILDDIR)/%.o: $(TESTDIR)/%.cpp | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -I$(TESTDIR) -c -o $@ $<

# Unity-build test runner: compiles test_runner.cpp (which #includes both test files)
$(TEST_RUNNER_OBJ): $(TESTDIR)/test_runner.cpp | $(BUILDDIR)
	$(CXX) $(CXXFLAGS) -I$(TESTDIR) -c -o $@ $<

$(BUILDDIR):
	mkdir -p $(BUILDDIR)

# Unit tests: controller + params (no system deps, unity build via test_runner.cpp)
unit-test: $(UNIT_TEST_OBJS)
	$(CXX) $(CXXFLAGS) -o $(TEST_TARGET) $^
	./$(TEST_TARGET)

# Monitor tests binary (needs libnvidia-ml, libcurl)
$(MONITOR_TEST_BIN): $(MONITOR_TEST_OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LDFLAGS)

# Full test suite: unit tests + monitor tests
test: unit-test $(MONITOR_TEST_BIN)
	./$(MONITOR_TEST_BIN)

integration-test: $(TARGET)
	@echo "=== Integration Test ==="
	@echo "Verifica server attivo..."
	@curl -sf http://127.0.0.1:8090/health > /dev/null || { echo "ERRORE: server non attivo su :8090"; exit 1; }
	@echo "Server OK — avvio test 30s..."
	timeout 30 ./$(TARGET) --config config.json --mode demo --duration 30 || true
	@echo "=== Integration Test completato ==="

clean:
	rm -rf $(BUILDDIR) $(TARGET) $(TEST_TARGET)
