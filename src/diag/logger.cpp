#include "diag/logger.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace hm2coop::diag {

namespace {
const char* level_str(LogLevel lvl) {
    switch (lvl) {
        case LogLevel::Debug: return "DBG";
        case LogLevel::Info:  return "INF";
        case LogLevel::Warn:  return "WRN";
        case LogLevel::Error: return "ERR";
    }
    return "UNK";
}

std::string now_timestamp() {
    using namespace std::chrono;
    auto now = system_clock::now();
    auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
    std::time_t t = system_clock::to_time_t(now);
    std::tm tm_buf{};
#ifdef _WIN32
    localtime_s(&tm_buf, &t);
#else
    localtime_r(&t, &tm_buf);
#endif
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d.%03d",
                  tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec, static_cast<int>(ms.count()));
    return buf;
}
} // namespace

Logger& Logger::instance() {
    static Logger inst;
    return inst;
}

Logger::~Logger() {
    shutdown();
}

bool Logger::init(const std::string& file_path, size_t ring_capacity) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_) {
        file_.close();
    }
    path_ = file_path;
    ring_cap_ = ring_capacity > 0 ? ring_capacity : 64;
    file_.open(file_path, std::ios::out | std::ios::trunc);
    initialized_ = file_.is_open();
    if (initialized_) {
        file_ << "=== HM2 Co-op Log Started (" << now_timestamp() << ") ===\n";
        file_.flush();
    }
    return initialized_;
}

void Logger::shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_) {
        file_ << "=== HM2 Co-op Log Closed (" << now_timestamp() << ") ===\n";
        file_.flush();
        file_.close();
        initialized_ = false;
    }
}

void Logger::log(LogLevel level, const char* module, const std::string& msg) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string line = "[" + now_timestamp() + "][" + level_str(level) + "][" + (module ? module : "?") + "] " + msg;
    if (ring_logs_.size() >= ring_cap_) {
        ring_logs_.pop_front();
    }
    ring_logs_.push_back(line);
    if (initialized_) {
        file_ << line << '\n';
        file_.flush();
    }
}

void Logger::record_packet(const std::string& summary) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::string line = "[" + now_timestamp() + "] " + summary;
    if (ring_pkts_.size() >= ring_cap_) {
        ring_pkts_.pop_front();
    }
    ring_pkts_.push_back(line);
}

std::vector<std::string> Logger::get_recent_logs() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return {ring_logs_.begin(), ring_logs_.end()};
}

std::vector<std::string> Logger::get_recent_packets() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return {ring_pkts_.begin(), ring_pkts_.end()};
}

std::string Logger::log_path() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return path_;
}

} // namespace hm2coop::diag
