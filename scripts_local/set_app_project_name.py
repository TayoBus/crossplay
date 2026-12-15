# Copyright (c) 2026 Rezha Julio
# SPDX-License-Identifier: MIT
#
# Sets esp_app_desc.project_name in the built firmware.bin to "Crossplay".
#
# The Sticky envs link the prebuilt pioarduino core, whose esp_app_desc was
# compiled by the Arduino lib-builder scaffold, so the descriptor says
# "arduino-lib-builder". That string is what a dual-boot neighbour reads to
# name this firmware: Muse's Switch firmware menu showed it verbatim, and
# the foreign-slot guard compares it against the running image's name.
# Rebuilding the core via custom_sdkconfig just to rename the scaffold
# project would change far more than the name, so patch the descriptor in
# the finished image instead and recompute the image checksum and the
# appended SHA-256, exactly as esptool elf2image would have written them.
# Any format surprise fails the build rather than shipping a bad image.
#
# Wired only into [sticky_common]; other boards keep their descriptor.

import hashlib
import struct
import sys

PROJECT_NAME = b"Crossplay"
IMAGE_MAGIC = 0xE9
DESC_MAGIC = 0xABCD5432
DESC_OFFSET = 0x20
# esp_app_desc_t: magic(4) secure_version(4) reserv1(8) version[32],
# then project_name[32].
PROJECT_NAME_OFFSET = DESC_OFFSET + 48
PROJECT_NAME_SIZE = 32
HEADER_SIZE = 24
HASH_APPENDED_OFFSET = 23


def patch_image(data):
    if len(data) < PROJECT_NAME_OFFSET + PROJECT_NAME_SIZE or data[0] != IMAGE_MAGIC:
        raise ValueError("not an ESP32 app image")
    desc_magic = struct.unpack_from("<I", data, DESC_OFFSET)[0]
    if desc_magic != DESC_MAGIC:
        raise ValueError("esp_app_desc magic not found at 0x20")

    data = bytearray(data)
    field = PROJECT_NAME + b"\0" * (PROJECT_NAME_SIZE - len(PROJECT_NAME))
    data[PROJECT_NAME_OFFSET : PROJECT_NAME_OFFSET + PROJECT_NAME_SIZE] = field

    # Walk the segments to find the checksum byte: XOR of all segment data
    # seeded with 0xEF, stored after the last segment padded so the
    # checksum lands on the final byte of a 16-byte block.
    offset = HEADER_SIZE
    checksum = 0xEF
    for _ in range(data[1]):
        _addr, size = struct.unpack_from("<II", data, offset)
        offset += 8
        for byte in data[offset : offset + size]:
            checksum ^= byte
        offset += size
    checksum_at = offset + ((16 - 1 - (offset % 16)) % 16)
    if checksum_at >= len(data):
        raise ValueError("image ends before its checksum byte")
    data[checksum_at] = checksum

    if data[HASH_APPENDED_OFFSET]:
        digest_at = checksum_at + 1
        if len(data) != digest_at + 32:
            raise ValueError("hash_appended set but no trailing SHA-256")
        data[digest_at:] = hashlib.sha256(bytes(data[:digest_at])).digest()
    elif len(data) != checksum_at + 1:
        raise ValueError("unexpected trailing bytes after checksum")
    return bytes(data)


if "--self-test" in sys.argv:
    # Minimal synthetic image: one segment holding the descriptor.
    segment = bytearray(0x100)
    struct.pack_into("<I", segment, DESC_OFFSET - HEADER_SIZE - 8, DESC_MAGIC)
    image = bytearray(HEADER_SIZE)
    image[0] = IMAGE_MAGIC
    image[1] = 1
    image[HASH_APPENDED_OFFSET] = 1
    image += struct.pack("<II", 0x3C000020, len(segment)) + segment
    pad = (16 - 1 - (len(image) % 16)) % 16
    image += b"\0" * pad + b"\0" + b"\0" * 32
    patched = patch_image(bytes(image))
    name = patched[PROJECT_NAME_OFFSET : PROJECT_NAME_OFFSET + 32].split(b"\0")[0]
    assert name == PROJECT_NAME, name
    checksum = 0xEF
    for byte in patched[HEADER_SIZE + 8 : HEADER_SIZE + 8 + len(segment)]:
        checksum ^= byte
    assert patched[-33] == checksum
    assert patched[-32:] == hashlib.sha256(patched[:-32]).digest()
    print("set_app_project_name self-test ok")
    raise SystemExit(0)

Import("env")  # noqa: F821 -- injected by SCons/PlatformIO


def set_project_name(source, target, env):  # noqa: ARG001 -- SCons action signature
    path = str(target[0])
    with open(path, "rb") as fh:
        original = fh.read()
    patched = patch_image(original)
    if patched != original:
        with open(path, "wb") as fh:
            fh.write(patched)
    print("set_app_project_name: descriptor project_name = %s" % PROJECT_NAME.decode())


# After the platform's own post-action on firmware.bin, which writes the file.
env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", set_project_name)  # noqa: F821
