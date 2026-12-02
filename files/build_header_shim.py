#!/usr/bin/env python3
"""
Xbox360Mapper build helper: MinGW case-insensitive header shim.

ViGEmClient's source includes Windows headers using mixed case
(e.g. "Windows.h", "SetupAPI.h") which only resolve on case-insensitive
filesystems (real Windows / MSVC). Linux is case-sensitive and MinGW ships
these headers lowercase, so we build a small directory of
correct-case-name -> real-header symlinks and pass it first on the
include path via -I.

This replaces an earlier bash implementation. Bash's word-splitting/quoting
around nested loops and dynamic path lists was fragile and silently produced
incomplete shims on some systems; Python with pathlib is far more
predictable for this kind of filesystem-scanning task, so we moved it here.

Usage:
    python3 build_header_shim.py <mingw_prefix> <shim_output_dir>

Exits 0 and prints the shim dir on success (even if it found nothing to do,
as long as windows.h itself is locatable). Exits 1 with a clear message if
windows.h cannot be found anywhere on the system - that indicates a broken
or incomplete mingw-w64 install.
"""
import subprocess
import sys
import os
from pathlib import Path

# Header names ViGEmClient's own source is known to include, mapped to their
# actual (lowercase, as shipped by mingw-w64) on-disk filename. Confirmed
# from https://github.com/nefarius/ViGEmClient/blob/master/src/ViGEmClient.cpp
KNOWN_ALIASES = {
    "Windows.h": "windows.h",
    "SetupAPI.h": "setupapi.h",
    "Dbghelp.h": "dbghelp.h",
    "Xinput.h": "xinput.h",
    "Winioctl.h": "winioctl.h",
    "EventToken.h": "eventtoken.h",   # WebView2.h includes it with a capital T
}


def run(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)


def find_all_headers(search_roots):
    """Walk every root dir and return {lowercase_name: Path} for every
    .h/.hpp file found, first match wins."""
    found = {}
    for root in search_roots:
        root = Path(root)
        if not root.is_dir():
            continue
        for path in root.rglob("*"):
            if path.is_file() and path.suffix.lower() in (".h", ".hpp"):
                key = path.name.lower()
                if key not in found:
                    found[key] = path
    return found


def main():
    if len(sys.argv) != 3:
        print("usage: build_header_shim.py <mingw_prefix> <shim_output_dir>", file=sys.stderr)
        sys.exit(2)

    mingw_prefix = sys.argv[1]
    shim_dir = Path(sys.argv[2])
    shim_dir.mkdir(parents=True, exist_ok=True)

    compiler = f"{mingw_prefix}-g++"

    # 1. Find the real cross-compiler frontend binary (cc1plus) and its
    #    reported search paths - this reflects the compiler's ACTUAL default
    #    include behavior, including any built-in paths that don't show up
    #    via `-Wp,-v` on every system.
    search_roots = set()

    prog = run([compiler, "-print-prog-name=cc1plus"])
    cc1plus = prog.stdout.strip()
    if cc1plus and Path(cc1plus).is_file():
        search_roots.add(str(Path(cc1plus).parent))

    verbose = subprocess.run(
        ["bash", "-c", f"echo | {compiler} -E -Wp,-v -x c++ -"],
        capture_output=True, text=True
    )
    in_list = False
    for line in (verbose.stdout + verbose.stderr).splitlines():
        if "search starts here" in line:
            in_list = True
            continue
        if "End of search list" in line:
            in_list = False
            continue
        if in_list and line.startswith(" "):
            search_roots.add(line.strip())

    # 2. Known, standard MinGW-w64 install locations - always included as a
    #    safety net regardless of what the compiler self-reports, since this
    #    is where the actual Win32 API headers (windows.h and friends) live
    #    and the compiler's own search-path dump doesn't always list it.
    for guess in [
        f"/usr/{mingw_prefix}/include",
        f"/usr/{mingw_prefix}",
        "/usr/lib/gcc",
    ]:
        if Path(guess).is_dir():
            search_roots.add(guess)

    print(f"[shim] Scanning {len(search_roots)} root director{'y' if len(search_roots)==1 else 'ies'} for headers...")
    for r in sorted(search_roots):
        print(f"    - {r}")

    all_headers = find_all_headers(search_roots)
    print(f"[shim] Found {len(all_headers)} unique header files (by lowercase name)")

    if "windows.h" not in all_headers:
        # Last resort: brute-force search all of /usr. Slower, but exhaustive.
        print("[shim] windows.h not found in expected locations, doing a full /usr scan (slower)...")
        all_headers.update(find_all_headers(["/usr"]))

    if "windows.h" not in all_headers:
        print("[shim] ERROR: windows.h could not be found anywhere under /usr.", file=sys.stderr)
        print("[shim] Your mingw-w64 installation is likely broken or incomplete. Try:", file=sys.stderr)
        print("[shim]   sudo apt-get install --reinstall mingw-w64 g++-mingw-w64-x86-64 mingw-w64-x86-64-dev", file=sys.stderr)
        sys.exit(1)

    # 3. Symlink every known mixed-case alias to its real (lowercase) file.
    created = 0
    for alias_name, real_name in KNOWN_ALIASES.items():
        if real_name not in all_headers:
            continue
        target = shim_dir / alias_name
        if target.exists() or target.is_symlink():
            continue
        target.symlink_to(all_headers[real_name])
        created += 1
        print(f"[shim] {alias_name} -> {all_headers[real_name]}")

    # 4. General pass: for every header whose name is fully lowercase,
    #    also provide a Title-case variant (first letter capitalized), since
    #    that's the most common alternate spelling used in the wild.
    for lower_name, path in all_headers.items():
        if not lower_name[0].isalpha():
            continue
        title_name = lower_name[0].upper() + lower_name[1:]
        if title_name == lower_name:
            continue
        target = shim_dir / title_name
        if target.exists() or target.is_symlink():
            continue
        target.symlink_to(path)
        created += 1

    print(f"[shim] Done: {created} symlinks created in {shim_dir}")

    windows_h_shim = shim_dir / "Windows.h"
    if windows_h_shim.exists():
        resolved = windows_h_shim.resolve()
        print(f"[shim] Verified Windows.h -> {resolved}")
    else:
        print("[shim] ERROR: Windows.h still missing from shim after build.", file=sys.stderr)
        sys.exit(1)

    sys.exit(0)


if __name__ == "__main__":
    main()
