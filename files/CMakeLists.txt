cmake_minimum_required(VERSION 3.16)
project(PCStation CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Static everything: no external DLL dependencies (SDL2, C++ runtime
# all baked into the exe). Keeps the app to a single small file and avoids
# "missing DLL" issues, at a small (few MB) size cost.
# ---------------------------------------------------------------------------
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static -static-libgcc -static-libstdc++")
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    # LLVM-MinGW: -static bakes libc++/libunwind/compiler-rt into the exe;
    # without it the exe demands libc++.dll + libunwind.dll at startup.
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static")
endif()

# Release by default, optimized for speed + small size
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")

# ---------------------------------------------------------------------------
# Dependencies fetched by build.sh into ./deps before CMake runs:
#   deps/SDL2          (source, added as subdirectory)
#   deps/imgui          (source, compiled directly into this target)
# ---------------------------------------------------------------------------
set(DEPS_DIR "${CMAKE_SOURCE_DIR}/../deps")

# Some MinGW/toolchain setups don't reliably auto-add their own system header
# search paths for external builds; MINGW_SYSTEM_INCLUDES is passed in by
# build.sh (space-separated -I flags) as a belt-and-braces fix. Applied
# directory-wide (before add_subdirectory) so SDL2's own build picks it up too.
if(DEFINED MINGW_SYSTEM_INCLUDES AND NOT "${MINGW_SYSTEM_INCLUDES}" STREQUAL "")
    separate_arguments(MINGW_SYSTEM_INCLUDES_LIST UNIX_COMMAND "${MINGW_SYSTEM_INCLUDES}")
    add_compile_options(${MINGW_SYSTEM_INCLUDES_LIST})
endif()

add_subdirectory(${DEPS_DIR}/SDL2 SDL2_build)

add_library(imgui STATIC
    ${DEPS_DIR}/imgui/imgui.cpp
    ${DEPS_DIR}/imgui/imgui_draw.cpp
    ${DEPS_DIR}/imgui/imgui_tables.cpp
    ${DEPS_DIR}/imgui/imgui_widgets.cpp
    ${DEPS_DIR}/imgui/imgui_demo.cpp
    ${DEPS_DIR}/imgui/backends/imgui_impl_win32.cpp
    ${DEPS_DIR}/imgui/backends/imgui_impl_dx11.cpp
)
target_include_directories(imgui PUBLIC
    ${DEPS_DIR}/imgui
    ${DEPS_DIR}/imgui/backends
)

add_executable(PCStation WIN32
    main.cpp
    Config.cpp
    Browser.cpp
    ChromeBrowser.cpp
    AdBlock.cpp
    HubData.cpp
    Downloader.cpp
    Audio.cpp
    Input.cpp
    # --- UI (one file per piece, see ui/UIInternal.h for the map) ---
    ui/Common.cpp
    ui/Theme.cpp
    ui/Icons.cpp
    ui/IconCache.cpp
    ui/Osk.cpp
    ui/Glyphs.cpp
    ui/Background.cpp
    ui/Effects.cpp
    ui/Splash.cpp
    ui/Library.cpp
    ui/TopBar.cpp
    ui/Ribbon.cpp
    ui/Hero.cpp
    ui/LaunchOverlay.cpp
    ui/AddModal.cpp
    ui/Settings.cpp
    ui/Navigation.cpp
    ui/BrowserUI.cpp
    ui/Downloads.cpp
    ui/UI.cpp
    app.rc
)

# keep <windows.h> from defining min()/max() macros (we use std::min / std::max)
target_compile_definitions(PCStation PRIVATE NOMINMAX SDL_MAIN_HANDLED)

target_include_directories(PCStation PRIVATE
    ${DEPS_DIR}/mingw-header-shim
    ${DEPS_DIR}/SDL2/include
    ${DEPS_DIR}/WebView2/build/native/include
    ${DEPS_DIR}/curl/include
)

target_compile_definitions(PCStation PRIVATE CURL_STATICLIB)

target_link_libraries(PCStation PRIVATE
    -Wl,--start-group
    ${DEPS_DIR}/curl/lib/libcurl.a
    secur32
    crypt32
    imgui
    SDL2-static
    setupapi
    hid
    d3d11
    dxgi
    d3dcompiler
    wininet
    dwmapi
    winmm
    imm32
    version
    ole32
    oleaut32
    gdi32
    shell32
    kernel32
    user32
    uuid
    advapi32
    dinput8
    comdlg32
    -Wl,--end-group
)

# Brave adblock-rust engine: prebuilt FFI static library (Rust, x86_64
# windows-gnu). Built from files/adblock-ffi/ - see adblock/README.md in the
# source package. If the .a is absent the app still builds and runs, with
# ad blocking simply inactive (AdBlock.cpp compiles to no-op stubs).
set(PCSTATION_ADBLOCK_LIB "${CMAKE_CURRENT_SOURCE_DIR}/adblock/libpcstation_adblock.a")
if(EXISTS "${PCSTATION_ADBLOCK_LIB}")
    target_compile_definitions(PCStation PRIVATE PCS_ADBLOCK=1)
    target_link_libraries(PCStation PRIVATE
        "${PCSTATION_ADBLOCK_LIB}"
        ws2_32 userenv bcrypt ntdll advapi32 setupapi cfgmgr32 dbghelp synchronization
    )
    message(STATUS "Brave adblock engine: linked (${PCSTATION_ADBLOCK_LIB})")
else()
    message(STATUS "Brave adblock engine: NOT FOUND - building without ad blocking")
endif()

set_target_properties(PCStation PROPERTIES
    OUTPUT_NAME "PCStation"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/../output"
)

# ---------------------------------------------------------------------------
# Optional Authenticode signing: with -DPCS_SIGN_PFX=<cert.pfx> and
# osslsigncode available, the freshly built exe is signed (publisher
# "MR. INOSUKE") before packaging. The private certificate lives outside
# the source tree; without it the build simply stays unsigned.
# ---------------------------------------------------------------------------
set(PCS_SIGN_PFX "" CACHE FILEPATH "Optional code-signing certificate (.pfx)")
if(PCS_SIGN_PFX AND EXISTS "${PCS_SIGN_PFX}")
    find_program(PCS_OSSLSIGNCODE NAMES osslsigncode)
    if(PCS_OSSLSIGNCODE)
        add_custom_command(TARGET PCStation POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                -DTOOL=${PCS_OSSLSIGNCODE}
                -DPFX=${PCS_SIGN_PFX}
                -DEXE_FILE=$<TARGET_FILE:PCStation>
                -P ${CMAKE_SOURCE_DIR}/../cmake/sign_release.cmake
            COMMENT "Signing PCStation.exe (MR. INOSUKE)"
            VERBATIM)
    endif()
endif()

# ---------------------------------------------------------------------------
# Release packaging: every build refreshes output/win_release.zip with
# everything needed to run (see cmake/package_release.cmake).
# ---------------------------------------------------------------------------
add_custom_command(TARGET PCStation POST_BUILD
    COMMAND ${CMAKE_COMMAND}
        -DEXE_FILE=$<TARGET_FILE:PCStation>
        -DOUT_DIR=$<TARGET_FILE_DIR:PCStation>
        -DSRC_DIR=${CMAKE_SOURCE_DIR}/..
        -P ${CMAKE_SOURCE_DIR}/../cmake/package_release.cmake
    COMMENT "Packaging output/win_release.zip"
    VERBATIM)
