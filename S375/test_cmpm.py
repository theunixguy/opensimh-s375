#!/usr/bin/env python3
"""NS32016 compare multiple instruction regression tests."""

import re
import subprocess
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

PSR_C = 0x01
PSR_L = 0x04
PSR_F = 0x20
PSR_Z = 0x40
PSR_N = 0x80


def run_case(name, size, left, right, expected):
    assert len(left) == len(right)

    length = len(left) * size
    assert 1 <= length <= 16

    # CMPMi 0(R0), 0(R1), count
    size_code = {1: 0, 2: 1, 4: 3}[size]

    word = (
        (8 << 11) |
        (9 << 6) |
        (1 << 2) |
        size_code
    )

    program = bytes([
        0xCE,
        word & 0xFF,
        word >> 8,
        0,
        0,
        length - 1,
    ])

    src = b"".join(x.to_bytes(size, "little") for x in left)
    dst = b"".join(x.to_bytes(size, "little") for x in right)

    commands = [
        "deposit pc 1000",
        "deposit psr E5",
        "deposit r0 2000",
        "deposit r1 3000",
    ]

    for base, data in [
        (0x1000, program),
        (0x2000, src),
        (0x3000, dst),
    ]:
        commands.extend(
            f"deposit {base+i:X} {b:02X}"
            for i, b in enumerate(data)
        )

    commands.extend([
        "step 1",
        "examine pc",
        "examine psr",
        "examine r0",
        "examine r1",
        f"examine 2000-{0x2000+length-1:X}",
        f"examine 3000-{0x3000+length-1:X}",
        "exit",
        "",
    ])

    result = subprocess.run(
        [str(SIM)],
        input="\n".join(commands),
        capture_output=True,
        text=True,
        timeout=10,
        check=True,
    )

    output = result.stdout + result.stderr

    def reg(name):
        match = re.search(
            rf"\b{name}:\s*([0-9A-Fa-f]+)",
            output
        )
        assert match, output
        return int(match.group(1), 16)

    assert "Step expired" in output, output

    assert reg("PC") == 0x1006, output
    assert reg("R0") == 0x2000, output
    assert reg("R1") == 0x3000, output

    assert reg("PSR") == (
        expected | PSR_C | PSR_F
    ), output

    for base, data in [(0x2000, src), (0x3000, dst)]:
        for i, value in enumerate(data):
            assert reg(f"{base+i:X}") == value, output

    print(f"{name}: PASS")


run_case(
    "CMPMB single byte equality",
    1, [42], [42], PSR_Z
)

run_case(
    "CMPMB maximum block equality",
    1, list(range(16)), list(range(16)), PSR_Z
)

run_case(
    "CMPMB signed and unsigned greater",
    1, [10], [5], PSR_N | PSR_L
)

run_case(
    "CMPMB signed and unsigned less",
    1, [5], [10], 0
)

run_case(
    "CMPMB signed less but unsigned greater",
    1, [0xFF], [1], PSR_L
)

run_case(
    "CMPMB signed greater but unsigned less",
    1, [1], [0xFF], PSR_N
)

run_case(
    "CMPMB first mismatch determines result",
    1, [1, 9, 0], [1, 2, 255],
    PSR_N | PSR_L
)

run_case(
    "CMPMW maximum block equality",
    2, list(range(8)), list(range(8)), PSR_Z
)

run_case(
    "CMPMW signed boundary",
    2, [0x1234, 0x8000], [0x1234, 1],
    PSR_L
)

run_case(
    "CMPMD maximum block equality",
    4, [1, 2, 3, 4], [1, 2, 3, 4], PSR_Z
)

run_case(
    "CMPMD signed boundary",
    4, [0x12345678, 0x80000000],
    [0x12345678, 1], PSR_L
)

print("ALL CMPM INSTRUCTION TESTS PASSED")
