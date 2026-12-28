# Symmetric 375 — Installation and Operation

This guide describes how to build and run the Symmetric 375
simulator using Open SIMH, the preserved Monitor 1.11 firmware
and the reconstructed SYMMETRIX Release 4 UNIX system.

## Requirements

The installation procedure has been tested on Ubuntu 24.04
Linux (x86-64).

Typical Ubuntu/Debian build dependencies:

    sudo apt install build-essential git wget libpcap-dev \
        libpcre2-dev libpng-dev zlib1g-dev

The setup script requires Bash, wget or curl, and either
sha256sum or shasum.

Allow at least 150 MiB of runtime disk space, excluding the
Open SIMH source checkout and build files.

Administrator privileges are not required to run the simulator
or install the historical operating system images.

## Build the simulator

Clone the repository containing Symmetric 375 simulator support
and change into the root directory of the resulting source
checkout.

Verify that the checkout contains the S375 directory.

Build the simulator:

    make s375

The resulting simulator executable is located at BIN/s375.

## Install the operating system

From the Open SIMH source directory:

    ./S375/setup.sh ../system

This creates a self-contained runtime directory alongside
the source repository.

Other installation locations may be specified:

    ./S375/setup.sh ./system
    ./S375/setup.sh ~/Systems/symmetric375

If no directory is specified, the default is:

    ~/s375-runtime

The installer refuses to overwrite an existing installation.

The original firmware and latest released system image are
downloaded automatically from the Internet Archive:

- https://archive.org/details/symmetric-375-roms
- https://archive.org/details/symmetric-375-symmetrix-release-4

The firmware SHA-256 checksum is verified against the known
Monitor 1.11 preservation checksum.

The system image filename and SHA-256 checksum are obtained
from the latest.sha256 release manifest.

The reconstructed disk image is a raw 72 MiB sector image
with 1024 cylinders, 8 heads, 9 sectors per track and
1024 bytes per sector.

## Start the simulator

For an installation created at ../system:

    cd ../system
    ./start-s375.sh

The original monitor firmware automatically loads the
historical UNIX kernel.

A successful boot ends with:

    4.2 SYMMETRIX (symmetrix)

    login:

The initial system permits root login without a password.

This is a historical operating system intended for preservation,
research and experimentation. Keep it on a controlled network.
Its original Telnet and FTP services do not provide modern
transport security.

## Runtime directory

    system/
        runtime/
            s375
            s375-monitor-1.11.bin
        masters/
            latest.sha256
            s375-system-YYYYMMDD.img
        images/
            s375-system.img
        transfer/
        s375.ini
        start-s375.sh

The runtime installation is independent of the Open SIMH
source checkout.

The dated image under masters/ and the monitor firmware
are marked read-only. UNIX runs from the separate writable
image under images/.

Changes made inside UNIX persist in the working image.

## Serial terminals

The original Symmetric 375 provides four serial channels:
the system console and three auxiliary terminal ports.

The default configuration exposes the auxiliary terminals
through standard SIMH terminal multiplexer facilities.

| UNIX device | Host connection |
|-------------|-----------------|
| /dev/console | Simulator terminal |
| /dev/tty1 | telnet localhost 3751 |
| /dev/tty2 | telnet localhost 3752 |
| /dev/tty3 | telnet localhost 3753 |

The three auxiliary terminals have getty entries configured
in the reconstructed system image.

The listeners bind to localhost by default. Ports may be
changed by editing s375.ini while the simulator is stopped.

Each concurrently running simulator instance must use
different TCP listening ports.

## Optional Ethernet networking

Ethernet is disabled by default in the installed SIMH
configuration. No host network setup is required for
normal console and auxiliary serial terminal access.

Live Ethernet operation has been validated using Linux TAP.

Example configuration for a new local TAP interface:

    sudo ip tuntap add dev tap42bsd mode tap user "$USER"
    sudo ip addr add 192.168.242.1/24 dev tap42bsd
    sudo ip link set tap42bsd up

If this interface already exists, inspect its configuration
rather than creating it again.

With the simulator stopped, uncomment the following line
in s375.ini:

    attach en tap:tap42bsd

Restart the simulator.

The reconstructed system image uses the following guest
network configuration:

    Hostname: symmetrix
    IPv4 address: 192.168.242.2

The guest address is stored in /etc/netaddr.

From Linux, the guest can be accessed using:

    telnet 192.168.242.2

    ftp 192.168.242.2

The historical FTP server uses active-mode data connections.
Passive-mode FTP is not implemented by this server.

The original BSD Ethernet trailer encapsulation is disabled
using the native ifconfig -trailers option in /etc/rc.
This is necessary for interoperability with modern hosts.

Routing to external networks is optional and depends on the
host network configuration. It is not enabled automatically
by the setup script.

## Shut down UNIX

Do not terminate the simulator while UNIX is actively writing
to the disk image.

From the UNIX console, as root, request single-user operation:

    /etc/shutdown now

After the system has entered single-user mode, use:

    cd /
    sync
    /etc/umount /dev/wd0h

Only after /usr has been successfully unmounted, halt UNIX:

    /etc/halt

If the filesystem reports that it is busy, resolve the
remaining users or processes before halting.

Wait for the guest to finish halting before exiting SIMH.
At the SIMH command prompt, use:

    exit

Never copy a working disk image while the emulator is
running with that image attached for writing.

## Recover the initial installation

If the writable system image becomes damaged, shut down
and exit the emulator first.

Preserve the damaged image for investigation if necessary,
then create a fresh writable copy of the dated image under
masters/ at images/s375-system.img.

Ensure the replacement working image is writable by the
account running the simulator.

This restores the original downloaded snapshot and discards
changes made since its installation.

## Simulator compatibility settings

The generated startup script enables S375_TEST_ADDR_SIZE=1.

This currently permits certain noncanonical address and
indirect control-transfer instruction encodings encountered
in original Symmetric software.

The compatibility behavior remains provisional pending
confirmation against original NS32016 hardware.

S375_QUIET=1 suppresses verbose emulator diagnostics during
normal operation.

These settings affect simulator behavior only. They do not
patch the historical monitor firmware or UNIX kernel.

## Preservation and attribution

The reconstructed system image is not an untouched archival
copy of an original hard disk. It is the result of recovery
and restoration of historical Symmetric software and media.

The Symmetric 375 preservation project is a collaboration
between:

- Jeremiah Bogner — https://bognersystems.com/
- Garrett S. Meiers — https://bithistory.org/

See README.md for implementation history, source provenance,
licensing, hardware validation and known limitations.
