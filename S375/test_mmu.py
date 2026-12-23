#!/usr/bin/env python3
"""NS32082 register and translation regression tests."""

import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

# LMR EIA, 4(SP)
# SMR EIA, R1
program = bytes.fromhex("1E 8B CF 04 1E 8F 0F")

commands = [
    f"deposit {0x1000+i:X} {b:02X}"
    for i, b in enumerate(program)
]

commands += [
    "deposit cfg 4",
    "deposit msr 2",
    "deposit eia 123456",
    "deposit sp0 2000",
    "deposit 2004 00",
    "deposit 2005 40",
    "deposit 2006 00",
    "deposit 2007 00",
    "deposit pc 1000",
    "step 2",
    "examine pc",
    "examine eia",
    "examine msr",
    "examine r1",
    "exit",
    ""
]

output = subprocess.run(
    [str(SIM)],
    input="\n".join(commands),
    capture_output=True,
    text=True,
    timeout=10,
    check=True,
).stdout

assert "Step expired" in output, output
assert "PC:\t00001007" in output, output
assert "EIA:\t00123456" in output, output
assert "R1:\t00123456" in output, output
assert "MSR:\t00000002" in output, output

print("LMR EIA invalidation: PASS")
print("SMR EIA exception address: PASS")
print("MSR preservation: PASS")
print("ALL MMU TESTS PASSED")
