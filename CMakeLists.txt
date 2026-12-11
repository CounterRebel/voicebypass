cmake_minimum_required(VERSION 3.20)
project(voicebypass CXX C)
set(CMAKE_CXX_STANDARD 17)
add_library(voicebypass SHARED
    src/core.cpp src/hooks.cpp src/d3d_overlay.cpp
    third_party/MinHook/src/hook.c
    third_party/MinHook/src/buffer.c
    third_party/MinHook/src/trampoline.c
    third_party/MinHook/src/hde/hde64.c
    version.def)
target_include_directories(voicebypass PRIVATE third_party/MinHook/include third_party/MinHook/src)
target_compile_definitions(voicebypass PRIVATE _WIN32_WINNT=0x0601 _CRT_SECURE_NO_WARNINGS)
target_link_libraries(voicebypass PRIVATE d3d11 dxgi)
set_target_properties(voicebypass PROPERTIES OUTPUT_NAME version PREFIX "")

enable_testing()
add_executable(local_team_state_test src/local_team_state_test.cpp)
add_test(NAME local_team_state_test COMMAND local_team_state_test)
