#!/usr/bin/env python3
"""Verify original firmware loading a real floppy boot sector."""

import hashlib
import re
import subprocess
import sys
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"
rom = Path(sys.argv[1]).resolve()
image = Path(sys.argv[2]).resolve()

original = image.read_bytes()
assert len(original) == 819200

commands = [
    f"load -r {rom}",
    f"attach -r wd3 {image}",
    "break 800389",
    "boot cpu",
    "nobreak 800389",
    "deposit r5 3",
    "break 0",
    "continue",
    "examine pc",
    "examine 0-3FF",
    "exit",
]

result = subprocess.run(
    [str(SIM)],
    input="\n".join(commands) + "\n",
    capture_output=True,
    text=True,
    check=True,
    timeout=30,
)

assert "Breakpoint, PC: 00000000" in result.stdout, result.stdout
assert "PC:\t00000000" in result.stdout, result.stdout

memory = {}

for address, value in re.findall(
    r"(?m)^(?:sim> )?([0-9A-F]+):\t([0-9A-F]{2})\s*$",
    result.stdout
):
    memory[int(address, 16)] = int(value, 16)

assert len(memory) == 1024, len(memory)

loaded = bytes(memory[i] for i in range(1024))

assert loaded == original[:1024], "Boot sector mismatch"
assert image.read_bytes() == original, "Disk image modified"

print("Original Monitor 1.11 floppy bootstrap: PASS")
print("Boot sector transferred: 1024/1024 bytes")
print("Boot sector SHA-256:", hashlib.sha256(loaded).hexdigest())
print("Original floppy image unchanged: PASS")
print("Original firmware transferred execution to address zero: PASS")
print("ALL FLOPPY BOOT TESTS PASSED")
