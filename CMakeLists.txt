cmake_minimum_required(VERSION 3.20)
project(HotlineMiami2Coop LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    # Static CRT (/MT) so the mod DLL has zero VCRedist dependencies
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/W3 /utf-8 /MP)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

# MinHook (x86)
add_library(minhook STATIC
    third_party/minhook/src/buffer.c
    third_party/minhook/src/hook.c
    third_party/minhook/src/trampoline.c
    third_party/minhook/src/hde/hde32.c
)
target_include_directories(minhook PUBLIC third_party/minhook/include)

# Dear ImGui (Win32 + DirectX 9)
add_library(imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_win32.cpp
    third_party/imgui/backends/imgui_impl_dx9.cpp
)
target_include_directories(imgui PUBLIC third_party/imgui third_party/imgui/backends)
target_link_libraries(imgui PUBLIC d3d9)

# Diagnostics library
add_library(hm2_diag STATIC
    src/diag/logger.cpp
    src/diag/crash_handler.cpp
)
target_include_directories(hm2_diag PUBLIC include)

# Networking library (Winsock2 UDP)
add_library(hm2_net STATIC
    src/net/udp_socket.cpp
    src/net/net_session.cpp
)
target_include_directories(hm2_net PUBLIC include)
target_link_libraries(hm2_net PUBLIC hm2_diag ws2_32)

# Proxy DLL (winmm.dll) - Milestone 2+
add_library(hm2_coop_winmm SHARED
    src/loader/winmm_proxy.cpp
    src/loader/winmm_proxy.def
    src/loader/compat.cpp
    src/core/mod_main.cpp
    src/core/qa_script.cpp
    src/game/hm2_state.cpp
    src/game/wad_sprites.cpp
    src/persist/save_sync.cpp
    src/persist/vanilla_save_isolation.cpp
    src/synchronization/interpolator.cpp
    src/ui/overlay.cpp
)
set_target_properties(hm2_coop_winmm PROPERTIES OUTPUT_NAME "winmm")
target_include_directories(hm2_coop_winmm PRIVATE include)
target_link_libraries(hm2_coop_winmm PRIVATE hm2_net hm2_diag minhook imgui d3d9 shell32)

# Milestone 1 networking test application
add_executable(hm2_net_test
    tests/net_test_app.cpp
)
target_include_directories(hm2_net_test PRIVATE include)
target_link_libraries(hm2_net_test PRIVATE hm2_net hm2_diag)

add_executable(hm2_room_step_contract_test tests/room_step_contract_test.cpp)
target_include_directories(hm2_room_step_contract_test PRIVATE include)
target_link_libraries(hm2_room_step_contract_test PRIVATE hm2_diag minhook)

add_executable(hm2_input_gate_test tests/input_gate_test.cpp)
target_include_directories(hm2_input_gate_test PRIVATE include)
add_executable(hm2_room_hud_test tests/room_hud_test.cpp)
target_include_directories(hm2_room_hud_test PRIVATE include)
add_executable(hm2_lobby_mask_test tests/lobby_mask_test.cpp)
target_include_directories(hm2_lobby_mask_test PRIVATE include)
target_link_libraries(hm2_lobby_mask_test PRIVATE hm2_net hm2_diag)
add_executable(hm2_level_select_test tests/level_select_test.cpp)
target_link_libraries(hm2_level_select_test PRIVATE hm2_net)
add_executable(hm2_chapter_evidence_test tests/chapter_evidence_test.cpp)
target_include_directories(hm2_chapter_evidence_test PRIVATE include)
add_executable(hm2_chapter_telemetry_contract_test tests/chapter_telemetry_contract_test.cpp)
target_include_directories(hm2_chapter_telemetry_contract_test PRIVATE include)
add_executable(hm2_instance_save_test tests/instance_save_test.cpp src/persist/save_sync.cpp)
target_include_directories(hm2_instance_save_test PRIVATE include)
target_link_libraries(hm2_instance_save_test PRIVATE hm2_diag shell32)
enable_testing()
add_test(NAME instance_save COMMAND hm2_instance_save_test)
add_test(NAME lobby_mask COMMAND hm2_lobby_mask_test)
add_test(NAME level_select COMMAND hm2_level_select_test)
add_test(NAME chapter_evidence COMMAND hm2_chapter_evidence_test)
add_test(NAME chapter_telemetry_contract COMMAND hm2_chapter_telemetry_contract_test)
add_test(NAME room_step_contract COMMAND hm2_room_step_contract_test)
add_test(NAME input_gate COMMAND hm2_input_gate_test)
add_test(NAME room_hud COMMAND hm2_room_hud_test)
add_test(NAME network COMMAND hm2_net_test)

# Standalone Win32 loopback exercise. No game, proxy DLL or Steam dependency.
add_executable(hm2_two_process_worker tests/two_process_net_peer.cpp)
target_link_libraries(hm2_two_process_worker PRIVATE hm2_net)
add_executable(hm2_two_process_net_harness tests/two_process_net_harness.cpp)
target_compile_definitions(hm2_two_process_net_harness PRIVATE _WIN32_WINNT=0x0A00)
target_link_libraries(hm2_two_process_net_harness PRIVATE ws2_32)
add_dependencies(hm2_two_process_net_harness hm2_two_process_worker)
set_target_properties(hm2_two_process_worker hm2_two_process_net_harness PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/two_process")
add_test(NAME two_process_net COMMAND hm2_two_process_net_harness "$<TARGET_FILE:hm2_two_process_worker>")
set_tests_properties(two_process_net PROPERTIES TIMEOUT 60)

# Compile a separate, fixed loopback fixture. The forced include must apply to
# every TU of this worker (one NetSession definition) and never to hm2_net.
add_executable(hm2_two_process_loss_worker tests/two_process_net_peer.cpp
    tests/two_process_loss_socket.hpp src/net/net_session.cpp src/net/udp_socket.cpp)
target_include_directories(hm2_two_process_loss_worker PRIVATE include tests)
target_link_libraries(hm2_two_process_loss_worker PRIVATE hm2_diag ws2_32)
target_compile_definitions(hm2_two_process_loss_worker PRIVATE HM2_LOOPBACK_LOSS_FIXTURE)
if(MSVC)
    target_compile_options(hm2_two_process_loss_worker PRIVATE /FItwo_process_loss_socket.hpp)
else()
    target_compile_options(hm2_two_process_loss_worker PRIVATE -include two_process_loss_socket.hpp)
endif()
add_executable(hm2_two_process_loss_harness tests/two_process_net_harness.cpp)
target_compile_definitions(hm2_two_process_loss_harness PRIVATE _WIN32_WINNT=0x0A00 HM2_LOOPBACK_LOSS_FIXTURE)
target_link_libraries(hm2_two_process_loss_harness PRIVATE ws2_32)
add_dependencies(hm2_two_process_loss_harness hm2_two_process_loss_worker)
set_target_properties(hm2_two_process_loss_worker hm2_two_process_loss_harness PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/two_process_loss")
add_test(NAME two_process_net_loss COMMAND hm2_two_process_loss_harness "$<TARGET_FILE:hm2_two_process_loss_worker>")
set_tests_properties(two_process_net_loss PROPERTIES TIMEOUT 60)

# Separate four-peer run. Only the ordinary production network library is linked.
add_executable(hm2_four_process_worker tests/four_process_net_peer.cpp)
target_link_libraries(hm2_four_process_worker PRIVATE hm2_net)
add_executable(hm2_four_process_net_harness tests/four_process_net_harness.cpp)
target_compile_definitions(hm2_four_process_net_harness PRIVATE _WIN32_WINNT=0x0A00)
target_link_libraries(hm2_four_process_net_harness PRIVATE ws2_32)
add_dependencies(hm2_four_process_net_harness hm2_four_process_worker)
set_target_properties(hm2_four_process_worker hm2_four_process_net_harness PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/four_process")
add_test(NAME four_process_net COMMAND hm2_four_process_net_harness "$<TARGET_FILE:hm2_four_process_worker>")
set_tests_properties(four_process_net PROPERTIES TIMEOUT 60)

# Opt-in localhost policy and real loopback join/rejoin without the game or proxy.
add_executable(hm2_localhost_mode_test tests/localhost_mode_test.cpp)
target_link_libraries(hm2_localhost_mode_test PRIVATE hm2_net)
set_target_properties(hm2_localhost_mode_test PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/localhost_mode")
add_test(NAME localhost_mode COMMAND hm2_localhost_mode_test)
set_tests_properties(localhost_mode PROPERTIES TIMEOUT 20)

add_executable(hm2_tutorial_test tests/tutorial_test.cpp)
target_include_directories(hm2_tutorial_test PRIVATE include)
add_test(NAME tutorial_combat COMMAND hm2_tutorial_test)

add_executable(hm2_enemy_sync_test tests/enemy_sync_test.cpp)
target_link_libraries(hm2_enemy_sync_test PRIVATE hm2_net)
add_test(NAME enemy_sync COMMAND hm2_enemy_sync_test)

add_executable(hm2_knockdown_tracker_test tests/knockdown_tracker_test.cpp)
target_include_directories(hm2_knockdown_tracker_test PRIVATE include)
add_test(NAME knockdown_tracker COMMAND hm2_knockdown_tracker_test)

add_executable(hm2_hunt_warp_test tests/hunt_warp_test.cpp)
target_include_directories(hm2_hunt_warp_test PRIVATE include)
add_test(NAME hunt_warp COMMAND hm2_hunt_warp_test)

add_executable(hm2_vanilla_save_test tests/vanilla_save_test.cpp
    src/persist/vanilla_save_isolation.cpp src/persist/save_sync.cpp)
target_include_directories(hm2_vanilla_save_test PRIVATE include)
target_link_libraries(hm2_vanilla_save_test PRIVATE hm2_diag minhook shell32)
add_test(NAME vanilla_save_isolation COMMAND hm2_vanilla_save_test)
set_tests_properties(vanilla_save_isolation PROPERTIES TIMEOUT 60)
