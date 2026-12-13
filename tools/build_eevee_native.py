#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build the Eevee Android companion with the Android NDK and Eden Duo SDK."""

import argparse
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--llvm-bin", type=Path, required=True)
    parser.add_argument("--sdk", type=Path, required=True, help="directory containing core/mods")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    modules = Path(__file__).resolve().parents[1] / "native" / "modules"
    vendor = modules / "third_party" / "xbrz"
    output = args.output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    suffix = ".exe" if (args.llvm_bin / "clang.exe").exists() else ""
    target = ["--target=aarch64-linux-android24", "-O2", "-fPIC", "-fvisibility=hidden",
              f"-ffile-prefix-map={modules}=native/modules", f"-ffile-prefix-map={args.sdk.resolve()}=sdk"]
    checks = ["-DWASM_RT_MEMCHECK_BOUNDS_CHECK=1", "-DWASM_RT_USE_MMAP=0", "-DWASM_RT_ALLOW_SEGUE=0"]
    sources = [modules / "eevee_xbrz.c", vendor / "kayahr_xbrz.c",
               vendor / "wabt" / "wasm-rt-impl.c", vendor / "wabt" / "wasm-rt-mem-impl.c"]
    with TemporaryDirectory(prefix="eevee-native-") as directory:
        objects = []
        for source in sources:
            obj = Path(directory) / source.with_suffix(".o").name
            subprocess.run([args.llvm_bin / f"clang{suffix}", *target, "-std=gnu11", *checks,
                            "-I", vendor / "wabt", "-c", source, "-o", obj], check=True)
            objects.append(obj)
        subprocess.run([args.llvm_bin / f"clang++{suffix}", *target, "-std=c++20", "-shared",
                        "-static-libstdc++", "-Wl,--no-undefined", "-Wl,--strip-all",
                        "-I", args.sdk, modules / "0100187003A36000.cpp",
                        modules / "pla_font.cpp", *objects, "-o", output], check=True)


if __name__ == "__main__":
    main()
