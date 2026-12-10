#include "../src/game/hm2_state.cpp"
#include <cstdio>
#include <type_traits>
using namespace hm2coop::game;
static uint8_t expected;
static int calls, posts;
static uint8_t __fastcall original(void*, void*) { ++calls; return expected; }
static void post(int32_t, bool) { ++posts; SetLastError(123); }
int main() {
    static_assert(std::is_same_v<RoomManagerStepFn, uint8_t(__fastcall*)(void*, void*)>);
    alignas(8) unsigned char manager[0x300]{};
    *reinterpret_cast<int32_t*>(manager + 0x2EC) = -1;
    if (describe_campaign_state() != "campaign globals unavailable") return 3;
    g_orig_room_step = original;
    g_post_step_cb = post;
    for (unsigned value : {0u, 1u, 0xA5u}) {
        expected = static_cast<uint8_t>(value);
        if (hook_RoomManager_Step(manager, nullptr) != expected) return 1;
    }
    if (calls != 3 || posts != 3) return 2;
    alignas(8) unsigned char globals[0x5100]{};
    uintptr_t global_pointer = reinterpret_cast<uintptr_t>(globals);
    g_exe_base = reinterpret_cast<uintptr_t>(&global_pointer) - 0x15B99D8;
    *reinterpret_cast<int32_t*>(globals + 0x668) = 1;
    const auto description = describe_campaign_state();
    if (description.find("G+0660{tag=1,bits=0000000000000000}") == std::string::npos) return 4;
    if (*reinterpret_cast<int32_t*>(globals + 0x668) != 1) return 5;
    SYSTEM_INFO sys{};
    GetSystemInfo(&sys);
    const size_t page = sys.dwPageSize;
    auto* memory = static_cast<unsigned char*>(VirtualAlloc(
        nullptr, 2 * page, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (!memory) return 6;
    DWORD original_protection = 0;
    const bool protection_set = VirtualProtect(memory + page, page, PAGE_READONLY, &original_protection) != FALSE;
    const bool protections_respected = protection_set &&
        is_writable(memory, sizeof(int32_t)) &&
        is_readable(memory + page, sizeof(int32_t)) &&
        !is_writable(memory + page, sizeof(int32_t)) &&
        !is_writable(memory + page - 1, sizeof(int32_t));
    VirtualFree(memory, 0, MEM_RELEASE);
    if (!protections_respected) return 7;
    g_exe_base = 0;
    std::puts("RoomManager::Step return contract: PASS (original called once, callbacks preserved)");
}
