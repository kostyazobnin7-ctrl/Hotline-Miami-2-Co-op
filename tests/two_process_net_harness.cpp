// Standalone supervisor for two real loopback NetSession workers, not game processes.
#include <winsock2.h>
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace {
#ifdef HM2_LOOPBACK_LOSS_FIXTURE
constexpr auto worker_name = L"hm2_two_process_loss_worker.exe";
constexpr auto test_name = "two_process_net_loss";
constexpr size_t marker_count = 5;
#else
constexpr auto worker_name = L"hm2_two_process_worker.exe";
constexpr auto test_name = "two_process_net";
constexpr size_t marker_count = 3;
#endif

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
        Probe host, client;
        require(host.socket != INVALID_SOCKET && client.socket != INVALID_SOCKET, "UDP socket failed");
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int size = sizeof(addr);
        auto* endpoint = reinterpret_cast<sockaddr*>(&addr);
        require(bind(host.socket, endpoint, size) == 0 &&
                getsockname(host.socket, endpoint, &size) == 0, "loopback port query failed");
        const int port = ntohs(addr.sin_port);
        if (port < 1024 || port > 65527) continue; // client uses P+1 through P+8
        addr.sin_port = htons(static_cast<u_short>(port + 1));
        if (bind(client.socket, endpoint, size) == 0) return port;
        const int error = WSAGetLastError();
        require(error == WSAEADDRINUSE, "loopback probe failed, WSA=" + std::to_string(error));
    }
    throw std::runtime_error("no free loopback port pair");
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
    explicit Peer(const char* name) : role(name) {}
    const std::string role;
    Handle process;
    DWORD pid = 0;
    fs::path log;
    std::string tag;
    std::vector<std::string> sent, received;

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
    std::vector<std::string> markers(bool finished) {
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
            if (finished) {
                std::cout << "[" << role << "] " << line << '\n';
                if (line.rfind("TX " + role + " tick=", 0) == 0) sent.push_back(line.substr(4 + role.size()));
                if (line.rfind("RX " + role + " tick=", 0) == 0) received.push_back(line.substr(4 + role.size()));
            }
            if (line.rfind("HM2_READY", 0) == 0 || line.rfind("HM2_LINK", 0) == 0 ||
                line.rfind("HM2_RELINK", 0) == 0 || line.rfind("HM2_FAULT_OK", 0) == 0 ||
                line.rfind("HM2_PASS", 0) == 0 || line.rfind("HM2_FAIL", 0) == 0)
                lines.push_back(line);
        }
        require(input.eof() && !input.bad(), role + " log read failed");
        return lines;
    }

    void check_exit() const {
        DWORD code{};
        wincheck(GetExitCodeProcess(process.value, &code), "GetExitCodeProcess");
        require(code == 0, role + " exit=" + std::to_string(code) + "; see " + log.u8string());
    }

    bool matches(const Peer& other) const {
        return sent.size() >= 2 && sent.front() != sent.back() && sent == other.received;
    }

    int verify(int port) {
        const auto lines = markers(true);
        require(lines.size() == marker_count && lines.front() == "HM2_READY" + tag && lines.back() == "HM2_PASS" + tag,
                role + " missing, extra or mismatched process markers");
        for (int i = 1; i <= 8; ++i) {
            const auto link = tag + " " + std::to_string(port + i);
            if (lines[1] != "HM2_LINK" + link) continue;
#ifdef HM2_LOOPBACK_LOSS_FIXTURE
            require(lines[2] == "HM2_RELINK" + link && lines[3] == "HM2_FAULT_OK" + tag,
                    role + " missing same-port relink or fault evidence");
#endif
            return port + i;
        }
        throw std::runtime_error(role + " mismatched loopback endpoint");
    }
};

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

    Peer host("host"), client("client");
    Handle job(CreateJobObjectW(nullptr, nullptr)); // close before ~Peer on every path
    wincheck(job.value != nullptr, "CreateJobObjectW");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
    limits.BasicLimitInformation.ActiveProcessLimit = 2;
    wincheck(SetInformationJobObject(job.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)),
             "SetInformationJobObject");
    host.start(job.value, exe, root, nonce, port);
    const auto startup = GetTickCount64() + 5000;
    for (;;) {
        require(host.running(), "host exited before client; check host/console.log");
        const auto lines = host.markers(false);
        if (!lines.empty()) {
            require(lines.size() == 1 && lines.front() == "HM2_READY" + host.tag, "host not ready");
            break;
        }
        require(GetTickCount64() < startup, "host startup timed out");
        Sleep(20);
    }
    client.start(job.value, exe, root, nonce, port);
    require(host.pid != client.pid && client.running() && host.running(), "worker lifetimes did not overlap");
    std::cout << "overlap: host=" << host.pid << " client=" << client.pid << std::endl;

    HANDLE processes[] = {host.process.value, client.process.value};
    const DWORD first = WaitForMultipleObjects(2, processes, FALSE, remaining(deadline));
    require(first == WAIT_OBJECT_0 || first == WAIT_OBJECT_0 + 1, "worker wait failed or timed out");
    Peer* peers[] = {&host, &client};
    const auto index = first - WAIT_OBJECT_0;
    peers[index]->check_exit();
    require(WaitForSingleObject(processes[1 - index], remaining(deadline)) == WAIT_OBJECT_0,
            "second worker wait failed or timed out");
    peers[1 - index]->check_exit();
    const int client_port = host.verify(port);
    require(client.verify(port) == client_port, "worker endpoints disagree");
    require(host.matches(client) && client.matches(host), "missing or mismatched bidirectional state");
    std::cout << test_name << " PASS: host=127.0.0.1:" << port << " client=127.0.0.1:" << client_port
              << " both exits=0; standalone UDP only\n";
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
