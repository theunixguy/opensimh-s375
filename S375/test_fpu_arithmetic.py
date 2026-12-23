#!/usr/bin/env python3

import re
import struct
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

program = bytearray()
count = 0

def ins(prefix, word, extension=b""):
    global count
    program.append(prefix)
    program.extend(word.to_bytes(2, "little"))
    program.extend(extension)
    count += 1

def f9(op, src, dst, flags, extension=b""):
    ins(0x3E, (src << 11) | (dst << 6) |
        (op << 3) | flags, extension)

def f11(op, src, dst, single=False, extension=b""):
    ins(0xBE, (src << 11) | (dst << 6) |
        (op << 2) | int(single), extension)

def address(n):
    return (0xC0000000 | n).to_bytes(4, "big")

# MOVDL -7,F0
f9(0, 20, 0, 3, struct.pack(">i", -7))

# MOVWL 3,F2
f9(0, 20, 2, 1, struct.pack(">h", 3))

# ADDL F2,F0 => -4
f11(0, 2, 0)

# SUBL 2.0,F0 => -6
f11(4, 20, 0, extension=struct.pack(">d", 2.0))

# MULL F2,F0 => -18
f11(12, 2, 0)

# DIVL F2,F0 => -6
f11(8, 2, 0)

# Register and stack double-precision moves.
f11(1, 0, 4)
f11(1, 4, 23)
f11(1, 23, 6)

# MOVLF F6,@2000
f9(2, 6, 21, 6, address(0x2000))

# MOVL F6,@2004
f11(1, 6, 21, extension=address(0x2004))

# MOVF 1.25,F3
f11(1, 20, 3, True, struct.pack(">f", 1.25))

# MOVFL F3,F4
f9(3, 3, 4, 3)

# MOVL F4,@200C
f11(1, 4, 21, extension=address(0x200C))

# TRUNCLD F4,R0 => 1
f9(5, 4, 0, 3)

# CMPL 2.0,F4 => N set
f11(2, 20, 4, extension=struct.pack(">d", 2.0))

# Verify shared register storage with odd-register long operand.
f11(1, 20, 1, extension=struct.pack(">d", 2.5))
f11(1, 0, 21, True, address(0x2014))
f11(1, 1, 21, True, address(0x2018))

commands = [
    f"deposit {0x1000+i:X} {b:02X}"
    for i, b in enumerate(program)
]

commands += [
    "deposit cfg 2",
    "deposit sp0 9000",
    "deposit psr 0",
    "deposit pc 1000",
    f"step {count}",
    "examine pc",
    "examine sp0",
    "examine r0",
    "examine psr",
    "examine 2000-201B",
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

memory = {
    int(a, 16): int(v, 16)
    for a, v in re.findall(
        r"\b([0-9A-F]+):\t([0-9A-F]{2})\b",
        output
    )
}

def verify(name, address, expected):
    actual = bytes(memory[address+i]
                   for i in range(len(expected)))
    assert actual == expected, (name, actual.hex(), expected.hex())
    print(name + ": PASS")

assert f"PC:\t{0x1000+len(program):08X}" in output
assert "SP0:\t00009000" in output
assert "R0:\t00000001" in output
assert "PSR:\t0080" in output

verify("MOVLF and floating arithmetic", 0x2000,
       struct.pack("<f", -6.0))

verify("MOVL register and stack transfers", 0x2004,
       struct.pack("<d", -6.0))

verify("MOVF and MOVFL conversions", 0x200C,
       struct.pack("<d", 1.25))

verify("Odd-register double-precision high half", 0x2014,
       struct.pack("<I", 0x40040000))

verify("Odd-register double-precision low half", 0x2018,
       struct.pack("<I", 0))

print("Stack restoration: PASS")
print("TRUNCLD: PASS")
print("CMPL: PASS")
print("ALL FLOATING-POINT ARITHMETIC TESTS PASSED")
