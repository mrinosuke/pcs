#!/usr/bin/env bash
# =============================================================================
# PCStation.exe - Windows-native build script (run inside MSYS2 UCRT64)
#
# Use this INSTEAD of build.sh if you're building directly on your Windows PC
# rather than cross-compiling from Ubuntu. This avoids the whole mingw
# case-sensitive-header-shim problem entirely, because on Windows the
# filesystem is case-insensitive - "Windows.h" and "windows.h" are the same
# file, no tricks needed.
#
# SETUP (one time):
#   1. Install MSYS2 from https://www.msys2.org (just run the installer)
#   2. Open the "MSYS2 UCRT64" terminal (NOT the plain MSYS2 terminal - the
#      Start Menu shortcut is literally named "MSYS2 UCRT64")
#   3. Run:
#        pacman -Syu
#      (it will ask you to close and reopen the terminal after this - do
#      that, then run pacman -Syu again if it asks)
#   4. Run:
#        pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
#                            mingw-w64-ucrt-x86_64-ninja git
#
# THEN:
#   Copy this whole PCStation folder somewhere under your MSYS2 home, e.g.
#   C:\msys64\home\<you>\PCStation, open the UCRT64 terminal, cd into it, and:
#
#     chmod +x build-windows.sh && ./build-windows.sh
#
# Output: output/PCStation.exe - run it directly, no cross-compile step,
# no header shim, no need for the Ubuntu build.sh at all.
# =============================================================================

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

DEPS_DIR="$SCRIPT_DIR/deps"
FILES_DIR="$SCRIPT_DIR/files"
BUILD_DIR="$SCRIPT_DIR/build-windows"
OUTPUT_DIR="$SCRIPT_DIR/output"

SDL2_VERSION="release-2.30.9"
IMGUI_VERSION="v1.91.5"
WEBVIEW2_VERSION="1.0.2792.45"

C_RESET="\033[0m"; C_GREEN="\033[1;32m"; C_RED="\033[1;31m"
C_YELLOW="\033[1;33m"; C_CYAN="\033[1;36m"; C_BOLD="\033[1m"

STEP_NUM=0
TOTAL_STEPS=4
step() { STEP_NUM=$((STEP_NUM + 1)); echo -e "\n${C_CYAN}${C_BOLD}[STEP ${STEP_NUM}/${TOTAL_STEPS}] $*${C_RESET}"; }
ok()   { echo -e "${C_GREEN}[OK]${C_RESET} $*"; }
info() { echo -e "${C_GREEN}[build]${C_RESET} $*"; }
warn() { echo -e "${C_YELLOW}[WARN]${C_RESET} $*"; }
fail() { echo -e "${C_RED}${C_BOLD}[FAILED] $*${C_RESET}" >&2; }

on_error() {
    local exit_code=$? line_no=$1
    echo -e "\n${C_RED}${C_BOLD}============================================${C_RESET}"
    echo -e "${C_RED}${C_BOLD}  BUILD FAILED (exit code $exit_code) at line $line_no${C_RESET}"
    echo -e "${C_RED}${C_BOLD}============================================${C_RESET}"
    echo -e "${C_RED}Scroll up to see the exact command/output that failed.${C_RESET}"
    echo -e "${C_RED}It's safe to re-run - already-completed steps are skipped.${C_RESET}\n"
    exit "$exit_code"
}
trap 'on_error $LINENO' ERR
set -euo pipefail

# -----------------------------------------------------------------------------
# 1. Environment check
# -----------------------------------------------------------------------------
step "Checking you're in an MSYS2 UCRT64 terminal"
if [[ "${MSYSTEM:-}" != "UCRT64" ]]; then
    fail "This must be run from the 'MSYS2 UCRT64' terminal (current: ${MSYSTEM:-not set})."
    fail "Open Start Menu -> 'MSYS2 UCRT64' (not plain MSYS2 / MINGW32 / MINGW64), then re-run this script there."
    exit 1
fi
PKGS=()
# check the UCRT64 copies specifically (plain MSYS2 /usr/bin/g++ would build the wrong kind of exe)
[ -f "${MINGW_PREFIX:-/ucrt64}/bin/g++.exe" ]   || PKGS+=(mingw-w64-ucrt-x86_64-gcc)
[ -f "${MINGW_PREFIX:-/ucrt64}/bin/cmake.exe" ] || PKGS+=(mingw-w64-ucrt-x86_64-cmake)
[ -f "${MINGW_PREFIX:-/ucrt64}/bin/ninja.exe" ] || PKGS+=(mingw-w64-ucrt-x86_64-ninja)
command -v git >/dev/null 2>&1                  || PKGS+=(git)
if [ "${#PKGS[@]}" -gt 0 ]; then
    info "Missing tools, installing automatically: ${PKGS[*]}"
    if ! pacman -S --needed --noconfirm "${PKGS[@]}"; then
        fail "Could not install: ${PKGS[*]}"
        fail "Check your internet, run 'pacman -Syu' once, then run this script again."
        exit 1
    fi
fi
ok "MSYS2 UCRT64 environment with g++/cmake/ninja/git ready"

# -----------------------------------------------------------------------------
# 2. Fetch source dependencies (only if not already present)
# -----------------------------------------------------------------------------
step "Fetching source dependencies (SDL2, Dear ImGui)"
mkdir -p "$DEPS_DIR"

fetch_git() {
    local url="$1" ref="$2" dest="$3" verify_file="$4"
    if [ -d "$dest/.git" ] && [ -f "$dest/$verify_file" ]; then
        info "Dependency already present: $(basename "$dest") (skipping fetch)"
        return
    fi
    if [ -d "$dest" ] && [ ! -f "$dest/$verify_file" ]; then
        warn "$(basename "$dest") exists but looks incomplete (missing $verify_file) - re-cloning"
        rm -rf "$dest"
    fi
    info "Fetching $(basename "$dest") @ $ref ..."
    git clone --depth 1 --branch "$ref" "$url" "$dest"
    if [ ! -f "$dest/$verify_file" ]; then
        fail "$(basename "$dest") was cloned but $verify_file is still missing - something is wrong with this ref/repo layout."
        exit 1
    fi
    ok "$(basename "$dest") fetched"
}

fetch_git "https://github.com/libsdl-org/SDL.git" "$SDL2_VERSION" "$DEPS_DIR/SDL2" "include/SDL.h"
fetch_git "https://github.com/ocornut/imgui.git" "$IMGUI_VERSION" "$DEPS_DIR/imgui" "imgui.h"
# WebView2 SDK (NuGet package = zip): headers for the embedded browser +
# WebView2Loader.dll, which is loaded at runtime from next to the exe.
if [ -f "$DEPS_DIR/WebView2/build/native/include/WebView2.h" ]; then
    info "Dependency already present: WebView2 (skipping fetch)"
else
    info "Fetching WebView2 SDK @ $WEBVIEW2_VERSION ..."
    curl -sL -o "$DEPS_DIR/wv2.nupkg" "https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/$WEBVIEW2_VERSION"
    mkdir -p "$DEPS_DIR/WebView2"
    python3 -c "import zipfile,sys; z=zipfile.ZipFile(sys.argv[1]); [z.extract(n, sys.argv[2]) for n in z.namelist() if n.startswith('build/') or n.startswith('runtimes/win-x64/')]" "$DEPS_DIR/wv2.nupkg" "$DEPS_DIR/WebView2"
    rm -f "$DEPS_DIR/wv2.nupkg"
    [ -f "$DEPS_DIR/WebView2/build/native/include/WebView2.h" ] || { fail "WebView2 SDK fetch failed"; exit 1; }
    ok "WebView2 SDK fetched"
fi
ok "All source dependencies present"
# Brave adblock-rust source (only needed to REBUILD the prebuilt engine lib in
# files/adblock/ - the build itself links the prebuilt .a, so this is optional
# and never fails the build).
if [ ! -d "$DEPS_DIR/adblock-rust" ]; then
    info "Cloning brave/adblock-rust (optional, for engine rebuilds) ..."
    git clone --depth 1 "https://github.com/brave/adblock-rust.git" "$DEPS_DIR/adblock-rust" || warn "adblock-rust clone failed - engine rebuild unavailable, prebuilt lib still used"
fi

# Filter lists for the engine -> output/filters/ (runtime loads them from
# next to the exe). Tolerant: existing lists are kept, failures only warn.
mkdir -p "$OUTPUT_DIR/filters"
for lst in easylist easyprivacy; do
    if [ ! -s "$OUTPUT_DIR/filters/$lst.txt" ]; then
        curl -sfL -o "$OUTPUT_DIR/filters/$lst.txt" "https://easylist.to/easylist/$lst.txt" || warn "Could not download $lst.txt - ad blocking lists incomplete"
    fi
done

# -----------------------------------------------------------------------------
# 3. Configure + build with CMake (native, no toolchain file needed)
# -----------------------------------------------------------------------------
step "Compiling PCStation.exe"
if [ -f "$SCRIPT_DIR/icon/icon.ico" ]; then
    cp -f "$SCRIPT_DIR/icon/icon.ico" "$FILES_DIR/icon.ico"
fi
mkdir -p "$BUILD_DIR" "$OUTPUT_DIR"
rm -f "$OUTPUT_DIR/Xbox360Mapper.exe" "$OUTPUT_DIR/Input.exe" "$OUTPUT_DIR/PCStation.exe"
cd "$BUILD_DIR"

info "Configuring CMake build (Release, static linking)..."
cmake -G Ninja -DCMAKE_BUILD_TYPE=Release "$FILES_DIR"
ok "CMake configuration complete"

CORES="$(nproc 2>/dev/null || echo 4)"
info "Building with -j${CORES}..."
ninja -j"$CORES"
ok "Compilation finished"
if [ -f "$DEPS_DIR/WebView2/runtimes/win-x64/native/WebView2Loader.dll" ]; then
    cp -f "$DEPS_DIR/WebView2/runtimes/win-x64/native/WebView2Loader.dll" "$OUTPUT_DIR/"
    info "WebView2Loader.dll copied next to the exe (needed for in-app YouTube)"
fi

# -----------------------------------------------------------------------------
# 5. Done
# -----------------------------------------------------------------------------
step "Verifying output"
EXE_PATH="$OUTPUT_DIR/PCStation.exe"
if [ -f "$EXE_PATH" ]; then
    ok "Executable found: $EXE_PATH"
    ls -lh "$EXE_PATH"
    echo -e "\n${C_GREEN}${C_BOLD}============================================${C_RESET}"
    echo -e "${C_GREEN}${C_BOLD}  BUILD SUCCESSFUL${C_RESET}"
    echo -e "${C_GREEN}${C_BOLD}============================================${C_RESET}"
    echo -e "${C_GREEN}Run it directly: ${C_BOLD}${EXE_PATH}${C_RESET}"
    echo -e "${C_GREEN}(you can double-click it in Windows Explorer too - it's a real .exe)${C_RESET}\n"
else
    fail "Build finished but exe was not found at expected path: $EXE_PATH"
    exit 1
fi
