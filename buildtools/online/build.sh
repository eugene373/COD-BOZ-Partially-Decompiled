#!/bin/sh
# Compiles patches.c to patches.bin. Needs clang, ld.lld and llvm-objcopy: set LLVM_BIN to their
# folder, such as toolchains/llvm/prebuilt/<host>/bin in the Android NDK, or add them to PATH.
set -eu
cd "$(dirname "$0")"

llvm="${LLVM_BIN:+$LLVM_BIN/}"
work="$(mktemp -d)"
trap 'rm -r "$work"' EXIT

"${llvm}clang" --target=armv7a-linux-androideabi21 -mthumb -mfloat-abi=soft -Os -std=c11 \
    -Wall -Wextra -Werror -ffreestanding -fno-builtin -fPIC -fno-unwind-tables \
    -fno-asynchronous-unwind-tables -fno-stack-protector -c patches.c -o "$work/patches.o"

# The game can be loaded at any address, so the code must not depend on it.
for base in 0x4a000000 0x5b000000; do
    "${llvm}ld.lld" --defsym=BASE=$base -e PATCHES -T patches.ld "$work/patches.o" -o "$work/$base.elf"
    "${llvm}llvm-objcopy" -O binary -j .text "$work/$base.elf" "$work/$base.bin"
done
cmp "$work/0x4a000000.bin" "$work/0x5b000000.bin"

cat "$work/0x4a000000.bin" > patches.bin
[ -z "${KEEP_ELF:-}" ] || cat "$work/0x4a000000.elf" > "$KEEP_ELF"
echo "patches.bin: $(wc -c < patches.bin | tr -d ' ') bytes"
