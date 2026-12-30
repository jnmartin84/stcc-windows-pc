"""Build one lossless, PVR-ready STCC model texture bank from STXI owners."""

from __future__ import annotations

import dataclasses
import struct
import zlib
from pathlib import Path

# Measured free texture bytes after 640x480 PVR setup with four OPB
# overflow sets. A bank is a catalog. Only active images need residency.
DEFAULT_TEXTURE_BUDGET = 4_944_640

HEADER_BYTES = 64
RESOURCE_BYTES = 16
DESCRIPTOR_BYTES = 16
IMAGE_BYTES = 16
ALIGNMENT = 32
FORMAT_ARGB1555 = 0
FORMAT_PAL4 = 1
BIN_COLORS = 16
PALETTE_COUNT = 64
FLAG_TRANSPARENT = 1


class PackageError(ValueError):
    pass


def align(value: int) -> int:
    return (value + ALIGNMENT - 1) & ~(ALIGNMENT - 1)


def padded_dimension(value: int) -> int:
    result = 8
    while result < value:
        result *= 2
    if result > 1024:
        raise PackageError(f"dimension {value} exceeds the PVR limit")
    return result


def rgb565_to_argb1555(value: int) -> int:
    return 0x8000 | (value & 0xF800) >> 1 | (value & 0x07C0) >> 1 | value & 0x001F


def twiddle_bits(value: int) -> int:
    result = 0
    bit = 0
    while value >> bit:
        result |= (value >> bit & 1) << (bit * 2)
        bit += 1
    return result


def twiddle(pixels: list[int], width: int, height: int) -> list[int]:
    block = min(width, height)
    mask = block - 1
    table = [twiddle_bits(value) for value in range(block)]
    output = [0] * (width * height)
    for y in range(height):
        for x in range(width):
            destination = (
                table[y & mask] | table[x & mask] << 1
            ) + (x // block + y // block) * block * block
            output[destination] = pixels[y * width + x]
    return output


def untwiddle(pixels: list[int], width: int, height: int) -> list[int]:
    block = min(width, height)
    mask = block - 1
    table = [twiddle_bits(value) for value in range(block)]
    output = [0] * (width * height)
    for y in range(height):
        for x in range(width):
            source = (
                table[y & mask] | table[x & mask] << 1
            ) + (x // block + y // block) * block * block
            output[y * width + x] = pixels[source]
    return output


def twiddle_pal4(indices: list[int], width: int, height: int) -> bytes:
    """Match KallistiOS pvr_txr_load_ex(..., PVR_TXRLOAD_4BPP)."""
    block = min(width, height)
    mask = block - 1
    table = [twiddle_bits(value) for value in range(block)]
    output = bytearray(width * height // 2)
    for y in range(0, height, 2):
        for x in range(0, width, 2):
            destination = (
                table[(y & mask) // 2] | table[(x & mask) // 2] << 1
            ) + (x // block + y // block) * block * block // 4
            word = (
                indices[y * width + x]
                | indices[(y + 1) * width + x] << 4
                | indices[y * width + x + 1] << 8
                | indices[(y + 1) * width + x + 1] << 12
            )
            struct.pack_into("<H", output, destination * 2, word)
    return bytes(output)


def untwiddle_pal4(data: bytes, width: int, height: int) -> list[int]:
    block = min(width, height)
    mask = block - 1
    table = [twiddle_bits(value) for value in range(block)]
    output = [0] * (width * height)
    for y in range(0, height, 2):
        for x in range(0, width, 2):
            source = (
                table[(y & mask) // 2] | table[(x & mask) // 2] << 1
            ) + (x // block + y // block) * block * block // 4
            word = struct.unpack_from("<H", data, source * 2)[0]
            output[y * width + x] = word & 15
            output[(y + 1) * width + x] = word >> 4 & 15
            output[y * width + x + 1] = word >> 8 & 15
            output[(y + 1) * width + x + 1] = word >> 12 & 15
    return output


@dataclasses.dataclass(frozen=True)
class Descriptor:
    source_offset: int
    width: int
    height: int
    keyed: bool
    indices: bytes
    palette: tuple[int, ...]


@dataclasses.dataclass
class Image:
    width: int
    height: int
    padded_width: int
    padded_height: int
    pixels: list[int]
    colors: frozenset[int]
    transparent: bool

    @property
    def area(self) -> int:
        return self.padded_width * self.padded_height

    @property
    def sort_key(self):
        return -self.area, sorted(self.colors)


def read_intermediate(path: Path) -> tuple[int, list[Descriptor]]:
    data = path.read_bytes()
    if len(data) < 32 or data[:4] != b"STXI":
        raise PackageError(f"{path}: not an STXI file")
    version, header = struct.unpack_from("<2H", data, 4)
    total, owner, count, descriptor_offset, payload_offset, crc = struct.unpack_from(
        "<6I", data, 8
    )
    if version != 1 or header != 32 or total != len(data):
        raise PackageError(f"{path}: unsupported or inconsistent header")
    if zlib.crc32(data[header:]) & 0xFFFFFFFF != crc:
        raise PackageError(f"{path}: CRC mismatch")
    if descriptor_offset != header or payload_offset < descriptor_offset + count * 64:
        raise PackageError(f"{path}: invalid table offsets")
    descriptors = []
    for index in range(count):
        at = descriptor_offset + index * 64
        source, width, height, keyed = struct.unpack_from("<I3H", data, at)
        pixels_at, pixels_size = struct.unpack_from("<2I", data, at + 12)
        palette = struct.unpack_from("<16H", data, at + 20)
        if (
            not width
            or not height
            or width > 1024
            or height > 1024
            or pixels_size != (width * height + 1) // 2
            or pixels_at < payload_offset
            or pixels_at + pixels_size > len(data)
        ):
            raise PackageError(f"{path}: descriptor {index} is invalid")
        descriptors.append(
            Descriptor(
                source,
                width,
                height,
                bool(keyed),
                data[pixels_at : pixels_at + pixels_size],
                palette,
            )
        )
    return owner, descriptors


def source_image(descriptor: Descriptor) -> Image:
    width = padded_dimension(descriptor.width)
    height = padded_dimension(descriptor.height)
    palette = [rgb565_to_argb1555(value) for value in descriptor.palette]
    palette[0] = 0
    source = []
    for value in descriptor.indices:
        source.extend((palette[value >> 4], palette[value & 15]))
    source = source[: descriptor.width * descriptor.height]
    if len(source) != descriptor.width * descriptor.height:
        raise PackageError("packed model texture is short")
    padded = [0] * (width * height)
    for y in range(height):
        source_row = min(y, descriptor.height - 1) * descriptor.width
        for x in range(width):
            padded[y * width + x] = source[source_row + min(x, descriptor.width - 1)]
    colors = frozenset(padded)
    return Image(
        descriptor.width,
        descriptor.height,
        width,
        height,
        padded,
        colors,
        0 in colors,
    )


class Layout:
    def __init__(self, image_count: int):
        self.bins: list[list[int]] = [[] for _ in range(PALETTE_COUNT)]
        self.formats = [FORMAT_ARGB1555] * image_count
        self.selects = [0] * image_count


def best_bin(bins: list[list[int]], colors: frozenset[int]) -> int | None:
    best = None
    for index, entries in enumerate(bins):
        needed = len(colors.difference(entries))
        if len(entries) + needed <= BIN_COLORS:
            if best is None or (needed, index) < best:
                best = needed, index
    return None if best is None else best[1]


def assign_palettes(images: list[Image]) -> Layout:
    layout = Layout(len(images))
    for index in sorted(range(len(images)), key=lambda value: images[value].sort_key):
        colors = images[index].colors
        chosen = best_bin(layout.bins, colors)
        if chosen is None:
            continue
        entries = layout.bins[chosen]
        entries.extend(sorted(colors.difference(entries)))
        layout.formats[index] = FORMAT_PAL4
        layout.selects[index] = chosen
    return layout


def encode_image(image: Image, layout: Layout, index: int) -> bytes:
    format_ = layout.formats[index]
    select = layout.selects[index]
    if format_ == FORMAT_ARGB1555:
        pixels = twiddle(image.pixels, image.padded_width, image.padded_height)
        return struct.pack(f"<{len(pixels)}H", *pixels)
    if format_ == FORMAT_PAL4:
        lookup = {color: slot for slot, color in enumerate(layout.bins[select])}
        indices = [lookup[color] for color in image.pixels]
        return twiddle_pal4(indices, image.padded_width, image.padded_height)
    raise PackageError(f"unknown texture format {format_}")


def decode_image(
    data: bytes,
    format_: int,
    select: int,
    palette: list[int],
    width: int,
    height: int,
) -> list[int]:
    if format_ == FORMAT_ARGB1555:
        pixels = list(struct.unpack(f"<{len(data) // 2}H", data))
        return untwiddle(pixels, width, height)
    if format_ == FORMAT_PAL4:
        base = select * 16
        indices = untwiddle_pal4(data, width, height)
        return [palette[base + value] for value in indices]
    raise PackageError(f"unknown texture format {format_}")


def build_bank(inputs: list[Path]) -> bytes:
    resources = []
    descriptors: list[Descriptor] = []
    owners = set()
    for path in inputs:
        owner, current = read_intermediate(path)
        if owner in owners:
            raise PackageError(f"duplicate owner id {owner}")
        owners.add(owner)
        resources.append((owner, len(descriptors), len(current)))
        descriptors.extend(current)

    images: list[Image] = []
    image_lookup = {}
    descriptor_images = []
    for descriptor in descriptors:
        image = source_image(descriptor)
        key = (
            image.width,
            image.height,
            tuple(image.pixels),
        )
        if key not in image_lookup:
            image_lookup[key] = len(images)
            images.append(image)
        descriptor_images.append(image_lookup[key])
    if len(resources) > 0xFFFF or len(images) > 0xFFFF:
        raise PackageError("package table count exceeds 16 bits")
    # A PAL8 selector aliases the same palette RAM as sixteen PAL4 selectors.
    # Keep the two domains separate: textures that cannot share one of the 64
    # PAL4 banks use direct ARGB1555 instead of borrowing an overlapping PAL8
    # bank. The small VRAM increase removes palette-bank coupling at runtime.
    layout = assign_palettes(images)
    last_bin = max((index for index, entries in enumerate(layout.bins) if entries), default=-1)
    palette = []
    for entries in layout.bins[: last_bin + 1]:
        palette += entries + [0] * (16 - len(entries))

    resource_offset = align(HEADER_BYTES)
    descriptor_offset = align(resource_offset + len(resources) * RESOURCE_BYTES)
    image_offset = align(descriptor_offset + len(descriptors) * DESCRIPTOR_BYTES)
    palette_offset = align(image_offset + len(images) * IMAGE_BYTES)
    data_offset = align(palette_offset + len(palette) * 2)
    payload = bytearray()
    image_records = []
    for index, image in enumerate(images):
        encoded = encode_image(image, layout, index)
        if decode_image(
            encoded,
            layout.formats[index],
            layout.selects[index],
            palette,
            image.padded_width,
            image.padded_height,
        ) != image.pixels:
            raise PackageError(f"image {index} does not round trip")
        image_records.append(
            struct.pack(
                "<2I4H",
                data_offset + len(payload),
                len(encoded),
                image.padded_width,
                image.padded_height,
                layout.formats[index],
                layout.selects[index],
            )
        )
        payload += encoded
        payload += bytes(align(len(payload)) - len(payload))
    if len(payload) > DEFAULT_TEXTURE_BUDGET:
        raise PackageError(
            f"PVR payload {len(payload)} exceeds texture budget {DEFAULT_TEXTURE_BUDGET}"
        )

    body = bytearray(bytes(resource_offset - HEADER_BYTES))
    for owner, first, count in resources:
        body += struct.pack("<4I", owner, first, count, 0)
    body += bytes(descriptor_offset - HEADER_BYTES - len(body))
    for descriptor, image_index in zip(descriptors, descriptor_images):
        body += struct.pack(
            "<I4HI",
            descriptor.source_offset,
            image_index,
            descriptor.width,
            descriptor.height,
            FLAG_TRANSPARENT if images[image_index].transparent else 0,
            0,
        )
    body += bytes(image_offset - HEADER_BYTES - len(body))
    body += b"".join(image_records)
    body += bytes(palette_offset - HEADER_BYTES - len(body))
    body += struct.pack(f"<{len(palette)}H", *palette)
    body += bytes(data_offset - HEADER_BYTES - len(body))
    body += payload
    total = HEADER_BYTES + len(body)
    header = bytearray(HEADER_BYTES)
    struct.pack_into(
        "<4s2HI2H7I2H2I",
        header,
        0,
        b"STTB",
        1,
        HEADER_BYTES,
        total,
        len(resources),
        len(images),
        len(descriptors),
        resource_offset,
        descriptor_offset,
        image_offset,
        palette_offset,
        data_offset,
        len(payload),
        len(palette),
        0,
        zlib.crc32(body) & 0xFFFFFFFF,
        0,
    )
    return bytes(header) + bytes(body)
