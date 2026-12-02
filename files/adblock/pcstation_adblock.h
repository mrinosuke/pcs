#pragma once
// C ABI of the thin FFI shim over Brave's adblock-rust engine.
// Implementation: files/adblock-ffi/src/lib.rs (Rust), prebuilt static library
// files/adblock/libpcstation_adblock.a (x86_64-pc-windows-gnu).
#ifdef __cplusplus
extern "C" {
#endif

typedef struct PcsEngine PcsEngine;

// Create an engine from all filter lists concatenated into one string
// (Adblock Plus syntax: EasyList, EasyPrivacy, uBlock filters, ...).
PcsEngine* pcs_adblock_create(const char* lists_text);

// 1 = block this request, 0 = allow. request_type uses ABP names:
// "document", "script", "image", "stylesheet", "media", "font",
// "xmlhttprequest", "subdocument", "websocket", "ping", "other".
int pcs_adblock_check(const PcsEngine* engine, const char* url,
                      const char* source_url, const char* request_type,
                      const char* method);

// Newline-joined CSS selectors to hide on this page (engine cosmetic rules).
// Free the result with pcs_adblock_free_string.
char* pcs_adblock_cosmetic_hide(const PcsEngine* engine, const char* url);

// Scriptlet JS the engine wants injected on this page (##+js rules).
char* pcs_adblock_cosmetic_script(const PcsEngine* engine, const char* url);

void pcs_adblock_free_string(char* s);
void pcs_adblock_destroy(PcsEngine* engine);
const char* pcs_adblock_version(void);

#ifdef __cplusplus
}
#endif
