#!/usr/bin/env python3
"""Regression test for the original Symmetric UNIX bootstrap."""

import hashlib
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

sim = Path(__file__).resolve().parent.parent / "BIN/s375"
rom = Path(sys.argv[1]).resolve()
img = Path(sys.argv[2]).resolve()

original = hashlib.sha256(img.read_bytes()).hexdigest()

assert original == (
    "c9810b36fa8f2d2d7ac5d51573ff15170"
    "b82f85737375a5ebab2e132a2a4cb79"
), original

commands = [
    f"load -r {rom}",
    f"attach -r wd3 {img}",
    "break 800389",
    "boot cpu",
    "nobreak 800389",
    "deposit r5 3",
    "deposit r7 2",
    "step 5000000",
    "examine pc",
    "examine E1BF-E23E",
    "exit",
    ""
]

env = dict(os.environ, S375_TEST_ADDR_SIZE="1")

output = subprocess.run(
    [str(sim)],
    input="\n".join(commands),
    text=True,
    capture_output=True,
    env=env,
    timeout=60,
    check=True
).stdout

print(output)

assert "loading /boot" in output
assert "7784+1908+29890" in output
assert "Boot: /vmunix" in output
assert "151552+22528+63588" in output

print("Original primary bootstrap: PASS")
print("Original secondary bootstrap: PASS")
print("Original kernel loading values: PASS")
print("Physical hardware console comparison: PASS")

assert hashlib.sha256(img.read_bytes()).hexdigest() == original

print("Original rescue floppy unchanged: PASS")

disasm = Path.home() / "tmp/gits/mame/unidasm"

if disasm.is_file():
    memory = {
        int(addr, 16): int(value, 16)
        for addr, value in re.findall(
            r"\b([0-9A-Fa-f]+):\s+([0-9A-Fa-f]{2})\b",
            output
        )
    }

    code = bytes(
        memory[addr] for addr in range(0xE1BF, 0xE23F)
    )

    print("\n=== Live secondary bootstrap instruction stream ===",
          flush=True)

    with tempfile.NamedTemporaryFile() as f:
        f.write(code)
        f.flush()

        subprocess.run(
            [
                str(disasm), f.name,
                "-arch", "ns32000",
                "-basepc", "0xE1BF"
            ],
            check=True
        )

print("UNIX BOOTSTRAP REGRESSION PASSED")
