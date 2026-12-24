import subprocess
import tempfile
from pathlib import Path

SECTOR = 1024
SIZE = 1024 * 8 * 9 * SECTOR

def address(reg):
    return (0xc0fffc00 + reg * 2).to_bytes(4, "big")

def wr(reg, value):
    return bytes.fromhex("54 A5") + bytes([value]) + address(reg)

def rd(reg, dest):
    return bytes([0xce, 0x18 + dest * 0x40, 0xa8]) + address(reg)

def command(cyl, head, sector, cmd, ecc=False):
    return b"".join([
        wr(6, 0x40 | head | (0x80 if ecc else 0)),
        wr(2, 1),
        wr(3, sector),
        wr(4, cyl & 255),
        wr(5, cyl >> 8),
        wr(7, cmd),
    ])

def run(img, code, writable=False):
    commands = [
        f"attach {'-w' if writable else '-r'} wd0 {img}"
    ]
    commands += [
        f"deposit {0x1000+i:X} {b:02X}"
        for i, b in enumerate(code)
    ]
    commands += [
        "deposit pc 1000",
        f"break {0x1000+len(code):X}",
        "continue",
        "examine r0,r1,r2,r3",
        "exit",
        ""
    ]

    out = subprocess.run(
        ["BIN/s375"],
        input="\n".join(commands),
        text=True,
        capture_output=True,
        timeout=60,
        check=True
    ).stdout

    assert "Breakpoint" in out, out
    return out

with tempfile.TemporaryDirectory() as tmp:
    img = Path(tmp) / "test.img"

    with img.open("wb") as f:
        f.truncate(SIZE)
        f.seek(0)
        f.write(b"\x11" * SECTOR)
        f.seek(SIZE - SECTOR)
        f.write(b"\x22" * SECTOR)

    code = (
        command(0, 0, 0, 0x20, ecc=True) + rd(0, 0) +
        command(1023, 7, 8, 0x20) + rd(0, 1) +
        command(1023, 7, 9, 0x20) + rd(7, 2) +
        command(0, 0, 0, 0x30) + rd(1, 3)
    )

    out = run(img, code)

    assert "R0:\t00000011" in out, out
    print("First sector and ECC selection: PASS")

    assert "R1:\t00000022" in out, out
    print("Last sector and high cylinder byte: PASS")

    assert "R2:\t00000051" in out, out
    print("Out-of-range sector rejected: PASS")

    assert "R3:\t00000004" in out, out
    print("Read-only hard disk write protection: PASS")

    code = (
        command(1023, 7, 8, 0x30) +
        wr(0, 0x5a) * SECTOR +
        rd(7, 0) +
        b"\xa2" * 4096 +
        rd(7, 1)
    )

    out = run(img, code, writable=True)
    assert "R0:\t000000D0" in out, out
    assert "R1:\t00000050" in out, out
    print("Hard disk delayed write completion: PASS")

    with img.open("rb") as f:
        assert f.read(SECTOR) == b"\x11" * SECTOR
        f.seek(SIZE - 2 * SECTOR)
        assert f.read(SECTOR) == bytes(SECTOR)
        assert f.read(SECTOR) == b"\x5a" * SECTOR

    print("Full 1024-byte hard disk write: PASS")
    print("Adjacent sectors preserved: PASS")

print("ALL WD1010 HARD DISK TESTS PASSED")
