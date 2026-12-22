cmake_minimum_required(VERSION 3.21)
project(BindLinkExplorer VERSION 1.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: nothing to redistribute.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_definitions(UNICODE _UNICODE NOMINMAX _WIN32_WINNT=0x0A00)
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/W4> $<$<COMPILE_LANGUAGE:CXX>:/utf-8> $<$<COMPILE_LANGUAGE:CXX>:/permissive->)

add_library(blcore STATIC src/core.cpp)
target_include_directories(blcore PUBLIC src)
target_link_libraries(blcore PUBLIC shlwapi advapi32)

add_executable(BindLinkExplorer WIN32 src/main.cpp src/task.cpp src/app.rc src/app.manifest)
target_link_libraries(BindLinkExplorer PRIVATE blcore comctl32 ole32 oleaut32 taskschd shell32)

add_library(BindLinkShell SHARED src/shellext.cpp src/shellext.def src/shellext.rc)
target_link_libraries(BindLinkShell PRIVATE blcore ole32 shell32 uuid)

add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE blcore ole32 shell32)

enable_testing()
add_test(NAME core COMMAND test_core)
add_test(NAME menu COMMAND test_core --menu $<TARGET_FILE:BindLinkShell>)
