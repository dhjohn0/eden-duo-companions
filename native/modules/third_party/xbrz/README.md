# xBRZ native build

This is Klaus Reimer's AssemblyScript port of Zenju's xBRZ algorithm. The source under `upstream/` is from [xBRZ 1.1.2](https://github.com/kayahr/xbrz/tree/bab2980d2e7db4f292cbc48c459a7398fa4ea643), released under [GPL-3.0-only](upstream/LICENSE.md).

On 2026-12-13 the Eevee companion adapted xBRZ for native asset loading by generating `kayahr_xbrz.c` and `.h` with [WABT 1.0.42](https://github.com/WebAssembly/wabt/tree/1.0.42). The AssemblyScript is unmodified. The companion calls the generated implementation with the default small lookup table at 4×. WABT runtime sources in `wabt/` retain their [Apache-2.0 license](wabt/LICENSE).

To regenerate from this directory, use AssemblyScript 0.28.10 and WABT 1.0.42.

```sh
cd upstream
npm exec --yes --package assemblyscript@0.28.10 -- asc --config asconfig.json --target release --outFile ../xbrz.wasm
cd ..
wasm2c xbrz.wasm -n kayahr_xbrz -o kayahr_xbrz.c
```

The upstream WASM SHA-256 is `8bd19c2446e4e2a694cd9f12034e5d3e7bd08117d28befdc9dbea2e28aa65093`. The checked-in generated C and header carry attribution and have trailing whitespace removed.
