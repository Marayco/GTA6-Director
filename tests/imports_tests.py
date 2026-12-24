"""What the programs ask Windows for before anything of theirs runs.

Windows N and KN come without Media Foundation. With its libraries among those a program is loaded
with, the plugin did not load there at all, and nothing said why. It is linked to load them when a
video is first written or read (scripts/build.ps1); the tool and the lab use nothing of them. This
reads the import tables of what was built to see that both hold.

    py -3.12 tests/imports_tests.py
"""

from __future__ import annotations

import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, "scripts", "build.ps1")
MADE = [
    os.path.join(ROOT, "build", "plugin", "gta6director.dll"),
    os.path.join(ROOT, "build", "tool", "gta6d.exe"),
    os.path.join(ROOT, "build", "ui", "gta6-ui-lab.exe"),
]
LATE = {"mfplat.dll", "mfreadwrite.dll"}

checks = 0
failures = 0


def check(what: str, ok: bool) -> None:
    global checks, failures
    checks += 1
    if not ok:
        failures += 1
        print(f"FAIL {what}")


def imports(path: str) -> tuple[set[str], set[str]]:
    """The libraries a 64-bit program is loaded with, and those it loads when it first calls them."""
    with open(path, "rb") as f:
        data = f.read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    assert data[pe:pe + 4] == b"PE\0\0", path
    sections, optional = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
    head = pe + 24
    assert struct.unpack_from("<H", data, head)[0] == 0x20B, path
    table = [struct.unpack_from("<IIII", data, head + optional + i * 40 + 8) for i in range(sections)]

    def at(rva: int) -> int:
        for size, begins, raw_size, raw in table:
            if begins <= rva < begins + max(size, raw_size):
                return rva - begins + raw
        raise ValueError(f"{path}: {rva:#x} is in no section")

    def text(rva: int) -> str:
        begins = at(rva)
        return data[begins:data.index(b"\0", begins)].decode("ascii").lower()

    def names(directory: int, size: int, name_at: int) -> set[str]:
        rva = struct.unpack_from("<I", data, head + 112 + directory * 8)[0]
        found: set[str] = set()
        entry = at(rva) if rva else 0
        while rva and (name := struct.unpack_from("<I", data, entry + name_at)[0]):
            found.add(text(name))
            entry += size
        return found

    return names(1, 20, 12), names(13, 32, 4)


if __name__ == "__main__":
    for path in MADE:
        name = os.path.basename(path)
        if not os.path.exists(path):
            print(f"SKIP {name}: it has not been built")
            continue
        if os.path.getmtime(path) < os.path.getmtime(BUILD):
            print(f"SKIP {name}: it is older than scripts/build.ps1")
            continue
        loaded, late = imports(path)
        check(f"{name} is loaded with kernel32.dll (the table was read)", "kernel32.dll" in loaded)
        check(f"{name} starts without Media Foundation ({', '.join(sorted(loaded & LATE))})", not loaded & LATE)
        if name == "gta6director.dll":
            check(f"{name} loads both its libraries when a video needs them", LATE <= late)
    if failures:
        print(f"FAIL imports_tests ({failures} of {checks} checks failed)")
        sys.exit(1)
    print(f"PASS imports_tests ({checks} checks)")
