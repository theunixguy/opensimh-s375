#!/usr/bin/env python3

"""Initial NS32081 floating-point conversion tests."""

import re
import struct
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

values = [0.9, 2.0, -1.5, 0.0, 1.25]

program = bytearray()

for i, value in enumerate(values):
    address = 0x2000 + 4 * i

    # MOVLF immediate binary64, absolute memory.
    program.extend(bytes.fromhex("3E 56 A5"))
    program.extend(struct.pack(">d", value))
    program.extend((0xC0000000 | address).to_bytes(4, "big"))

commands = [
    f"deposit {0x1000+i:X} {byte:02X}"
    for i, byte in enumerate(program)
]

commands += [
    "deposit cfg 2",
    "deposit pc 1000",
    f"step {len(values)}",
    f"examine 2000-{0x2000+4*len(values)-1:X}",
    "exit",
    ""
]

output = subprocess.run(
    [str(SIM)],
    input="\n".join(commands),
    capture_output=True,
    text=True,
    timeout=15,
    check=True
).stdout

print(output)
assert "Step expired" in output, output

memory = {
    int(addr, 16): int(value, 16)
    for addr, value in re.findall(
        r"([0-9A-F]+):\t([0-9A-F]{2})\b", output
    )
}

for i, value in enumerate(values):
    actual = bytes(
        memory[0x2000 + i*4 + j]
        for j in range(4)
    )

    expected = struct.pack("<f", value)
    assert actual == expected, (value, actual, expected)

    print(f"MOVLF {value}: PASS")

print("ALL FLOATING-POINT TESTS PASSED")
