# Signs the freshly built exe with the developer certificate (Authenticode).
# Invoked by the PCStation target's POST_BUILD step (before packaging) with:
#   -DTOOL=<osslsigncode> -DPFX=<cert.pfx> -DEXE_FILE=<built exe>
# Tries an RFC 3161 timestamp first (keeps the signature valid after the
# certificate expires) and falls back to a plain signature. Signing is
# best-effort: any failure leaves the unsigned exe in place with a warning.
if(NOT DEFINED TOOL OR NOT DEFINED PFX OR NOT DEFINED EXE_FILE)
    message(WARNING "sign_release: missing -D vars, skipping signing")
    return()
endif()

set(SIGNED "${EXE_FILE}.signed")
execute_process(
    COMMAND "${TOOL}" sign -pkcs12 "${PFX}" -pass ""
            -n "PC Station" -ts http://timestamp.digicert.com
            -in "${EXE_FILE}" -out "${SIGNED}"
    RESULT_VARIABLE RC OUTPUT_QUIET ERROR_QUIET)
if(NOT RC EQUAL 0)
    execute_process(
        COMMAND "${TOOL}" sign -pkcs12 "${PFX}" -pass ""
                -n "PC Station"
                -in "${EXE_FILE}" -out "${SIGNED}"
        RESULT_VARIABLE RC OUTPUT_QUIET ERROR_QUIET)
endif()
if(RC EQUAL 0 AND EXISTS "${SIGNED}")
    file(RENAME "${SIGNED}" "${EXE_FILE}")
    message(STATUS "sign_release: signed ${EXE_FILE} (CN=MR. INOSUKE)")
else()
    file(REMOVE "${SIGNED}")
    message(WARNING "sign_release: signing failed (rc=${RC}); exe left unsigned")
endif()
