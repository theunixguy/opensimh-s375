#!/usr/bin/env python3
"""NS32016 breakpoint, flag and diagnostic instructions."""

import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"


def memory(addr, data):
    return [
        f"deposit {addr+i:X} {b:02X}"
        for i, b in enumerate(data)
    ]


def dword(addr, value):
    return memory(addr, value.to_bytes(4, "little"))


def run_case(name, program, psr, expected, steps=1):
    commands = [
        "deposit pc 1000",
        f"deposit psr {psr:X}",
        "deposit sp0 9000",
        "deposit sp1 9800",
        "deposit mod 100",
        "deposit sb 7000",
        "deposit intbase 4000",
        "deposit r0 12345678",
    ]

    commands += memory(0x1000, program)

    # Original module static base.
    commands += dword(0x0100, 0x7000)

    # Exception handler module.
    commands += dword(0x0200, 0x6000)
    commands += dword(0x0208, 0x5000)

    # FLAG vector 7 -> code address 5010.
    commands += dword(0x401C, 0x00100200)

    # BPT vector 8 -> code address 5020.
    commands += dword(0x4020, 0x00200200)

    # RETT 0 in both handlers.
    commands += memory(
        0x5010, bytes.fromhex("42 00")
    )

    commands += memory(
        0x5020, bytes.fromhex("42 00")
    )

    expected = dict(expected)
    expected["R0"] = 0x12345678

    commands += [f"step {steps}"]
    commands += [f"examine {r}" for r in expected]
    commands += ["exit", ""]

    result = subprocess.run(
        [str(SIM)],
        input="\n".join(commands),
        capture_output=True,
        text=True,
        timeout=10,
        check=True,
    )

    output = result.stdout + result.stderr
    assert "Step expired" in output, output

    for reg, value in expected.items():
        match = re.search(
            rf"\b{reg}:\s*([0-9A-Fa-f]+)",
            output
        )

        assert match, output
        actual = int(match.group(1), 16)

        assert actual == value, (
            f"{name}: {reg}: "
            f"expected {value:X}, got {actual:X}\n"
            + output
        )

    print(f"{name}: PASS")


def trap_frame(psr, pc=0x1000, mod=0x100):
    frame = (
        pc.to_bytes(4, "little") +
        mod.to_bytes(2, "little") +
        psr.to_bytes(2, "little")
    )

    return {
        f"{0x8FF8+i:X}": b
        for i, b in enumerate(frame)
    }


run_case(
    "BPT supervisor breakpoint trap",
    bytes([0xF2]),
    0x845,
    {
        "PC": 0x5020,
        "SP0": 0x8FF8,
        "SP1": 0x9800,
        "PSR": 0x845,
        "MOD": 0x200,
        "SB": 0x6000,
        **trap_frame(0x845),
    }
)

run_case(
    "BPT user breakpoint trap",
    bytes([0xF2]),
    0xB45,
    {
        "PC": 0x5020,
        "SP0": 0x8FF8,
        "SP1": 0x9800,
        "PSR": 0x845,
        "MOD": 0x200,
        "SB": 0x6000,
        **trap_frame(0xB45),
    }
)

run_case(
    "FLAG clear continues normally",
    bytes([0xD2]),
    0x845,
    {
        "PC": 0x1001,
        "SP0": 0x9000,
        "SP1": 0x9800,
        "PSR": 0x845,
        "MOD": 0x100,
        "SB": 0x7000,
    }
)

run_case(
    "FLAG set enters flag trap",
    bytes([0xD2]),
    0x865,
    {
        "PC": 0x5010,
        "SP0": 0x8FF8,
        "PSR": 0x865,
        "MOD": 0x200,
        "SB": 0x6000,
        **trap_frame(0x865),
    }
)

run_case(
    "FLAG user-mode exception",
    bytes([0xD2]),
    0xB65,
    {
        "PC": 0x5010,
        "SP0": 0x8FF8,
        "SP1": 0x9800,
        "PSR": 0x865,
        "MOD": 0x200,
        **trap_frame(0xB65),
    }
)

run_case(
    "BPT exception return and state restoration",
    bytes([0xF2]),
    0xB45,
    {
        "PC": 0x1000,
        "SP0": 0x9000,
        "SP1": 0x9800,
        "PSR": 0xB45,
        "MOD": 0x100,
        "SB": 0x7000,
    },
    steps=2
)

run_case(
    "FLAG exception return and state restoration",
    bytes([0xD2]),
    0xB65,
    {
        "PC": 0x1000,
        "SP0": 0x9000,
        "SP1": 0x9800,
        "PSR": 0xB65,
        "MOD": 0x100,
        "SB": 0x7000,
    },
    steps=2
)

run_case(
    "DIA diagnostic loop",
    bytes([0xC2, 0xA2]),
    0x865,
    {
        "PC": 0x1000,
        "SP0": 0x9000,
        "SP1": 0x9800,
        "PSR": 0x865,
        "WAITING": 0,
        "MOD": 0x100,
        "SB": 0x7000,
    },
    steps=100
)

print("ALL DIAGNOSTIC INSTRUCTION TESTS PASSED")
