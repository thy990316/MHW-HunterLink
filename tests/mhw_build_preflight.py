#!/usr/bin/env python3
"""Read-only preflight for game-build layouts used by the gathering modules."""
from __future__ import annotations
import argparse
import struct
import sys
from pathlib import Path

EXPECTED_TIMESTAMP = 0x66D13CB6  # MHW Iceborne 15.23, build 421810

# Code RVAs used by the public module references. The retail executable's
# on-disk .text section is packed, so prologue checks must run against the
# loaded process after the game unpacks it. This preflight only checks mapping.
CODE_RVAS = {
    "pickup target setter": 0x179F920,
    "pickup begin": 0x179F650,
    "pickup end": 0x179FBB0,
    "pouch GiveItem": 0x18951E0,
    "pouch-kind function": 0x1897610,
}

def read_layout(path: Path):
    data = path.read_bytes()
    if len(data) < 0x100 or data[:2] != b"MZ":
        raise ValueError("missing DOS header")
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("missing PE signature")
    machine, sections, timestamp = struct.unpack_from("<HHI", data, pe + 4)
    optional_size = struct.unpack_from("<H", data, pe + 20)[0]
    optional = pe + 24
    magic = struct.unpack_from("<H", data, optional)[0]
    if machine != 0x8664 or magic != 0x20B:
        raise ValueError(f"expected x64 PE32+, got machine 0x{machine:04X}, optional 0x{magic:04X}")
    table = optional + optional_size
    mappings = []
    for i in range(sections):
        off = table + i * 40
        name = data[off:off + 8].split(b"\0", 1)[0].decode("ascii", "replace")
        virtual_size, virtual_address, raw_size, raw_offset = struct.unpack_from("<IIII", data, off + 8)
        mappings.append((name, virtual_address, max(virtual_size, raw_size)))
    def section_for(rva):
        for name, va, span in mappings:
            if va <= rva < va + span:
                return name
        return None
    return timestamp, section_for

def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("executable", type=Path)
    path = parser.parse_args().executable
    try:
        timestamp, section_for = read_layout(path)
    except (OSError, ValueError, struct.error) as exc:
        print(f"FAIL cannot inspect {path}: {exc}")
        return 1
    print(f"MHW PE timestamp 0x{timestamp:08X}")
    ok = timestamp == EXPECTED_TIMESTAMP
    print(("PASS" if ok else "FAIL") + f" supported timestamp 0x{EXPECTED_TIMESTAMP:08X}")
    for name, rva in CODE_RVAS.items():
        section = section_for(rva)
        passed = section == ".text"
        print(("PASS" if passed else "FAIL") + f" {name} RVA 0x{rva:X} maps to {section or 'no section'}")
        ok &= passed
    print("NOTE retail .text is packed on disk; function-byte validation still must run in the loaded game process.")
    print("PASS build-421810 static preflight" if ok else "FAIL supported build layout preflight")
    return 0 if ok else 1

if __name__ == "__main__":
    raise SystemExit(main())
