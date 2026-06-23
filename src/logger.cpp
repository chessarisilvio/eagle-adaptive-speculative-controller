#include "eagle/types.h"
#include <fstream>
#include <iostream>
#include <iomanip>
#include <ctime>

namespace eagle {

static std::string timestamp_str(const std::chrono::system_clock::time_point& tp) {
    auto t = std::chrono::system_clock::to_time_t(tp);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        tp - std::chrono::system_clock::from_time_t(t)).count();
    std::tm tm_buf;
    localtime_r(&t, &tm_buf);
    char buf[64];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm_buf);
    static char out[72];
    snprintf(out, sizeof(out), "%s.%03d", buf, (int)ms);
    return std::string(out);
}

class Logger {
    std::ofstream log_stream_;
    bool to_stdout_ = true;

public:
    Logger() = default;

    void open_file(const std::string& path) {
        log_stream_.open(path, std::ios::app);
    }

    void set_stdout(bool on) { to_stdout_ = on; }

    void log(const LogEntry& entry) {
        std::string ts = timestamp_str(entry.time);
        std::string line = "[" + ts + "] [" + entry.level + "] " + entry.message + "\n";

        if (to_stdout_) {
            if (entry.level == "ERROR" || entry.level == "WARN") {
                std::cerr << line;
            } else {
                std::cout << line;
            }
        }
        if (log_stream_.is_open()) {
            log_stream_ << line;
            log_stream_.flush();
        }
    }

    void info(const std::string& msg) {
        log({std::chrono::system_clock::now(), "INFO", msg});
    }
    void warn(const std::string& msg) {
        log({std::chrono::system_clock::now(), "WARN", msg});
    }
    void error(const std::string& msg) {
        log({std::chrono::system_clock::now(), "ERROR", msg});
    }
    void state(const std::string& msg) {
        log({std::chrono::system_clock::now(), "STATE", msg});
    }
    void params(const std::string& msg) {
        log({std::chrono::system_clock::now(), "PARAMS", msg});
    }
    void monitor(const std::string& msg) {
        log({std::chrono::system_clock::now(), "MONITOR", msg});
    }
};

// Module-level logger instance
static Logger g_logger;

void init_logger(const std::string& log_file, bool to_stdout) {
    g_logger.open_file(log_file);
    g_logger.set_stdout(to_stdout);
}

void log_info(const std::string& msg) { g_logger.info(msg); }
void log_warn(const std::string& msg) { g_logger.warn(msg); }
void log_error(const std::string& msg) { g_logger.error(msg); }
void log_state(const std::string& msg) { g_logger.state(msg); }
void log_params(const std::string& msg) { g_logger.params(msg); }
void log_monitor(const std::string& msg) { g_logger.monitor(msg); }

} // namespace eagle
