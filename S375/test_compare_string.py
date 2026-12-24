import re
import subprocess


def check(name, opcode, src, dst, count, expected,
          start=0, match=0, table=None):

    commands = [
        "deposit pc 1000",
        "deposit psr E5",
        f"deposit r0 {count:X}",
        f"deposit r1 {0x2000 + start:X}",
        f"deposit r2 {0x3000 + start:X}",
        "deposit r3 4000",
        f"deposit r4 {match:X}",
    ]

    for address, data in (
        (0x1000, bytes.fromhex(opcode)),
        (0x2000, src),
        (0x3000, dst),
    ):
        for i, byte in enumerate(data):
            commands.append(f"deposit {address+i:X} {byte:02X}")

    for index, value in (table or {}).items():
        commands.append(f"deposit {0x4000+index:X} {value:02X}")

    commands.extend([
        "step 1",
        "examine pc,r0,r1,r2,psr",
        "exit",
        "",
    ])

    result = subprocess.run(
        ["BIN/s375"],
        input="\n".join(commands),
        capture_output=True,
        text=True,
        check=True,
        timeout=30,
    ).stdout

    registers = ("R0", "R1", "R2", "PSR")
    for reg, value in zip(registers, expected):
        matches = re.findall(rf"\b{reg}:\s*([0-9A-Fa-f]+)", result)
        assert matches and int(matches[-1], 16) == value, result

    assert re.search(r"PC:\s*00001003\b", result), result
    print(f"{name}: PASS")


check("CMPSB equal strings", "0E 04 00",
      b"ABC", b"ABC", 3, (0, 0x2003, 0x3003, 0x41))

check("CMPSB unsigned greater", "0E 04 00",
      b"A\xff", b"A\x01", 2, (1, 0x2001, 0x3001, 0x05))

check("CMPSB signed greater", "0E 04 00",
      b"\x7f", b"\xff", 1, (1, 0x2000, 0x3000, 0x81))

check("CMPSW word comparison", "0E 05 00",
      b"\x00\x80", b"\x01\x00", 1,
      (1, 0x2000, 0x3000, 0x05))

check("CMPSD doubleword comparison", "0E 07 00",
      b"ABCDEFGH", b"ABCDEFGH", 2,
      (0, 0x2008, 0x3008, 0x41))

check("CMPSB backward", "0E 04 01",
      b"ABC", b"XBC", 3,
      (1, 0x2000, 0x3000, 0x01), start=2)

check("CMPSB until match", "0E 04 06",
      b"ABC", b"ABC", 3,
      (2, 0x2001, 0x3001, 0x61), match=ord("B"))

check("CMPSB while matching", "0E 04 02",
      b"AB", b"AB", 2,
      (1, 0x2001, 0x3001, 0x61), match=ord("A"))

check("CMPSTB translated comparison", "0E 84 00",
      b"ab", b"AB", 2, (0, 0x2002, 0x3002, 0x41),
      table={ord("a"): ord("A"), ord("b"): ord("B")})

check("CMPSB zero count", "0E 04 00",
      b"", b"", 0, (0, 0x2000, 0x3000, 0x41))

print("ALL STRING COMPARISON TESTS PASSED")
