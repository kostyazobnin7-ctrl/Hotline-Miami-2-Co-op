// Four real loopback NetSession workers, no game/Steam processes. Keep process
// ownership and the job boundaries identical to the isolated two-peer harnesses.
#include <winsock2.h>
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace {
constexpr auto worker_name = L"hm2_four_process_worker.exe";
constexpr auto test_name = "four_process_net";
constexpr const char* roles[] = {"host", "guest1", "guest2", "guest3"};

void require(bool ok, const std::string& reason) {
    if (!ok) throw std::runtime_error(reason);
}

void wincheck(BOOL ok, const char* name) {
    if (!ok) {
        const auto error = GetLastError();
        throw std::runtime_error(std::string(name) + " failed, Win32=" + std::to_string(error));
    }
}

struct Handle {
    HANDLE value;
    explicit Handle(HANDLE h = nullptr) : value(h) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

struct Probe {
    SOCKET socket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ~Probe() { if (socket != INVALID_SOCKET) closesocket(socket); }
};

// NetSession records the requested port, not getsockname(), so it cannot advertise
// port zero. Preflight only on 127.0.0.1. A race after release must fail the run.
int choose_port() {
    WSADATA data{};
    require(WSAStartup(MAKEWORD(2, 2), &data) == 0, "WSAStartup failed");
    struct Cleanup { ~Cleanup() { WSACleanup(); } } cleanup;
    for (int attempt = 0; attempt < 16; ++attempt) {
        Probe host, guests[3];
        require(host.socket != INVALID_SOCKET, "host probe socket failed");
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int size = sizeof(addr);
        auto* endpoint = reinterpret_cast<sockaddr*>(&addr);
        require(bind(host.socket, endpoint, size) == 0 &&
                getsockname(host.socket, endpoint, &size) == 0, "loopback port query failed");
        const int port = ntohs(addr.sin_port);
        if (port < 1024 || port > 65527) continue; // client uses P+1 through P+8
        int bound = 0;
        for (int i = 1; i <= 8 && bound < 3; ++i) {
            require(guests[bound].socket != INVALID_SOCKET, "client probe socket failed");
            addr.sin_port = htons(static_cast<u_short>(port + i));
            if (bind(guests[bound].socket, endpoint, size) == 0) ++bound;
            else require(WSAGetLastError() == WSAEADDRINUSE, "loopback client probe failed");
        }
        if (bound == 3) return port;
    }
    throw std::runtime_error("no loopback host port with three available client ports");
}

struct Attributes {
    std::vector<unsigned char> storage;
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    Attributes() {
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 2, 0, &size);
        require(size != 0, "process attribute sizing failed");
        storage.resize(size);
        list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        wincheck(InitializeProcThreadAttributeList(list, 2, 0, &size), "InitializeProcThreadAttributeList");
    }
    ~Attributes() { DeleteProcThreadAttributeList(list); }
};

struct Peer {
    explicit Peer(int index) : slot(index), role(roles[index]) {}
    const int slot;
    int local_port = 0;
    const std::string role;
    Handle process;
    DWORD pid = 0;
    fs::path log;
    std::string tag;

    // The private job closes before these handles. Wait for owned processes only.
    ~Peer() {
        if (process.value && WaitForSingleObject(process.value, 2000) != WAIT_OBJECT_0)
            std::cerr << role << " PID " << pid << " cleanup not confirmed\n";
    }

    void start(HANDLE job, const fs::path& exe, const fs::path& run,
               const std::string& nonce, int port) {
        const auto cwd = run / role;
        require(fs::create_directory(cwd), "role directory already exists");
        log = cwd / "console.log";
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        Handle out(CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               &sa, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        wincheck(out.value != INVALID_HANDLE_VALUE, "open fresh worker log");
        Handle in(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        wincheck(in.value != INVALID_HANDLE_VALUE, "open worker stdin");

        // Assign before the first instruction, including if CTest kills the parent
        // during CreateProcess. Only this worker's stdin/log handles are inherited.
        Attributes attrs;
        HANDLE handles[] = {in.value, out.value};
        wincheck(UpdateProcThreadAttribute(attrs.list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                           handles, sizeof(handles), nullptr, nullptr), "worker handles");
        wincheck(UpdateProcThreadAttribute(attrs.list, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                           &job, sizeof(job), nullptr, nullptr), "worker job");
        STARTUPINFOEXW si{};
        si.StartupInfo.cb = sizeof(si);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = in.value;
        si.StartupInfo.hStdOutput = si.StartupInfo.hStdError = out.value;
        si.lpAttributeList = attrs.list;
        PROCESS_INFORMATION pi{};
        std::wstring cmd = L"\"" + exe.native() + L"\" --role " + std::wstring(role.begin(), role.end()) +
            L" --port " + std::to_wstring(port) + L" --run-id " + std::wstring(nonce.begin(), nonce.end());
        wincheck(CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                                CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, cwd.c_str(),
                                &si.StartupInfo, &pi), "CreateProcessW");
        process.value = pi.hProcess;
        Handle thread(pi.hThread);
        pid = pi.dwProcessId;
        BOOL in_job = FALSE;
        wincheck(IsProcessInJob(process.value, job, &in_job), "IsProcessInJob");
        require(in_job && pid != 0 && pid != GetCurrentProcessId() && pid == GetProcessId(process.value),
                role + " process identity or isolation mismatch");
        tag = " " + role + " " + nonce + " " + std::to_string(pid) + " " + std::to_string(port);
        std::cout << "started " << role << " pid=" << pid << std::endl;
    }

    bool running() const {
        return WaitForSingleObject(process.value, 0) == WAIT_TIMEOUT;
    }

    // Only whole lines count. The first call may race the worker flushing READY.
    std::vector<std::string> records(bool finished) const {
        require(fs::file_size(log) <= 1024 * 1024, role + " log exceeds safety bound");
        std::ifstream input(log);
        require(input.is_open(), role + " missing console log");
        std::vector<std::string> lines;
        std::string line;
        while (std::getline(input, line)) {
            if (input.eof()) {
                require(!finished, role + " truncated output");
                break;
            }
            if (finished) std::cout << "[" << role << "] " << line << '\n';
            if (line.rfind("HM2_", 0) == 0 || line.rfind("TX", 0) == 0 ||
                line.rfind("RX", 0) == 0 || line.rfind("FAIL", 0) == 0)
                lines.push_back(line);
        }
        require(input.eof() && !input.bad(), role + " log read failed");
        return lines;
    }

    // Do not launch the next guest until this slot is assigned. The port is
    // observed, not inferred from slot order (the normal fallback range applies).
    void await_ready(int port, ULONGLONG deadline) {
        const auto startup = GetTickCount64() + 5000;
        while (GetTickCount64() < startup && GetTickCount64() < deadline) {
            const auto lines = records(false);
            if (!lines.empty()) {
                for (int p = slot ? port + 1 : port; p <= (slot ? port + 8 : port); ++p) {
                    const auto full = tag + " " + std::to_string(p) + " " + std::to_string(slot);
                    if (lines.front() != "HM2_READY" + full) continue;
                    tag = full;
                    local_port = p;
                    return;
                }
                throw std::runtime_error(role + " READY nonce, PID, port or slot mismatch");
            }
            require(running(), role + " exited before READY; see " + log.u8string());
            Sleep(10);
        }
        throw std::runtime_error(role + " READY timed out");
    }

    void check_exit() const {
        DWORD code{};
        wincheck(GetExitCodeProcess(process.value, &code), "GetExitCodeProcess");
        require(code == 0, role + " exit=" + std::to_string(code) + "; see " + log.u8string());
    }
};

bool participating(int round, int slot) {
    return round <= 2 || slot != 2; // guest2 leaves between rounds 2 and 3
}

void verify(const Peer (&peers)[4], const std::string& nonce, int port) {
    // One deterministic state per origin per round. Build the expected TX and
    // every corresponding RX from the same payload. Arrival order is irrelevant;
    // a duplicate, echo, wrong sender or skipped receiver cannot replace a row.
    std::vector<std::string> expected[4];
    for (int i = 1; i < 4; ++i)
        expected[0].push_back("HM2_SLOT " + peers[i].role + " " + nonce + " " +
            std::to_string(port) + " " + std::to_string(peers[i].local_port) + " " + std::to_string(i));
    for (int round = 1; round <= 4; ++round) {
        for (const auto& origin : peers) {
            if (!participating(round, origin.slot)) continue;
            const auto tick = std::to_string(round * 100 + origin.slot + 1);
            const auto payload = std::string(round > 2 ? "3 " : " ") + origin.role +
                " tick=" + tick + " x=" + tick + ".25 y=-" + tick + ".50";
            for (const auto& peer : peers) {
                if (participating(round, peer.slot))
                    expected[peer.slot].push_back((peer.slot == origin.slot ? "TX" : "RX") + payload);
            }
        }
    }
    for (const auto& peer : peers) {
        const auto lines = peer.records(true);
        require(lines.size() >= 2 && lines.front() == "HM2_READY" + peer.tag &&
                lines.back() == "HM2_PASS" + peer.tag, peer.role + " missing or invalid receipt");
        std::vector<std::string> seen(lines.begin() + 1, lines.end() - 1);
        auto& want = expected[peer.slot];
        std::sort(seen.begin(), seen.end());
        std::sort(want.begin(), want.end());
        require(seen == want, peer.role + " roster or per-origin state mismatch; see " + peer.log.u8string());
    }
}

DWORD remaining(ULONGLONG deadline) {
    const auto now = GetTickCount64();
    require(now < deadline, "supervisor deadline reached");
    return static_cast<DWORD>(deadline - now);
}

int run(int argc, wchar_t** argv) {
    const auto deadline = GetTickCount64() + 45000;
    wchar_t module[MAX_PATH]{};
    const DWORD n = GetModuleFileNameW(nullptr, module, MAX_PATH);
    require(n && n < MAX_PATH, "cannot resolve harness location");
    const auto dir = fs::path(module).parent_path();
    const auto exe = dir / worker_name;
    require(argc == 2 && fs::path(argv[1]).is_absolute() && fs::is_regular_file(exe) &&
            !fs::is_symlink(exe) && fs::equivalent(exe, argv[1]), "expected the built sibling worker");
    const std::string nonce = std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64());
    const auto root = dir / ("run-" + nonce);
    require(fs::create_directory(root), "refusing to reuse a diagnostic directory");
    std::cout << "diagnostics=" << root.u8string() << std::endl;
    const int port = choose_port();
    std::cout << "host=127.0.0.1:" << port << std::endl;

    Peer peers[] = {Peer(0), Peer(1), Peer(2), Peer(3)};
    Handle job(CreateJobObjectW(nullptr, nullptr)); // close before ~Peer on every path
    wincheck(job.value != nullptr, "CreateJobObjectW");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    limits.BasicLimitInformation.ActiveProcessLimit = 4;
    wincheck(SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)),
             "SetInformationJobObject");
    HANDLE handles[4]{};
    Peer* active[4]{};
    for (auto& peer : peers) {
        peer.start(job.value, exe, root, nonce, port);
        handles[peer.slot] = peer.process.value;
        active[peer.slot] = &peer;
        // Check overlap immediately after spawning (even a fast worker may finish
        // before the parent reads its final log). Only live child handles count.
        for (int i = 0; i <= peer.slot; ++i) require(peers[i].running(), "worker lifetimes did not overlap");
        peer.await_ready(port, deadline);
        for (int i = 0; i < peer.slot; ++i)
            require(peer.pid != peers[i].pid && peer.local_port != peers[i].local_port,
                    "worker PID or local port reused");
    }
    std::cout << "overlap:";
    for (const auto& peer : peers)
        std::cout << " " << peer.role << " pid=" << peer.pid << " 127.0.0.1:" << peer.local_port;
    std::cout << std::endl;

    for (DWORD count = 4; count; --count) {
        const DWORD i = WaitForMultipleObjects(count, handles, FALSE, remaining(deadline)) - WAIT_OBJECT_0;
        require(i < count, "worker wait failed or timed out");
        active[i]->check_exit();
        active[i] = active[count - 1];
        handles[i] = handles[count - 1];
    }
    verify(peers, nonce, port);
    std::cout << "four_process_net PASS: 4 peers 8 TX/24 RX, 3 survivors 6 TX/12 RX; all exits=0; standalone UDP only\n";
    return 0;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << test_name << " FAIL: " << e.what() << '\n';
        return 1;
    }
}
