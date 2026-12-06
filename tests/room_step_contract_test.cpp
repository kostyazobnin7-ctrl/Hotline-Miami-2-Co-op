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
    g_orig_room_step = original;
    g_post_step_cb = post;
    for (unsigned value : {0u, 1u, 0xA5u}) {
        expected = static_cast<uint8_t>(value);
        if (hook_RoomManager_Step(manager, nullptr) != expected) return 1;
    }
    if (calls != 3 || posts != 3) return 2;
    std::puts("RoomManager::Step return contract: PASS (original called once, callbacks preserved)");
}
