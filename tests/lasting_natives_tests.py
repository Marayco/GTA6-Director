"""Offline test: no source tells the game a limit that lasts.

0.2.9 told 0xFA3FF61B2CBDA50C with 0 in every tick of a film with a recorded street, by a name that
ends in ThisFrame. It is a lasting limit of the traffic: the city had no driven car left until the
game was started again. Its two sisters set the limit of the traffic and of the parked cars, and of
the parked cars alone. Whoever needs one of them has to give it back on every way out: until then
none of the three may stand in src (src/core/traffic_cap.h).

    py -3.12 tests/lasting_natives_tests.py
"""

from __future__ import annotations

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LASTING = {0xFA3FF61B2CBDA50C, 0x5500241FDEFFE663, 0xE0650B81A99AC517}

checks = 0
failures = 0


def check(name: str, condition) -> None:
    global checks, failures
    checks += 1
    if not condition:
        failures += 1
        print(f"FAIL {name}")


def lasting_in(text: str) -> set[int]:
    return LASTING & {int(n.replace("'", ""), 16) for n in re.findall(r"0[xX]([0-9A-Fa-f']+)", text)}


def test_one_is_seen() -> None:
    check("one is seen, however it is written", lasting_in("constexpr uint64_t k = 0xfa3ff61b2cbda50cull;"))
    check("another native is not", not lasting_in("Call(0x3210EACB106ACAB4ull)"))


def test_none_is_told() -> None:
    seen = 0
    for folder, _, files in os.walk(os.path.join(ROOT, "src")):
        for name in files:
            if not name.endswith((".cpp", ".h", ".inl")):
                continue
            seen += 1
            with open(os.path.join(folder, name), encoding="utf-8", errors="replace") as f:
                found = lasting_in(f.read())
            check(f"{name} tells none of them {[hex(n) for n in found]}", not found)
    check("the sources are read", seen > 100)


if __name__ == "__main__":
    test_one_is_seen()
    test_none_is_told()
    print(f"lasting_natives_tests: {checks - failures}/{checks} checks passed")
    sys.exit(1 if failures else 0)
