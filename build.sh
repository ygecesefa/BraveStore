#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
IMAGE="${OUNCE_DOCKER_IMAGE:-ounce-devkit:latest}"

docker run --rm \
  -v "$ROOT:/work" \
  -w /work \
  "$IMAGE" \
  make -j"$(nproc)" "$@"

if [ -f "$ROOT/build/bravestore.nro" ]; then
  ls -lh "$ROOT/build/bravestore.nro"
  python3 -c '
data = open("'"$ROOT/build/bravestore.nro"'", "rb").read(0x20)
assert data[0x10:0x14] == b"NRO0", f"Bad NRO magic: {data[0x10:0x14]!r}"
print("NRO0 header verified OK!")
'
fi
