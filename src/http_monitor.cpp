#include "eagle/http_monitor.h"

#include <curl/curl.h>

#include <iostream>
#include <sstream>

namespace eagle {

// ── HTTP response collector ──────────────────────────────────────────────────

static size_t write_callback(void *contents, size_t size, size_t nmemb, std::string *userp) {
    size_t total_size = size * nmemb;
    userp->append(static_cast<char*>(contents), total_size);
    return total_size;
}

HttpMonitor::HttpMonitor() = default;

void HttpMonitor::init(const std::string& url) {
    server_url_ = url;
    if (server_url_.back() != '/') {
        server_url_ += '/';
    }
    log_monitor("HTTP monitor initialized for " + server_url_);
}

std::optional<ServerMetrics> HttpMonitor::read_metrics() {
    CURL *curl = curl_easy_init();
    if (!curl) {
        last_error_ = "curl_easy_init failed";
        return std::nullopt;
    }

    std::string read_buffer;
    std::string url = server_url_ + "metrics";

    CURLcode res = curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    if (res != CURLE_OK) {
        last_error_ = std::string("curl_easy_setopt URL failed: ") + curl_easy_strerror(res);
        curl_easy_cleanup(curl);
        return std::nullopt;
    }

    res = curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    if (res != CURLE_OK) {
        last_error_ = std::string("curl_easy_setopt WRITEFUNCTION failed: ") + curl_easy_strerror(res);
        curl_easy_cleanup(curl);
        return std::nullopt;
    }

    res = curl_easy_setopt(curl, CURLOPT_WRITEDATA, &read_buffer);
    if (res != CURLE_OK) {
        last_error_ = std::string("curl_easy_setopt WRITEDATA failed: ") + curl_easy_strerror(res);
        curl_easy_cleanup(curl);
        return std::nullopt;
    }

    res = curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 3000L);
    if (res != CURLE_OK) {
        last_error_ = std::string("curl_easy_setopt TIMEOUT failed: ") + curl_easy_strerror(res);
        curl_easy_cleanup(curl);
        return std::nullopt;
    }

    res = curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    if (res != CURLE_OK) {
        last_error_ = std::string("curl_easy_setopt FOLLOWLOCATION failed: ") + curl_easy_strerror(res);
        curl_easy_cleanup(curl);
        return std::nullopt;
    }

    res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        last_error_ = std::string("curl_easy_perform failed: ") + curl_easy_strerror(res);
        curl_easy_cleanup(curl);
        return std::nullopt;
    }

    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_easy_cleanup(curl);

    if (http_code != 200) {
        last_error_ = "HTTP error: " + std::to_string(http_code);
        return std::nullopt;
    }

    // Parse JSON metrics (llama-server /metrics endpoint)
    // Format: key value pairs, one per line
    ServerMetrics metrics;
    metrics.timestamp = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    metrics.healthy = true;

    std::istringstream stream(read_buffer);
    std::string line;
    while (std::getline(stream, line)) {
        // Skip comments and empty lines
        if (line.empty() || line[0] == '#') continue;

        size_t space_pos = line.find(' ');
        if (space_pos == std::string::npos) continue;

        std::string key = line.substr(0, space_pos);
        std::string val_str = line.substr(space_pos + 1);

        // Remove trailing whitespace
        while (!val_str.empty() && (val_str.back() == ' ' || val_str.back() == '\n' || val_str.back() == '\r'))
            val_str.pop_back();

        try {
            if (key == "tok_s") {
                metrics.tok_s = std::stod(val_str);
            } else if (key == "prompt_tokens") {
                metrics.prompt_tokens = std::stoi(val_str);
            } else if (key == "completion_tokens") {
                metrics.completion_tokens = std::stoi(val_str);
            } else if (key == "total_tokens") {
                metrics.total_tokens = std::stoi(val_str);
            } else if (key == "queue_length") {
                metrics.queue_length = std::stoi(val_str);
            } else if (key == "time_per_token_ms") {
                metrics.time_per_token_ms = std::stod(val_str);
            } else if (key == "time_to_first_token_ms") {
                metrics.time_to_first_token_ms = std::stod(val_str);
            }
        } catch (const std::exception& e) {
            // Skip malformed lines
        }
    }

    log_monitor("Server metrics read: tok/s=" + std::to_string(metrics.tok_s) +
                " q=" + std::to_string(metrics.queue_length));

    return metrics;
}

bool HttpMonitor::health_check() {
    CURL *curl = curl_easy_init();
    if (!curl) {
        last_error_ = "curl_easy_init failed";
        return false;
    }

    std::string read_buffer;

    CURLcode res = curl_easy_setopt(curl, CURLOPT_URL, (server_url_ + "health").c_str());
    if (res != CURLE_OK) {
        last_error_ = std::string("curl_easy_setopt URL failed: ") + curl_easy_strerror(res);
        curl_easy_cleanup(curl);
        return false;
    }

    res = curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    if (res != CURLE_OK) {
        last_error_ = std::string("curl_easy_setopt WRITEFUNCTION failed: ") + curl_easy_strerror(res);
        curl_easy_cleanup(curl);
        return false;
    }

    res = curl_easy_setopt(curl, CURLOPT_WRITEDATA, &read_buffer);
    if (res != CURLE_OK) {
        last_error_ = std::string("curl_easy_setopt WRITEDATA failed: ") + curl_easy_strerror(res);
        curl_easy_cleanup(curl);
        return false;
    }

    res = curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 2000L);
    if (res != CURLE_OK) {
        last_error_ = std::string("curl_easy_setopt TIMEOUT failed: ") + curl_easy_strerror(res);
        curl_easy_cleanup(curl);
        return false;
    }

    res = curl_easy_perform(curl);
    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_easy_cleanup(curl);

    bool healthy = (res == CURLE_OK && http_code == 200);
    if (!healthy) {
        last_error_ = "Health check failed: HTTP " + std::to_string(http_code);
    }

    log_monitor("Health check: " + std::string(healthy ? "OK" : "FAIL"));
    return healthy;
}

} // namespace eagle
