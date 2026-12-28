#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Garrett S. Meiers
set -euo pipefail

ROM_URL=https://archive.org/download/symmetric-375-roms
DISK_URL=https://archive.org/download/symmetric-375-symmetrix-release-4

ROM_NAME=s375-monitor-1.11.bin
ROM_HASH=c32ddd6cbdbe4a65a559c555bb1d681992ef2519d2dba3f95d3a31d55a647cfa

SOURCE=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
SIM="$SOURCE/../BIN/s375"

die()
{
    echo "ERROR: $*" >&2
    exit 1
}

if [[ ${1:-} == --help || ${1:-} == -h ]]
then
    echo "Usage: $0 [installation-directory]"
    echo "Default: \$HOME/s375-runtime"
    exit 0
fi

[[ $# -le 1 ]] || die "Too many arguments."

DEST=${1:-"$HOME/s375-runtime"}

[[ -x "$SIM" ]] || die "Build the emulator first with: make s375"

[[ ! -e "$DEST" && ! -L "$DEST" ]] ||
    die "Installation directory already exists: $DEST"

if command -v sha256sum >/dev/null 2>&1
then
    hash_file()
    {
        sha256sum < "$1" | awk '{print $1}'
    }
elif command -v shasum >/dev/null 2>&1
then
    hash_file()
    {
        shasum -a 256 < "$1" | awk '{print $1}'
    }
else
    die "Install sha256sum or shasum."
fi

if command -v wget >/dev/null 2>&1
then
    download()
    {
        wget --tries=3 --timeout=60 -O "$2" "$1"
    }
elif command -v curl >/dev/null 2>&1
then
    download()
    {
        curl --fail --location --retry 3 -o "$2" "$1"
    }
else
    die "Install wget or curl."
fi

PARENT=$(dirname -- "$DEST")
mkdir -p -- "$PARENT"

STAGE=$(mktemp -d "$PARENT/.s375-install.XXXXXX")
trap 'rm -rf -- "$STAGE"' EXIT

mkdir "$STAGE/runtime" \
      "$STAGE/images" \
      "$STAGE/masters" \
      "$STAGE/transfer"

echo "=== Download original Monitor 1.11 firmware ==="

download "$ROM_URL/$ROM_NAME" \
    "$STAGE/runtime/$ROM_NAME"

[[ $(wc -c < "$STAGE/runtime/$ROM_NAME") -eq 8192 ]] ||
    die "Incorrect firmware image size."

[[ $(hash_file "$STAGE/runtime/$ROM_NAME") == "$ROM_HASH" ]] ||
    die "Firmware checksum mismatch."

echo "Firmware verification: PASS"

echo
echo "=== Discover latest SYMMETRIX system image ==="

download "$DISK_URL/latest.sha256" \
    "$STAGE/masters/latest.sha256"

MANIFEST=$(cat "$STAGE/masters/latest.sha256")
PATTERN='^([a-fA-F0-9]{64})[[:blank:]]+(s375-system-[0-9]{8}\.img)$'

[[ "$MANIFEST" =~ $PATTERN ]] ||
    die "Invalid latest-release manifest."

IMAGE_HASH=${BASH_REMATCH[1]}
IMAGE_NAME=${BASH_REMATCH[2]}

echo "Latest image: $IMAGE_NAME"
echo "SHA-256:      $IMAGE_HASH"

echo
echo "=== Download system image ==="

download "$DISK_URL/$IMAGE_NAME" \
    "$STAGE/masters/$IMAGE_NAME"

[[ $(wc -c < "$STAGE/masters/$IMAGE_NAME") -eq 75497472 ]] ||
    die "Incorrect system image size."

[[ $(hash_file "$STAGE/masters/$IMAGE_NAME") == "$IMAGE_HASH" ]] ||
    die "System image checksum mismatch."

echo "System image verification: PASS"

echo
echo "=== Create writable working disk ==="

cp "$STAGE/masters/$IMAGE_NAME" \
   "$STAGE/images/s375-system.img"

chmod 444 "$STAGE/masters/$IMAGE_NAME"
chmod 444 "$STAGE/runtime/$ROM_NAME"
chmod 644 "$STAGE/images/s375-system.img"

echo
echo "=== Install emulator and configuration ==="

cp "$SIM" "$STAGE/runtime/s375"
chmod 755 "$STAGE/runtime/s375"

cp "$SOURCE/s375.ini.example" "$STAGE/s375.ini"

cat > "$STAGE/start-s375.sh" <<'START'
#!/usr/bin/env bash
set -e

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"

unset S375_TEST_CLOCK_STEPS
unset S375_LEGACY_SOFTNET

export S375_TEST_ADDR_SIZE=1
export S375_QUIET=1

exec ./runtime/s375 -q s375.ini
START

chmod 755 "$STAGE/start-s375.sh"

echo
echo "=== Finalize installation ==="

mkdir -- "$DEST"

mv "$STAGE/runtime" \
   "$STAGE/images" \
   "$STAGE/masters" \
   "$STAGE/transfer" \
   "$STAGE/s375.ini" \
   "$STAGE/start-s375.sh" \
   "$DEST/"

echo
echo "=== INSTALLATION COMPLETE ==="
echo "Installation: $DEST"
echo "System image: $IMAGE_NAME"
echo
echo "Start the emulator:"
printf '  %q\n' "$DEST/start-s375.sh"
echo
echo "Auxiliary serial terminals:"
echo "  telnet localhost 3751"
echo "  telnet localhost 3752"
echo "  telnet localhost 3753"
