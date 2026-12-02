//! Minimal C FFI over Brave's `adblock` crate (adblock-rust) for PC Station.
//!
//! The engine itself - filter parsing, network matching, cosmetic filtering,
//! scriptlet injection rules - is 100% Brave's open-source code. This file
//! only marshals strings across the C ABI:
//!
//!   pcs_adblock_create(lists_text)  -> handle (all filter lists, one string)
//!   pcs_adblock_check(h, url, source_url, request_type, method) -> 1/0
//!   pcs_adblock_cosmetic_hide(h, url)   -> newline-joined CSS selectors
//!   pcs_adblock_cosmetic_script(h, url) -> JS scriptlets chosen by the engine
//!   pcs_adblock_free_string(s), pcs_adblock_destroy(h)

use std::ffi::{CStr, CString};
use std::os::raw::{c_char, c_int};
use std::panic::catch_unwind;
use std::sync::Mutex;

use adblock::request::Request;
use adblock::{Engine, FilterSet, lists::ParseOptions};

pub struct PcsEngine {
    engine: Mutex<Engine>,
}

fn to_str(p: *const c_char) -> Option<String> {
    if p.is_null() {
        return None;
    }
    unsafe { CStr::from_ptr(p) }.to_str().ok().map(|s| s.to_owned())
}

fn to_c_string(s: String) -> *mut c_char {
    match CString::new(s) {
        Ok(c) => c.into_raw(),
        Err(_) => CString::new("").unwrap().into_raw(),
    }
}

#[no_mangle]
pub extern "C" fn pcs_adblock_create(lists_text: *const c_char) -> *mut PcsEngine {
    catch_unwind(|| {
        let text = to_str(lists_text).unwrap_or_default();
        let mut filter_set = FilterSet::new(false);
        filter_set.add_filter_list(text, ParseOptions::default());
        let engine = Engine::new_with_filter_set(filter_set);
        Box::into_raw(Box::new(PcsEngine {
            engine: Mutex::new(engine),
        }))
    })
    .unwrap_or(std::ptr::null_mut())
}

/// Returns 1 if the engine says the request must be blocked, else 0.
#[no_mangle]
pub extern "C" fn pcs_adblock_check(
    handle: *const PcsEngine,
    url: *const c_char,
    source_url: *const c_char,
    request_type: *const c_char,
    method: *const c_char,
) -> c_int {
    if handle.is_null() {
        return 0;
    }
    let handle = unsafe { &*handle };
    catch_unwind(|| {
        let url = match to_str(url) {
            Some(u) => u,
            None => return 0,
        };
        let source = to_str(source_url).unwrap_or_default();
        let rtype = to_str(request_type).unwrap_or_else(|| "other".to_string());
        let method = to_str(method).unwrap_or_default();
        let request = match Request::new(&url, &source, &rtype, &method) {
            Ok(r) => r,
            Err(_) => return 0,
        };
        let engine = handle.engine.lock().unwrap();
        if engine.check_network_request(&request).should_block() {
            1
        } else {
            0
        }
    })
    .unwrap_or(0)
}

/// Newline-joined CSS selectors the engine wants hidden on this page
/// (from URL-specific cosmetic rules in the filter lists). Free with
/// pcs_adblock_free_string.
#[no_mangle]
pub extern "C" fn pcs_adblock_cosmetic_hide(
    handle: *const PcsEngine,
    url: *const c_char,
) -> *mut c_char {
    if handle.is_null() {
        return to_c_string(String::new());
    }
    let handle = unsafe { &*handle };
    catch_unwind(|| {
        let url = to_str(url).unwrap_or_default();
        let engine = handle.engine.lock().unwrap();
        let resources = engine.url_cosmetic_resources(&url);
        let mut selectors: Vec<&String> = resources.hide_selectors.iter().collect();
        selectors.sort();
        to_c_string(
            selectors
                .iter()
                .map(|s| s.as_str())
                .collect::<Vec<_>>()
                .join("\n"),
        )
    })
    .unwrap_or_else(|_| to_c_string(String::new()))
}

/// Scriptlet code the engine wants injected on this page (##+js rules).
#[no_mangle]
pub extern "C" fn pcs_adblock_cosmetic_script(
    handle: *const PcsEngine,
    url: *const c_char,
) -> *mut c_char {
    if handle.is_null() {
        return to_c_string(String::new());
    }
    let handle = unsafe { &*handle };
    catch_unwind(|| {
        let url = to_str(url).unwrap_or_default();
        let engine = handle.engine.lock().unwrap();
        let resources = engine.url_cosmetic_resources(&url);
        to_c_string(resources.injected_script)
    })
    .unwrap_or_else(|_| to_c_string(String::new()))
}

#[no_mangle]
pub extern "C" fn pcs_adblock_free_string(s: *mut c_char) {
    if !s.is_null() {
        unsafe {
            drop(CString::from_raw(s));
        }
    }
}

#[no_mangle]
pub extern "C" fn pcs_adblock_destroy(handle: *mut PcsEngine) {
    if !handle.is_null() {
        unsafe {
            drop(Box::from_raw(handle));
        }
    }
}

#[no_mangle]
pub extern "C" fn pcs_adblock_version() -> *const c_char {
    // adblock-rust 0.13.6 (Brave), pinned in Cargo.toml's path dependency.
    b"brave/adblock-rust 0.13.6\0".as_ptr() as *const c_char
}
