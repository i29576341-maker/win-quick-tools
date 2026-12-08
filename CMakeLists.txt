cmake_minimum_required(VERSION 3.16)
project(WinQuickTools VERSION 1.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
    add_executable(WinQuickTools WIN32
        src/main.cpp
        src/main_window.cpp
        src/core_logic.cpp
        src/system_info.cpp
        src/update_policy.cpp
        src/update_tasks.cpp
        src/windows_update.cpp
        src/rdpclip.cpp
        res/app.rc
    )

    target_compile_definitions(WinQuickTools PRIVATE
        UNICODE
        _UNICODE
        _WIN32_WINNT=0x0601
        WINVER=0x0601
    )

    target_include_directories(WinQuickTools PRIVATE src res)

    if(MSVC)
        target_compile_options(WinQuickTools PRIVATE /W4 /utf-8)
        set_target_properties(WinQuickTools PROPERTIES
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        )
        # Manifest is embedded via res/app.rc; avoid duplicate MSVC manifest
        target_link_options(WinQuickTools PRIVATE /MANIFEST:NO)
    elseif(MINGW)
        target_compile_options(WinQuickTools PRIVATE -Wall -Wextra -Werror)
        target_link_options(WinQuickTools PRIVATE -municode -static -static-libgcc -static-libstdc++)
    endif()

    target_link_libraries(WinQuickTools PRIVATE
        gdiplus
        gdi32
        user32
        advapi32
        shell32
        comctl32
        oleaut32
        uuid
        ole32
        kernel32
    )
endif()

enable_testing()
add_executable(core_logic_test
    tests/core_logic_test.cpp
    src/core_logic.cpp
)
target_include_directories(core_logic_test PRIVATE src)
add_test(NAME core_logic_test COMMAND core_logic_test)

if(WIN32)
    add_executable(update_policy_test tests/update_policy_test.cpp src/update_policy.cpp)
    target_include_directories(update_policy_test PRIVATE src)
    target_compile_definitions(update_policy_test PRIVATE _WIN32_WINNT=0x0601)
    target_link_libraries(update_policy_test PRIVATE advapi32)
    if(MSVC)
        target_compile_options(update_policy_test PRIVATE /utf-8)
    endif()
    add_test(NAME update_policy_test COMMAND update_policy_test)
endif()
