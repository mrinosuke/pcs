# Brave adblock engine - provenance & rebuild

PC Station's ad blocking is Brave's own open-source engine:

- **Engine:** `adblock` crate from https://github.com/brave/adblock-rust
  **v0.13.6**, commit `c4fb340e097c2e261dd6db61bd0b646ad8076b66` (MPL-2.0).
- **FFI shim:** `files/adblock-ffi/` (Rust, ~150 lines) exposes a small C ABI
  (`pcstation_adblock.h`): create-from-lists, check-network-request,
  cosmetic hide selectors, cosmetic scriptlets.
- **Prebuilt library:** `libpcstation_adblock.a` (8.7 MB, x86_64-pc-windows-gnu)
  is what CMake links. If it is deleted, the app still builds - ad blocking
  is then simply inactive.

## Rebuild the library

```sh
# one-time: install Rust (rustup) and the Windows target
rustup target add x86_64-pc-windows-gnu
# the build scripts clone brave/adblock-rust into deps/adblock-rust
cd files/adblock-ffi
cargo build --release --target x86_64-pc-windows-gnu
cp target/x86_64-pc-windows-gnu/release/libpcstation_adblock.a ../adblock/
```

## Filter lists

At runtime the engine loads every `.txt` list in the `filters/` folder next
to `PCStation.exe`. Shipped lists: EasyList, EasyPrivacy (easylist.to) and
uBlock filters (uBlockOrigin/uAssets). Replace them with fresh downloads to
update blocking; add any Adblock Plus-syntax list to extend it.
