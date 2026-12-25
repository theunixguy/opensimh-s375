import os
import struct
import subprocess
import re

commands = []
instructions = []

INTMASK = 0xfffe00

def deposit(addr, data):
    for i, b in enumerate(data):
        commands.append(f"deposit {addr+i:X} {b:02X}")

def write(value):
    instructions.append(
        bytes([0x54, 0xa5, value]) +
        struct.pack(">I", 0xc0000000 | INTMASK)
    )

def read(reg):
    instructions.append(
        struct.pack("<H", 0xa814 | (reg << 6)) +
        struct.pack(">I", 0xc0000000 | INTMASK)
    )

# Module descriptor and software network interrupt vector.
deposit(0x2000, bytes(4))
deposit(0x2008, struct.pack("<I", 0x5000))
deposit(0x3054, struct.pack("<I", 0x2000))

# Request software interrupt while masked.
write(0x01)
write(0x09)
read(0)

# Unmask while preserving the request.
write(0x00)
read(1)

setup_count = len(instructions)
resume_pc = 0x1000 + sum(map(len, instructions))

read(2)

end_pc = 0x1000 + sum(map(len, instructions))

deposit(0x1000, b"".join(instructions))

# Clear software interrupt request and return.
deposit(0x5000,
    bytes([0x54, 0xa5, 0x08]) +
    struct.pack(">I", 0xc0fffe00) +
    bytes.fromhex("42 00")
)

commands += [
    "deposit cfg 5",
    "deposit intbase 3000",
    "deposit mod 2000",
    "deposit sp0 9000",
    "deposit psr 0",
    "deposit pc 1000",
    f"step {setup_count}",
    "examine r0",
    "examine r1",
    "deposit psr 800",
    "break 5000",
    "step 10",
    "examine pc",
    "examine sp0",
    "nobreak 5000",
    "step 2",
    "examine pc",
    "examine sp0",
    "step 1",
    "examine pc",
    "examine r2",
    "exit"
]

result = subprocess.run(
    ["BIN/s375"],
    input="\n".join(commands) + "\n",
    text=True,
    capture_output=True,
    timeout=15,
    env={**os.environ, "S375_LEGACY_SOFTNET": "0"},

    check=True
)

output = result.stdout + result.stderr
print(output)

def values(reg):
    return [
        int(v, 16)
        for v in re.findall(
            rf"(?m)^sim> {reg}:\s+([0-9A-F]+)",
            output
        )
    ]

assert values("R0") == [0x1f]
print("Masked software interrupt: PASS")

assert values("R1") == [0x15]
print("Pending request preserved across mask change: PASS")

assert values("PC") == [
    0x5000, resume_pc, end_pc
]
print("Software network interrupt delivery: PASS")
print("Interrupt return: PASS")

assert values("SP0") == [0x8ff8, 0x9000]
print("Interrupt stack restoration: PASS")

assert values("R2") == [0x1f]
print("Software interrupt request cleared: PASS")

print("ALL 1987 LATCHED SOFTWARE INTERRUPT TESTS PASSED")
