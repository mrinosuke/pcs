# Assembles output/win_release.zip: everything needed to run PC Station at
# the zip root (exe, WebView2Loader.dll, filters/, the editable
# pcs.json + unofficial.json, docs) and the full source tree under source/.
# Invoked by the PCStation target's POST_BUILD step with:
#   -DEXE_FILE=<built exe> -DOUT_DIR=<output dir> -DSRC_DIR=<repo src dir>
if(NOT DEFINED EXE_FILE OR NOT DEFINED OUT_DIR OR NOT DEFINED SRC_DIR)
    message(WARNING "package_release: missing -D vars, skipping win_release.zip")
    return()
endif()

set(STAGE "${OUT_DIR}/win_release_stage")
file(REMOVE_RECURSE "${STAGE}")
file(MAKE_DIRECTORY "${STAGE}" "${STAGE}/filters" "${STAGE}/source")

# --- runtime files (zip root) ---
file(COPY "${EXE_FILE}" DESTINATION "${STAGE}")
foreach(f
    "deps/WebView2/build/native/x64/WebView2Loader.dll"
    "pcs.json"
    "unofficial.json"
    "MR_INOSUKE.cer"
    "curl-LICENSE.txt"
    "install-cert.bat"
    "README.md"
    "CHANGELOG.md")
    if(EXISTS "${SRC_DIR}/${f}")
        file(COPY "${SRC_DIR}/${f}" DESTINATION "${STAGE}")
    else()
        message(WARNING "package_release: missing ${f} (zip will lack it)")
    endif()
endforeach()
file(GLOB FILTERS "${SRC_DIR}/filters/*.txt")
if(FILTERS)
    file(COPY ${FILTERS} DESTINATION "${STAGE}/filters")
endif()

# --- source tree (for rebuilding; deps are fetched by build.sh) ---
foreach(d "files" "icon" "cmake")
    if(EXISTS "${SRC_DIR}/${d}")
        file(COPY "${SRC_DIR}/${d}" DESTINATION "${STAGE}/source")
    endif()
endforeach()
foreach(f "build.sh" "build-windows.sh" "get_sounds.bat" "get_sounds.ps1" "pcs.json" "unofficial.json" "README.md" "CHANGELOG.md")
    if(EXISTS "${SRC_DIR}/${f}")
        file(COPY "${SRC_DIR}/${f}" DESTINATION "${STAGE}/source")
    endif()
endforeach()
if(EXISTS "${SRC_DIR}/filters")
    file(COPY "${SRC_DIR}/filters" DESTINATION "${STAGE}/source")
endif()

# Never ship Rust build artifacts (hundreds of MB of intermediate files);
# the prebuilt engine library lives in files/adblock/ and stays.
file(REMOVE_RECURSE "${STAGE}/source/files/adblock-ffi/target")

# --- zip it ---
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar cf "${OUT_DIR}/win_release.zip" --format=zip .
    WORKING_DIRECTORY "${STAGE}"
    RESULT_VARIABLE ZIP_RC)
file(REMOVE_RECURSE "${STAGE}")
if(ZIP_RC EQUAL 0)
    message(STATUS "package_release: wrote ${OUT_DIR}/win_release.zip")
else()
    message(WARNING "package_release: zip failed (rc=${ZIP_RC})")
endif()
