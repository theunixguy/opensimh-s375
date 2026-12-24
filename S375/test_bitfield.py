import subprocess
import struct

def check(name, code, regs, expected, memory=None, result_memory=None):
    commands = []

    def put(addr, data):
        commands.extend(
            f"deposit {addr+i:X} {b:02X}"
            for i, b in enumerate(data)
        )

    put(0x1000, bytes.fromhex(code))

    for addr, value in (memory or {}).items():
        put(addr, struct.pack("<I", value))

    for reg, value in regs.items():
        commands.append(f"deposit {reg} {value & 0xffffffff:X}")

    commands += [
        "deposit psr 41",
        "deposit pc 1000",
        "step 1",
        "examine r0,r1,r2,psr"
    ]

    for addr in (result_memory or {}):
        commands.append(f"examine {addr:X}-{addr+3:X}")

    commands += ["exit", ""]

    out = subprocess.run(
        ["BIN/s375"],
        input="\n".join(commands),
        text=True,
        capture_output=True,
        timeout=10,
        check=True
    ).stdout

    assert "Step expired" in out, out
    assert "PSR:\t0041" in out, out

    for reg, value in expected.items():
        assert f"{reg.upper()}:\t{value:08X}" in out, out

    for addr, value in (result_memory or {}).items():
        for i, b in enumerate(struct.pack("<I", value)):
            assert f"{addr+i:X}:\t{b:02X}" in out, out

    print(f"{name}: PASS")

base = 0x12345678

check("Original mkfs EXTD instruction",
      "2E 53 80 0C 04 0B",
      {"fp": 0x4000, "r2": 5},
      {"r1": (base >> 5) & 0x7ff},
      {0x400c: 0x5000, 0x5004: base})

check("EXTD register extraction",
      "2E 53 00 0B",
      {"r0": base, "r2": 5},
      {"r1": (base >> 5) & 0x7ff})

check("EXTD full-width extraction",
      "2E 53 00 20",
      {"r0": base, "r2": 0},
      {"r1": base})

check("EXTD negative memory offset",
      "2E 53 40 00 08",
      {"r0": 0x5001, "r2": -1},
      {"r1": (base >> 7) & 0xff},
      {0x5000: base})

check("EXTB partial register preservation",
      "2E 50 00 08",
      {"r0": base, "r1": 0xaabbccdd, "r2": 8},
      {"r1": 0xaabbcc56})

check("EXTW partial register preservation",
      "2E 51 00 08",
      {"r0": base, "r1": 0xaabbccdd, "r2": 8},
      {"r1": 0xaabb0056})

mask = 0x7ff << 5

check("INSD register insertion",
      "AE 53 00 0B",
      {"r0": 0x5678, "r1": base, "r2": 5},
      {"r1": (base & ~mask) | ((0x5678 << 5) & mask)})

mask = 0xff << 7

check("INSD negative memory offset",
      "AE 53 02 00 08",
      {"r0": 0xab, "r1": 0x5001, "r2": -1},
      {"r0": 0xab, "r1": 0x5001},
      {0x5000: base},
      {0x5000: (base & ~mask) | ((0xab << 7) & mask)})

print("ALL VARIABLE BIT-FIELD TESTS PASSED")
