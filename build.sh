#!/usr/bin/env bash
# =============================================================================
# PCStation.exe - all-in-one build script
#
# Run this on Ubuntu 22.04 (fresh or not). It will:
#   1. Detect your CPU cores / RAM and configure the build accordingly
#   2. Install every build dependency it needs (apt + fetched source deps)
#   3. Cross-compile a native Windows .exe using MinGW-w64
#   4. Drop the finished exe in ./output/PCStation.exe
#
# You do not need to install anything yourself first. Just run:
#   chmod +x build.sh && ./build.sh
# =============================================================================

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

DEPS_DIR="$SCRIPT_DIR/deps"
FILES_DIR="$SCRIPT_DIR/files"
BUILD_DIR="$SCRIPT_DIR/build"
OUTPUT_DIR="$SCRIPT_DIR/output"

# ---- versions (pinned for reproducible builds) ----
SDL2_VERSION="release-2.30.9"
IMGUI_VERSION="v1.91.5"
WEBVIEW2_VERSION="1.0.2792.45"   # embedded browser SDK (YouTube inside the app)

# ---- colors ----
C_RESET="\033[0m"
C_GREEN="\033[1;32m"
C_RED="\033[1;31m"
C_YELLOW="\033[1;33m"
C_CYAN="\033[1;36m"
C_BOLD="\033[1m"

STEP_NUM=0
TOTAL_STEPS=7

step() {
    STEP_NUM=$((STEP_NUM + 1))
    echo -e "\n${C_CYAN}${C_BOLD}[STEP ${STEP_NUM}/${TOTAL_STEPS}] $*${C_RESET}"
}
ok()   { echo -e "${C_GREEN}[OK]${C_RESET} $*"; }
info() { echo -e "${C_GREEN}[build]${C_RESET} $*"; }
warn() { echo -e "${C_YELLOW}[WARN]${C_RESET} $*"; }
fail() {
    echo -e "${C_RED}${C_BOLD}[FAILED] $*${C_RESET}" >&2
}

# Any command failure calls this trap -> prints in full red -> exits.
on_error() {
    local exit_code=$?
    local line_no=$1
    echo -e "\n${C_RED}${C_BOLD}============================================${C_RESET}"
    echo -e "${C_RED}${C_BOLD}  BUILD FAILED (exit code $exit_code) at line $line_no${C_RESET}"
    echo -e "${C_RED}${C_BOLD}============================================${C_RESET}"
    echo -e "${C_RED}Scroll up to see the exact command/output that failed.${C_RESET}"
    echo -e "${C_RED}Fix the issue (or share this error) and re-run ./build.sh${C_RESET}"
    echo -e "${C_RED}It's safe to re-run - already-completed steps are skipped.${C_RESET}\n"
    exit "$exit_code"
}
trap 'on_error $LINENO' ERR
set -euo pipefail

# -----------------------------------------------------------------------------
# 1. System info -> parallel job count
# -----------------------------------------------------------------------------
step "Detecting system resources"
CORES="$(nproc)"
RAM_KB="$(grep MemTotal /proc/meminfo | awk '{print $2}')"
RAM_GB=$(( RAM_KB / 1024 / 1024 ))

JOBS="$CORES"
if [ "$RAM_GB" -gt 0 ]; then
    RAM_LIMITED_JOBS=$(( RAM_GB * 2 / 3 ))
    if [ "$RAM_LIMITED_JOBS" -lt 1 ]; then RAM_LIMITED_JOBS=1; fi
    if [ "$RAM_LIMITED_JOBS" -lt "$JOBS" ]; then JOBS="$RAM_LIMITED_JOBS"; fi
fi
info "Detected ${CORES} CPU cores, ${RAM_GB} GB RAM -> using -j${JOBS} for parallel build"
ok "System check complete"

# -----------------------------------------------------------------------------
# 2. Install system dependencies (idempotent - safe to re-run)
# -----------------------------------------------------------------------------
step "Installing system packages (apt)"
REQUIRED_PKGS=(
    build-essential
    cmake
    ninja-build
    git
    curl
    ca-certificates
    mingw-w64
    g++-mingw-w64-x86-64
    gcc-mingw-w64-x86-64
    binutils-mingw-w64-x86-64
    python3
)

MISSING_PKGS=()
for pkg in "${REQUIRED_PKGS[@]}"; do
    if ! dpkg -s "$pkg" >/dev/null 2>&1; then
        MISSING_PKGS+=("$pkg")
    fi
done

if [ "${#MISSING_PKGS[@]}" -gt 0 ]; then
    info "Installing missing packages: ${MISSING_PKGS[*]}"
    if [ "$(id -u)" -eq 0 ]; then
        apt-get update -y
        apt-get install -y "${MISSING_PKGS[@]}"
    else
        sudo apt-get update -y
        sudo apt-get install -y "${MISSING_PKGS[@]}"
    fi
else
    info "All required apt packages already installed."
fi

# Some Ubuntu setups default mingw's g++/gcc to a POSIX/win32 alternative that
# needs selecting explicitly. Try to select the posix (thread-supporting) variant.
select_mingw_alt() {
    local name="$1"
    if command -v update-alternatives >/dev/null 2>&1; then
        if update-alternatives --list "$name" >/dev/null 2>&1; then
            local posix_choice
            posix_choice="$(update-alternatives --list "$name" | grep -i posix || true)"
            if [ -n "$posix_choice" ]; then
                if [ "$(id -u)" -eq 0 ]; then
                    update-alternatives --set "$name" "$posix_choice" >/dev/null 2>&1 || true
                else
                    sudo update-alternatives --set "$name" "$posix_choice" >/dev/null 2>&1 || true
                fi
            fi
        fi
    fi
}
select_mingw_alt x86_64-w64-mingw32-g++
select_mingw_alt x86_64-w64-mingw32-gcc

MINGW_PREFIX="x86_64-w64-mingw32"
if ! command -v ${MINGW_PREFIX}-g++ >/dev/null 2>&1; then
    fail "MinGW cross-compiler (${MINGW_PREFIX}-g++) not found after install attempt."
    fail "Please check your internet connection / apt sources and re-run this script."
    exit 1
fi
ok "Packages ready. Using cross-compiler: $(${MINGW_PREFIX}-g++ --version | head -n1)"

# -----------------------------------------------------------------------------
# 3. Fetch source dependencies (only if not already present)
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
# 4. Prepare the MinGW header shim (case-insensitive header names)
# -----------------------------------------------------------------------------
step "Preparing MinGW header shim"

# Some Windows headers are included using mixed case (e.g. "Windows.h",
# "SetupAPI.h") which only resolve on case-insensitive filesystems (as on real
# Windows / MSVC). Linux is case-sensitive and MinGW ships these lowercase, so we
# build a small shim directory of correct-case-name -> real-header symlinks and
# put it first on the include path. This fixes the build without touching any
# vendor source files.
#
# This scan/symlink step is done in Python (files/build_header_shim.py) rather
# than bash: filesystem scanning with dynamic path lists is far less error-prone
# with pathlib than with nested bash loops and word-splitting.
HEADER_SHIM_DIR="$DEPS_DIR/mingw-header-shim"

if [ ! -d "$HEADER_SHIM_DIR" ] || [ -z "$(ls -A "$HEADER_SHIM_DIR" 2>/dev/null)" ]; then
    info "Building case-insensitive MinGW header shim (Python)..."
    if ! python3 "$FILES_DIR/build_header_shim.py" "$MINGW_PREFIX" "$HEADER_SHIM_DIR"; then
        fail "Header shim build failed (see output above)."
        exit 1
    fi
    ok "Header shim ready -> $HEADER_SHIM_DIR"
else
    info "Header shim already prepared (skipping) -> $HEADER_SHIM_DIR"
fi


# -----------------------------------------------------------------------------
# 5. Copy icon into files/ so the .rc resource script finds it
# -----------------------------------------------------------------------------
step "Preparing app icon"
if [ -f "$SCRIPT_DIR/icon/icon.ico" ]; then
    cp -f "$SCRIPT_DIR/icon/icon.ico" "$FILES_DIR/icon.ico"
    ok "Icon copied into build sources"
else
    warn "icon/icon.ico not found - building without a custom icon"
fi

# -----------------------------------------------------------------------------
# 6. Configure + build with CMake, using the MinGW toolchain, fully parallel
# -----------------------------------------------------------------------------
step "Compiling PCStation.exe"
mkdir -p "$BUILD_DIR" "$OUTPUT_DIR"
cd "$BUILD_DIR"

TOOLCHAIN_FILE="$BUILD_DIR/mingw-toolchain.cmake"
cat > "$TOOLCHAIN_FILE" <<EOF
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER ${MINGW_PREFIX}-gcc)
set(CMAKE_CXX_COMPILER ${MINGW_PREFIX}-g++)
set(CMAKE_RC_COMPILER ${MINGW_PREFIX}-windres)
set(CMAKE_FIND_ROOT_PATH /usr/${MINGW_PREFIX})
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
EOF

info "Configuring CMake build (Release, static linking)..."
MINGW_SYSTEM_INCLUDES_FLAGS=""
while read -r incdir; do
    [ -d "$incdir" ] || continue
    MINGW_SYSTEM_INCLUDES_FLAGS="$MINGW_SYSTEM_INCLUDES_FLAGS -I$incdir"
done <<< "$SHIM_SOURCE_DIRS"

cmake -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN_FILE" \
    -DCMAKE_BUILD_TYPE=Release \
    -DMINGW_SYSTEM_INCLUDES="$MINGW_SYSTEM_INCLUDES_FLAGS" \
    "$FILES_DIR"
ok "CMake configuration complete"

info "Building with ${JOBS} parallel jobs..."
if ninja -j"$JOBS" 2>&1 | tee /tmp/pcstation_ninja_build.log | while IFS= read -r line; do
    if [[ "$line" == *"error:"* ]]; then
        echo -e "${C_RED}${line}${C_RESET}"
    elif [[ "$line" == *"warning:"* ]]; then
        echo -e "${C_YELLOW}${line}${C_RESET}"
    else
        echo "$line"
    fi
done; then
    # tee's exit status reflects `while read`, not ninja - check ninja's real
    # exit status via PIPESTATUS instead.
    :
fi
NINJA_EXIT="${PIPESTATUS[0]}"
if [ "$NINJA_EXIT" -ne 0 ]; then
    fail "Compilation failed (see errors above, full log in /tmp/pcstation_ninja_build.log)"
    exit 1
fi
ok "Compilation finished"

# -----------------------------------------------------------------------------
# 7. Done
# -----------------------------------------------------------------------------
step "Verifying output"
# The embedded browser loads this DLL from next to the exe at runtime.
if [ -f "$DEPS_DIR/WebView2/runtimes/win-x64/native/WebView2Loader.dll" ]; then
    cp -f "$DEPS_DIR/WebView2/runtimes/win-x64/native/WebView2Loader.dll" "$OUTPUT_DIR/"
    info "WebView2Loader.dll copied next to the exe (needed for in-app YouTube)"
fi
EXE_PATH="$OUTPUT_DIR/PCStation.exe"
if [ -f "$EXE_PATH" ]; then
    ok "Executable found: $EXE_PATH"
    ls -lh "$EXE_PATH"
    echo -e "\n${C_GREEN}${C_BOLD}============================================${C_RESET}"
    echo -e "${C_GREEN}${C_BOLD}  BUILD SUCCESSFUL${C_RESET}"
    echo -e "${C_GREEN}${C_BOLD}============================================${C_RESET}"
    echo -e "${C_GREEN}Your exe is ready at: ${C_BOLD}${EXE_PATH}${C_RESET}"
    echo -e "${C_GREEN}Copy it to Windows and run it. See README.md for setup steps.${C_RESET}\n"
else
    fail "Build finished but exe was not found at expected path: $EXE_PATH"
    exit 1
fi
