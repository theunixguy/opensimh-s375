#!/usr/bin/env python3

"""Test Symmetric 375 auxiliary UARTs using OpenSIMH TMXR."""

import re
import socket
import subprocess
import tempfile
import time
from pathlib import Path

SIM = Path(__file__).resolve().parent.parent / "BIN/s375"

def address(n):
    return (0xc0000000 | n).to_bytes(4, "big")

def writeb(addr, value):
    return bytes([0x54, 0xa5, value]) + address(addr)

def readb(addr):
    return bytes([0xce, 0x18, 0xa8]) + address(addr)

def test_line(unit, base, channel, rxvector, txvector):
    with socket.socket() as listener:
        listener.bind(("127.0.0.1", 0))
        port = listener.getsockname()[1]
    offset = channel * 16
    mode = base + offset
    command = mode + 4
    data = mode + 6
    opcr = base + 26
    rxmask = 0x10 << channel
    txmask = 0x40 << channel

    with tempfile.TemporaryFile(mode="w+b") as log:
        proc = subprocess.Popen(
            [str(SIM)],
            stdin=subprocess.PIPE,
            stdout=log,
            stderr=subprocess.STDOUT,
            text=True
        )

        sequence = 0

        def execute(commands):
            nonlocal sequence
            sequence += 1
            marker = f"SERIAL_TEST_MARKER_{sequence:04d}"

            proc.stdin.write(
                "\n".join(commands + ["echo " + marker]) + "\n"
            )
            proc.stdin.flush()

            deadline = time.monotonic() + 10

            while time.monotonic() < deadline:
                log.seek(0)
                output = log.read().decode(errors="replace")

                if marker in output:
                    return output

                if proc.poll() is not None:
                    raise RuntimeError(output)

                time.sleep(0.02)

            raise RuntimeError("SIMH command timed out:\n" + output)

        def instructions(*parts):
            code = b"".join(parts)

            commands = [
                f"deposit {0x1000+i:X} {b:02X}"
                for i, b in enumerate(code)
            ]

            commands += [
                "deposit pc 1000",
                f"step {len(parts)}",
                "examine r0"
            ]

            output = execute(commands)
            values = re.findall(r"R0:\s+([0-9A-F]+)", output)
            return int(values[-1], 16)

        def poll():
            output = execute([
                "deposit pc 6000",
                "step 8192",
                "examine pc"
            ])

            assert "PC:\t00006000" in output, output

        try:
            output = execute([
                f"attach tty{unit} 127.0.0.1:{port}",
                "deposit cfg 5",
                "deposit psr 0",
                "deposit sp0 9000",
                "deposit 6000 EA",
                "deposit 6001 00"
            ])

            assert "Listening on port" in output, output
            assert "Can't open network port" not in output, output

            with socket.create_connection(
                ("127.0.0.1", port), timeout=5
            ) as terminal:

                terminal.settimeout(3)

                instructions(
                    writeb(command, 0x10),
                    writeb(mode, 0x13),
                    writeb(mode, 0x07),
                    writeb(command, 0x05),
                    writeb(opcr, 0),
                    readb(mode + 2)
                )

                poll()

                # Send a unique string through the emulated UART.
                message = f"S375-SERIAL-{unit}-OK".encode()

                instructions(
                    *[writeb(data, b) for b in message]
                )

                poll()

                received = b""

                while message not in received:
                    chunk = terminal.recv(4096)
                    assert chunk, received
                    received += chunk

                print(f"TTY{unit} TCP transmit: PASS")

                # Seven-bit mode strips software-generated parity.
                message7 = b"PARITY-STRIPPED"

                instructions(
                    *[writeb(data, b | 0x80) for b in message7]
                )
                poll()

                received = b""
                while message7 not in received:
                    chunk = terminal.recv(4096)
                    assert chunk, received
                    received += chunk

                print(f"TTY{unit} 7B parity stripping: PASS")

                # Eight-bit mode preserves the high bit.
                execute([f"set tty{unit} 8B"])

                message8 = bytes([0xa5, 0xd5, 0xe1])

                instructions(
                    *[writeb(data, b) for b in message8]
                )
                poll()

                received = b""
                while message8 not in received:
                    chunk = terminal.recv(4096)
                    assert chunk, received
                    received += chunk

                print(f"TTY{unit} 8B transmission: PASS")

                terminal.sendall(bytes([0xe1]))
                time.sleep(0.1)
                poll()

                assert instructions(readb(data)) == 0xe1

                print(f"TTY{unit} 8B reception: PASS")

                execute([f"set tty{unit} 7B"])


                # Enable the dedicated receiver interrupt.
                instructions(writeb(opcr, rxmask))

                character = 0x60 + unit
                terminal.sendall(bytes([character]))
                time.sleep(0.1)
                poll()

                assert instructions(
                    readb(mode + 2)
                ) & 1

                assert instructions(
                    readb(0xfffe00)
                ) == rxvector

                assert instructions(
                    readb(data)
                ) == character

                assert instructions(
                    readb(0xfffe00)
                ) == 0x1f

                print(f"TTY{unit} TCP receive: PASS")
                print(f"TTY{unit} RX vector {rxvector:02X}: PASS")
                print(f"TTY{unit} RX interrupt clearing: PASS")

                # Enable the dedicated transmitter interrupt.
                assert instructions(
                    writeb(opcr, txmask),
                    readb(0xfffe00)
                ) == txvector

                assert instructions(
                    writeb(command, 0x08),
                    readb(0xfffe00)
                ) == 0x1f

                print(f"TTY{unit} TX vector {txvector:02X}: PASS")
                print(f"TTY{unit} TX interrupt clearing: PASS")

        except Exception:
            log.seek(0)
            print(log.read().decode(errors="replace"))
            raise

        finally:
            if proc.poll() is None:
                proc.stdin.write(
                    f"detach tty{unit}\nexit\n"
                )
                proc.stdin.flush()

                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()

test_line(1, 0xfff200, 1, 0x18, 0x19)
test_line(2, 0xfff600, 0, 0x1a, 0x1b)
test_line(3, 0xfff600, 1, 0x1c, 0x1d)

print("ALL AUXILIARY SERIAL TESTS PASSED")
