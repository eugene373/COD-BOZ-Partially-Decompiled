#!/usr/bin/env python3
"""Make online play in boz.s3e compatible with the iOS release.

Usage:
    python buildtools/online/patch_boz.py FILE [FILE ...]

Changes each boz.s3e, or decompressed.s3e of boz_s3e_tool.py, in place. The size and all offsets
stay the same, and a file that is already patched gets the current version. This changes the signed
content, so the engine needs the signature check disabled, as for edited config files.

1. Hooks into the game code call the functions of patches.c, which describes what they do. They are
   in patches.bin and go into unused space of the game code.
2. In Dead Ops Arcade, each Android device announces the items that its own player picks up, but an
   iPhone expects the host to do it. The host now announces them for every player. Only the first
   announcement of an item counts.
3. The game uploads usage statistics once after login, as event type 2. Send the platform and
   ONLINE_REVISION in the type instead, so that the server at boz-online.xubi.org can tell which
   version a player uses. Nothing else reads it.
"""
import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from boz_s3e_tool import S3E_MAGIC, compress_s3e, decompress_s3e  # noqa: E402

# Increase (up to 63) when the online behavior changes for other players.
ONLINE_REVISION = 1
ONLINE_PLATFORM_ANDROID = 3

IMAGE_BASE = 0x4A000000
H_CODE_OFF = 0x14
H_CODE_SIZE = 0x18
CODE_SIZE = 0x41D970  # 1.0.11

# Keep in sync with patches.ld.
PATCHES = 0x3DA100
PATCHES_END = 0x3DC000

# Order of the entry points in patches.c.
(
    SET_HOST_ADDRESS,
    SERIALIZE_ENDPOINT,
    DESERIALIZE_ROOM,
    ROOMS_LISTED,
    SERIALIZE_VOICE_EVENT,
    READ_UINT_VECTOR,
    READ_BOOL_VECTOR,
) = (PATCHES + 4 * i for i in range(7))


def jump(source: int, target: int) -> bytes:
    """Thumb-2 B.W"""
    offset = target - (source + 4)
    assert offset % 2 == 0 and -(1 << 24) <= offset < 1 << 24
    s = offset >> 24 & 1
    j1 = (offset >> 23 & 1) ^ s ^ 1
    j2 = (offset >> 22 & 1) ^ s ^ 1
    return struct.pack(
        '<HH',
        0xF000 | s << 10 | offset >> 12 & 0x3FF,
        0x9000 | j1 << 13 | j2 << 11 | offset >> 1 & 0x7FF,
    )


def function(offset: int) -> bytes:
    """Address of a Thumb function. The engine relocates those in virtual function tables."""
    return struct.pack('<I', IMAGE_BASE + offset + 1)


assert 1 <= ONLINE_REVISION <= 63
STATISTICS_TYPE = 0x1B5CC8

# Offset in the game code, original bytes, new bytes.
HOOKS = [
    (0x010A64, bytes.fromhex('38b50546'), jump(0x010A64, SET_HOST_ADDRESS)),
    (0x0CDEDC, bytes.fromhex('90f82030'), jump(0x0CDEDC, SERIALIZE_ENDPOINT)),
    (0x3DEB78, function(0x01A116), function(DESERIALIZE_ROOM)),
    (0x3DEEAC, function(0x018F04), function(ROOMS_LISTED)),
    (0x3F9158, function(0x17F980), function(SERIALIZE_VOICE_EVENT)),
    (0x3F0318, function(0x0B29A4), function(READ_UINT_VECTOR)),
    (0x3F4338, function(0x0B2C28), function(READ_BOOL_VECTOR)),
    (0x15113A, bytes.fromhex('43d0'), bytes.fromhex('00bf')),  # BEQ past the host check -> NOP
    (STATISTICS_TYPE, bytes.fromhex('0223'),  # MOVS R3, #2
     bytes([ONLINE_PLATFORM_ANDROID << 6 | ONLINE_REVISION, 0x23])),
]


def patch(image: bytearray, patches: bytes) -> bool:
    """Patches a decompressed image. Returns whether it was patched before."""
    code_offset, code_size = struct.unpack_from('<II', image, H_CODE_OFF)
    if not image.startswith(S3E_MAGIC) or code_size != CODE_SIZE:
        raise ValueError('not the game code of Android 1.0.11')
    if not patches or len(patches) > PATCHES_END - PATCHES:
        raise ValueError('patches.bin has the wrong size')

    def read(offset: int, size: int) -> bytes:
        return bytes(image[code_offset + offset:code_offset + offset + size])

    def write(offset: int, data: bytes) -> None:
        image[code_offset + offset:code_offset + offset + len(data)] = data

    is_original = all(read(offset, len(old)) == old for offset, old, _ in HOOKS)
    # An older version of these patches only differs in the revision and in patches.bin.
    is_patched = all(read(offset, len(new)) == new
                     for offset, _, new in HOOKS if offset != STATISTICS_TYPE)
    if not is_original and not is_patched:
        for offset, old, _ in HOOKS:
            print(f'  {IMAGE_BASE + offset:#x}: {read(offset, len(old)).hex()}, '
                  f'expected {old.hex()}', file=sys.stderr)
        raise ValueError('the game code has other changes')
    space = PATCHES_END - PATCHES
    if is_original and any(read(PATCHES, space)):
        raise ValueError('the space for the patches is in use')

    write(PATCHES, patches.ljust(space, b'\0'))
    for offset, _, new in HOOKS:
        write(offset, new)
    return is_patched


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('files', nargs='+', type=Path, metavar='FILE')
    arguments = parser.parse_args()

    patches = (Path(__file__).resolve().parent / 'patches.bin').read_bytes()
    for path in arguments.files:
        data = path.read_bytes()
        is_compressed = not data.startswith(S3E_MAGIC)
        original = decompress_s3e(data) if is_compressed else data
        image = bytearray(original)
        try:
            was_patched = patch(image, patches)
        except ValueError as error:
            raise SystemExit(f'ERROR: {path}: {error}')
        assert len(image) == len(original)
        if image == original:
            print(f'{path}: up to date')
            continue
        result = bytes(image)
        if is_compressed:
            result = compress_s3e(result)
            assert decompress_s3e(result) == image
        path.write_bytes(result)
        print(f'{path}: {"updated" if was_patched else "patched"}')


if __name__ == '__main__':
    main()
