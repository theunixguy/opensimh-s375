#!/usr/bin/env python3

import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

def check(name, code, setup, expected):
    commands = [
        f"deposit {0x1000+i:X} {b:02X}"
        for i, b in enumerate(bytes.fromhex(code))
    ]

    commands += setup + ["deposit pc 1000", "step 1"]
    commands += [f"examine {r}" for r in expected]
    commands += ["exit", ""]

    output = subprocess.run(
        [str(SIM)],
        input="\n".join(commands),
        capture_output=True,
        text=True,
        check=True,
        timeout=10
    ).stdout

    assert "Step expired" in output, output

    for reg, value in expected.items():
        assert f"{reg.upper()}:\t{value}" in output, output

    print(f"{name}: PASS")

check("SKPSD nonzero termination", "0E 0F 02",
      ["deposit r0 3", "deposit r1 2000",
       "deposit r4 0", "deposit psr 41",
       "deposit 2008 01"],
      {"r0":"00000001", "r1":"00002008", "psr":"0061"})

check("SKPSD complete scan", "0E 0F 02",
      ["deposit r0 3", "deposit r1 2000",
       "deposit r4 0", "deposit psr 61"],
      {"r0":"00000000", "r1":"0000200C", "psr":"0041"})

check("FFSD first set bit", "6E 07 49 00",
      ["deposit r1 2000", "deposit r4 0",
       "deposit 2001 02", "deposit psr 20"],
      {"r4":"00000009", "psr":"0000"})

check("FFSD no set bits", "6E 07 49 00",
      ["deposit r1 2000", "deposit r4 0",
       "deposit psr 0"],
      {"r4":"00000000", "psr":"0020"})

check("CVTP bit address", "6E 20 48 00",
      ["deposit r1 2000", "deposit r4 9",
       "deposit psr 41"],
      {"r0":"00010009", "psr":"0041"})

print("ALL BITMAP TESTS PASSED")
