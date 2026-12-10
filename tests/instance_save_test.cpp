#include "persist/save_sync.hpp"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <vector>
namespace fs = std::filesystem;
using namespace hm2coop::persist;
int main() {
    constexpr wchar_t base[] = L"hm2-instance-save-test-";
    const auto temp = fs::temp_directory_path();
    const auto root = temp / (std::wstring(base) + std::to_wstring(GetCurrentProcessId()) +
                               L"-" + std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(root)) return 1;
    struct Cleanup {
        fs::path path;
        ~Cleanup() {
            auto remove_exact = [](const fs::path& item) {
                for (auto part = item; !part.empty();) {
                    const auto attributes = GetFileAttributesW(part.c_str());
                    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return;
                    const auto parent = part.parent_path();
                    if (parent == part) break;
                    part = parent;
                }
                std::error_code ec;
                fs::remove(item, ec); // never recursive, never visits unlisted files
            };
            const auto diagnostics = path / L"HM2-Coop-Diagnostics";
            const auto run = diagnostics / L"dual-fixture";
            for (const auto* name : {L"Host", L"Client"}) {
                const auto role = run / name;
                for (const auto* leaf : {L"ModSaves/coop_profile/coop_progress.dat",
                                        L"ModSaves/coop_backups/coop_progress.dat", L"Game/HotlineMiami2.exe",
                                        L"Game/savedata.vfs", L"ModSaves/coop_profile", L"ModSaves/coop_backups",
                                        L"ModSaves", L"Game"}) remove_exact(role / leaf);
                remove_exact(role);
            }
            remove_exact(run / L"receipt.json");
            remove_exact(path / L"unrelated.bin");
            remove_exact(run);
            remove_exact(diagnostics);
            remove_exact(path);
        }
    } cleanup{root};
    const auto run = root / L"HM2-Coop-Diagnostics" / L"dual-fixture";
    const auto host = run / L"Host";
    const auto client = run / L"Client";
    const auto host_exe = host / L"Game" / L"HotlineMiami2.exe";
    const auto client_exe = client / L"Game" / L"HotlineMiami2.exe";
    fs::create_directories(host_exe.parent_path());
    fs::create_directories(client_exe.parent_path());
    std::ofstream(host_exe) << "synthetic";
    std::ofstream(client_exe) << "synthetic";
    std::ofstream(run / L"receipt.json") << "{}";
    const auto vanilla = host_exe.parent_path() / L"savedata.vfs";
    std::ofstream(vanilla) << "vanilla sentinel";

    std::vector<uint8_t> data;
    const std::vector<uint8_t> host_data{1,2,3}, client_data{4,5,6};
    if (!configure_instance_saves(host_exe.c_str()) || !write_coop_save(host_data) || !backup_local_saves()) return 2;
    if (!configure_instance_saves(client_exe.c_str()) || load_coop_save(data) ||
        !write_coop_save(client_data) || !backup_local_saves()) return 3;
    if (!load_coop_save(data) || data != client_data) return 4;
    if (!configure_instance_saves(host_exe.c_str()) || !load_coop_save(data) || data != host_data) return 5;
    for (const auto& role : {host, client}) {
        const auto backup = role / L"ModSaves" / L"coop_backups" / L"coop_progress.dat";
        std::ifstream file(backup, std::ios::binary);
        data.assign(std::istreambuf_iterator<char>(file), {});
        if (data != (role == host ? host_data : client_data)) return 6;
        if (fs::exists(backup.parent_path() / L"savedata.vfs")) return 7;
    }
    std::ifstream sentinel(vanilla);
    std::string text;
    std::getline(sentinel, text);
    if (text != "vanilla sentinel") return 8;
    const auto unrelated = root / L"unrelated.bin";
    std::ofstream(unrelated, std::ios::binary).put('Z');
    const auto client_profile = client / L"ModSaves" / L"coop_profile" / L"coop_progress.dat";
    if (!fs::remove(client_profile)) return 10; // only the synthetic file in this fixture
    fs::create_hard_link(unrelated, client_profile);
    if (!configure_instance_saves(client_exe.c_str()) || write_coop_save(client_data) ||
        load_coop_save(data) || backup_local_saves()) return 11;
    if (std::ifstream(unrelated, std::ios::binary).get() != 'Z') return 12;
    if (configure_instance_saves(vanilla.c_str()) || !get_save_directory().empty() ||
        write_coop_save(host_data) || load_coop_save(data) || backup_local_saves()) return 9;
    return 0;
}
