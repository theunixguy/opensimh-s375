import struct
import subprocess
import re

commands = []
instructions = []

PORT = 0x900200
INIT = 0x123400

def deposit(addr, data):
    for i, b in enumerate(data):
        commands.append(f"deposit {addr+i:X} {b:02X}")

def write(addr, value):
    instructions.append(
        bytes([0x54, 0xa5, value]) +
        struct.pack(">I", 0xc0000000 | addr)
    )

def read(addr, reg):
    instructions.append(
        struct.pack("<H", 0xa814 | (reg << 6)) +
        struct.pack(">I", 0xc0000000 | addr)
    )

def csr(reg, value):
    write(PORT + 2, reg)
    write(PORT, value & 255)
    write(PORT + 1, value >> 8)

deposit(0x2000, bytes(4))
deposit(0x2008, struct.pack("<I", 0x5000))
deposit(0x3048, struct.pack("<I", 0x2000))

deposit(INIT, struct.pack(
    "<H6s8sII",
    0,
    bytes.fromhex("023750000001"),
    bytes(8),
    0x4000,
    0x4800
))

csr(1, INIT & 0xffff)
csr(2, INIT >> 16)
csr(3, 3)
csr(0, 0x0041)

read(0xfffe00, 0)
setup_count = len(instructions)

read(0xfffe00, 1)

resume_pc = 0x1000 + sum(map(len, instructions))

instructions.append(bytes.fromhex("A2 A2"))

deposit(0x1000, b"".join(instructions))

# Acknowledge IDON and return from interrupt.
deposit(0x5000,
    bytes([0x54, 0xa5, 0x01]) +
    struct.pack(">I", 0xc0900201) +
    bytes.fromhex("42 00")
)

commands += [
    "deposit cfg 5",
    "deposit intbase 3000",
    "deposit mod 2000",
    "deposit sp0 9000",
    "deposit psr 0",
    "deposit ipl 7",
    "deposit pc 1000",
    f"step {setup_count}",
    "examine r0",
    "deposit ipl 0",
    "step 1",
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
    "exit"
]

result = subprocess.run(
    ["BIN/s375"],
    input="\n".join(commands) + "\n",
    text=True,
    capture_output=True,
    timeout=15,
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
print("Masked Ethernet interrupt: PASS")

assert values("R1") == [0x12]
print("Ethernet interrupt status vector: PASS")

assert values("PC") == [
    0x5000, resume_pc, resume_pc + 1
]
print("Ethernet hardware interrupt delivery: PASS")
print("Interrupt acknowledgement and return: PASS")

assert values("SP0") == [0x8ff8, 0x9000]
print("Interrupt stack restoration: PASS")

print("ALL LANCE INTERRUPT TESTS PASSED")
