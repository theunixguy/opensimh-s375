#!/usr/bin/env python3

import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

program = bytes.fromhex(
    "3E 0F A0 A5 A5 FE 05 "
    "3E B7 00 "
    "3E F7 00 "
    "3E 0F 48 20 "
    "3E 37 01"
)

commands = [
    f"deposit {0x1000+i:X} {b:02X}"
    for i, b in enumerate(program)
]

commands += [
    "deposit 2020 03",
    "deposit 2021 12",
    "deposit 2022 00",
    "deposit 2023 00",
    "deposit r1 2000",
    "deposit cfg 2",
    "deposit pc 1000",
    "step 5",
    "examine pc",
    "examine r2",
    "examine r3",
    "examine r4",
    "examine fsr",
    "exit",
    ""
]

output = subprocess.run(
    [str(SIM)],
    input="\n".join(commands),
    capture_output=True,
    text=True,
    timeout=20,
    check=True,
).stdout

print(output)

assert f"PC:\t{0x1000+len(program):08X}" in output
assert "R2:\t0000FE05" in output
assert "R3:\t0000FE00" in output
assert "R4:\t00001203" in output
assert "FSR:\t1200" in output

print("LFSR immediate operand: PASS")
print("16-bit NS32081 FSR width: PASS")
print("SFSR register destination: PASS")
print("Trap status acknowledgement: PASS")
print("LFSR memory operand: PASS")
print("SIMH FSR inspection: PASS")
print("ALL FSR TESTS PASSED")
