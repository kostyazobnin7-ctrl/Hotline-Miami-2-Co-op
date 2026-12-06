#pragma once
#include <cstddef>
#include <deque>
#include <fstream>
#include <mutex>
#include <string>
#include <vector>

namespace hm2coop::diag {

enum class LogLevel {
    Debug,
    Info,
    Warn,
    Error
};

class Logger {
public:
    static Logger& instance();

    bool init(const std::string& file_path, size_t ring_capacity = 64);
    void shutdown();

    void log(LogLevel level, const char* module, const std::string& msg);
    void record_packet(const std::string& summary);

    std::vector<std::string> get_recent_logs() const;
    std::vector<std::string> get_recent_packets() const;
    std::string log_path() const;

private:
    Logger() = default;
    ~Logger();

    mutable std::mutex mutex_;
    std::ofstream file_;
    std::string path_;
    size_t ring_cap_ = 64;
    std::deque<std::string> ring_logs_;
    std::deque<std::string> ring_pkts_;
    bool initialized_ = false;
};

} // namespace hm2coop::diag

#define HM2_LOG_DBG(mod, msg)  ::hm2coop::diag::Logger::instance().log(::hm2coop::diag::LogLevel::Debug, mod, msg)
#define HM2_LOG_INFO(mod, msg) ::hm2coop::diag::Logger::instance().log(::hm2coop::diag::LogLevel::Info,  mod, msg)
#define HM2_LOG_WARN(mod, msg) ::hm2coop::diag::Logger::instance().log(::hm2coop::diag::LogLevel::Warn,  mod, msg)
#define HM2_LOG_ERR(mod, msg)  ::hm2coop::diag::Logger::instance().log(::hm2coop::diag::LogLevel::Error, mod, msg)
