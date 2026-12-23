#!/usr/bin/env python3
"""NS32016 user-to-supervisor SVC exception tests."""

import subprocess
import re

def check(psr):
    commands = []

    def put(address, data):
        for i, byte in enumerate(data):
            commands.append(
                f"deposit {address+i:X} {byte:02X}"
            )

    def put32(address, value):
        put(address, value.to_bytes(4, "little"))

    # SVC followed by NOP.
    put(0x1000, bytes.fromhex("E2 A2"))

    # Exception module and handler.
    put32(0x2000, 0x00ABCDEF)
    put32(0x2008, 0x5000)
    put(0x5000, bytes.fromhex("42 00"))

    # Original user module.
    put32(0x2200, 0x00123456)

    # SVC vector 5.
    put32(0x3014, 0x2000)

    commands += [
        "deposit cfg 4",
        "deposit intbase 3000",
        "deposit mod 2200",
        "deposit sb 123456",
        "deposit sp0 9000",
        "deposit sp1 7000",
        f"deposit psr {psr:X}",
        "deposit pc 1000",
        "step 1",
        "examine pc",
        "examine psr",
        "examine mod",
        "examine sb",
        "examine sp0",
        "examine sp1",
        "examine 8FF8-8FFF",

        # Model the kernel advancing the saved SVC PC.
        "deposit 8FF8 01",
        "step 1",
        "examine pc",
        "examine psr",
        "examine mod",
        "examine sb",
        "examine sp0",
        "examine sp1",
        "exit",
        ""
    ]

    output = subprocess.run(
        ["BIN/s375"],
        input="\n".join(commands),
        text=True,
        capture_output=True,
        check=True,
        timeout=10
    ).stdout

    expected = {
        "PC": ["00005000", "00001001"],
        "PSR": [f"{psr & ~0x300:04X}", f"{psr:04X}"],
        "MOD": ["2000", "2200"],
        "SB": ["00ABCDEF", "00123456"],
        "SP0": ["00008FF8", "00009000"],
        "SP1": ["00007000", "00007000"],
    }

    for register, values in expected.items():
        actual = re.findall(
            rf"{register}:\t([0-9A-F]+)", output
        )
        assert actual == values, (register, actual, values, output)

    frame = bytes.fromhex("00 10 00 00 00 22") + \
            psr.to_bytes(2, "little")

    for i, byte in enumerate(frame):
        assert re.search(
            rf"{0x8FF8+i:X}:\s+{byte:02X}\b", output
        ), output

    print(f"SVC and RETT with initial PSR={psr:04X}: PASS")

check(0x0B40)
check(0x0340)

print("Architectural SVC vector 5: PASS")
print("Supervisor stack selection: PASS")
print("User stack preserved: PASS")
print("Faulting SVC address saved: PASS")
print("Interrupt-enable state preserved: PASS")
print("Return to user mode: PASS")
print("ALL SUPERVISOR CALL TESTS PASSED")
