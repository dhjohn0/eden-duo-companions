#!/usr/bin/env python3
"""Build Eevee's touch-battle command plans from the player's two main NSOs."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory

import lz4.block


TITLE = "0100187003A36000"
COMMAND_EVENT = {
    "0A3F0D21E67DAD80BB39BEEAEDBB0BAB00000000000000000000000000000000": 0xAB3DA4,
    "5831EC64D6B696FD69E69505821B97B100000000000000000000000000000000": 0xAB3CE4,
}


def make_plan(main, code):
    data = main.read_bytes()
    build = data[0x40:0x60].hex().upper()
    site = COMMAND_EVENT[build]
    segments = [struct.unpack_from("<III", data, offset) for offset in (0x10, 0x20, 0x30)]
    file_offset, location, size = segments[0]
    packed_size, = struct.unpack_from("<I", data, 0x60)
    text = lz4.block.decompress(data[file_offset:file_offset + packed_size],
                                uncompressed_size=size)
    signature = bytes.fromhex("60030054687242b9c8000034")
    if text[site - location - 4:site - location + 8] != signature:
        raise ValueError(f"{build}: unexpected instructions at command-view event read")
    # The helper has three external references. Check the instruction templates
    # before passing their offsets to the load-plan relocator.
    words = struct.unpack(f"<{len(code) // 4}I", code)
    if len(words) != 33 or (words[3], words[4], words[-1]) != (0x90000009, 0x91000129, 0x14000000):
        raise ValueError("Unexpected helper instruction layout")
    return {
        "title_id": TITLE, "build_id": build, "module": "main", "format": 2,
        "layout": {
            "segments": [{"location": loc, "size": length} for _, loc, length in segments],
            "bss_size": struct.unpack_from("<I", data, 0x3C)[0],
        },
        "mailbox_size": 4096, "mailbox_epoch_offset": 4092,
        "patches": [{
            "offset": site, "expected": "687242b9", "replacement": "00000014",
            "relocations": [{"offset": 0, "kind": "aarch64_branch26", "target": "code", "addend": 0}],
        }],
        "guest_code": {
            "bytes": code.hex(),
            "relocations": [
                {"offset": 12, "kind": "aarch64_adrp", "target": "mailbox", "addend": 0},
                {"offset": 16, "kind": "aarch64_add_lo12", "target": "mailbox", "addend": 0},
                {"offset": len(code) - 4, "kind": "aarch64_branch26", "target": "main", "addend": site + 4},
            ],
        },
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--llvm-bin", type=Path, required=True)
    parser.add_argument("main", type=Path, nargs=2)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    tool_suffix = ".exe" if (args.llvm_bin / "clang.exe").exists() else ""
    with TemporaryDirectory() as temp:
        obj, binary = Path(temp) / "probe.o", Path(temp) / "probe.bin"
        subprocess.run([args.llvm_bin / ("clang" + tool_suffix), "--target=aarch64-none-elf",
                        "-c", root / "native/modules/eevee_battle_guest.S", "-o", obj], check=True)
        subprocess.run([args.llvm_bin / ("llvm-objcopy" + tool_suffix), "--dump-section",
                        f".text={binary}", obj], check=True)
        code = binary.read_bytes()
    plans = [make_plan(path, code) for path in args.main]
    if {plan["build_id"] for plan in plans} != COMMAND_EVENT.keys():
        raise ValueError("Supply the distinct Eevee 1.0.0 and 1.0.2 main binaries")
    for plan in plans:
        path = root / "packages/PokemonLetsGoEevee/dualscreen/guest" / plan["build_id"] / "load-plan.json"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(plan, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
