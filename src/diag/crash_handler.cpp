#include "diag/crash_handler.hpp"
#include "diag/logger.hpp"
#include "core/version.hpp"

#include <windows.h>
#include <cstdio>
#include <fstream>

namespace hm2coop::diag {

namespace {
std::string g_crash_path;
LPTOP_LEVEL_EXCEPTION_FILTER g_prev_filter = nullptr;

LONG WINAPI seh_filter(EXCEPTION_POINTERS* ep) {
    if (!g_crash_path.empty()) {
        std::ofstream f(g_crash_path, std::ios::out | std::ios::trunc);
        if (f) {
            f << "=== HM2 Co-op Crash Report ===\n";
            f << "Mod: " << MOD_NAME << " " << MOD_VERSION << " (proto " << NET_PROTO_VERSION << ")\n";
            if (ep && ep->ExceptionRecord) {
                char buf[128];
                std::snprintf(buf, sizeof(buf), "ExceptionCode: 0x%08lX at Address: 0x%p\n",
                              ep->ExceptionRecord->ExceptionCode, ep->ExceptionRecord->ExceptionAddress);
                f << buf;
            }
            f << "\n--- Recent Logs ---\n";
            for (const auto& l : Logger::instance().get_recent_logs()) {
                f << l << '\n';
            }
            f << "\n--- Recent Packets ---\n";
            for (const auto& p : Logger::instance().get_recent_packets()) {
                f << p << '\n';
            }
            f.flush();
        }
    }
    if (g_prev_filter) {
        return g_prev_filter(ep);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
} // namespace

void install_crash_handler(const std::string& crash_log_path) {
    g_crash_path = crash_log_path;
    g_prev_filter = SetUnhandledExceptionFilter(seh_filter);
}

void uninstall_crash_handler() {
    if (g_prev_filter) {
        SetUnhandledExceptionFilter(g_prev_filter);
        g_prev_filter = nullptr;
    }
}

} // namespace hm2coop::diag
