#!/usr/bin/env python3
"""Supervisor/user address-space transfer regression tests."""

import subprocess
import re

def run(commands):
    return subprocess.run(
        ["BIN/s375"],
        input="\n".join(commands + ["exit", ""]),
        capture_output=True,
        text=True,
        check=True,
        timeout=10
    ).stdout

def put(commands, address, data):
    for i, byte in enumerate(data):
        commands.append(
            f"deposit {address+i:X} {byte:02X}"
        )

def put32(commands, address, value):
    put(commands, address, value.to_bytes(4, "little"))

def setup(opcode, pte=0x6007):
    commands = []

    put(commands, 0x1000, bytes([0xAE, opcode, 0]))
    put32(commands, 0xA000, 0xB007)
    put32(commands, 0xB024, pte)

    # Same virtual address, different physical pages:
    # supervisor VA 1234 -> PA 1234
    # user       VA 1234 -> PA 6034

    put(commands, 0x1234, bytes.fromhex("11223344"))
    put(commands, 0x6034, bytes.fromhex("AABBCCDD"))

    commands += [
        "deposit ptb0 C000",
        "deposit ptb1 A000",
        "deposit msr 50002",
        "deposit cfg 4",
        "deposit psr 0060",
        "deposit r0 1234",
        "deposit r1 1234",
        "deposit pc 1000",
    ]

    return commands

def check(name, opcode, size, user_source):
    commands = setup(opcode)

    output = run(commands + [
        "step 1",
        "examine pc",
        "examine psr",
        "examine 1234-1237",
        "examine 6034-6037",
    ])

    assert "Step expired" in output, output
    assert "PC:\t00001003" in output, output
    assert "PSR:\t0060" in output, output

    supervisor = bytes.fromhex("11223344")
    user = bytes.fromhex("AABBCCDD")

    if user_source:
        supervisor = user[:size] + supervisor[size:]
    else:
        user = supervisor[:size] + user[size:]

    for address, data in [(0x1234, supervisor), (0x6034, user)]:
        for i, byte in enumerate(data):
            assert re.search(
                rf"{address+i:X}:\s+{byte:02X}\b",
                output
            ), (name, output)

    print(f"{name}: PASS")

for size, suffix, code in [(1, "B", 0), (2, "W", 1), (4, "D", 3)]:
    check("MOVUS" + suffix, 0x5C | code, size, True)
    check("MOVSU" + suffix, 0x4C | code, size, False)

# Writing a read-only user page must take an architectural abort.

commands = setup(0x4F, pte=0x6005)

put32(commands, 0x3008, 0x2000)
put32(commands, 0x2000, 0)
put32(commands, 0x2008, 0x5000)
put(commands, 0x5000, bytes.fromhex("A2"))

output = run(commands + [
    "deposit intbase 3000",
    "deposit sp0 9000",
    "break 5000",
    "step 10",
    "examine pc",
    "examine eia",
    "examine 6034-6037",
])

assert "Breakpoint, PC: 00005000" in output, output
assert "EIA:\t80001234" in output, output

for i, byte in enumerate(bytes.fromhex("AABBCCDD")):
    assert re.search(
        rf"{0x6034+i:X}:\s+{byte:02X}\b", output
    ), output

print("MOVSU protection fault delivered through abort vector: PASS")
print("Read-only user memory preserved: PASS")
print("ALL USER-SPACE TRANSFER TESTS PASSED")
