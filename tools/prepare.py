#!/usr/bin/env python3
"""Prepare desktop or Dreamcast data from a single-BIN Windows CD image."""

import argparse
import hashlib
import mmap
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
DISC = BUILD / "disc"
DATA = DISC / "Stcc/Data"
SECTOR = 2352
BLOCK = 2048
SYNC = b"\x00" + b"\xff" * 10 + b"\x00"


def parse_cue(cue):
    """Return the BIN path and each track's INDEX 01 sector."""
    source = None
    starts = []
    for line in cue.read_text(encoding="utf-8-sig").splitlines():
        line = line.strip()
        if not line or line.upper().startswith("REM "):
            continue
        match = re.fullmatch(r'FILE\s+"([^"]+)"\s+BINARY', line, re.I)
        if match and not source and not starts:
            name = match[1]
            if Path(name).name != name or "\\" in name:
                raise ValueError("The BIN must be next to the CUE")
            source = cue.parent / name
            continue
        match = re.fullmatch(r"TRACK\s+(\d+)\s+(\S+)", line, re.I)
        if match and source:
            expected = "AUDIO" if starts else "MODE2/2352"
            if int(match[1]) != len(starts) + 1 or match[2].upper() != expected:
                raise ValueError(f"Expected track {len(starts) + 1} in {expected} format")
            starts.append(None)
            continue
        match = re.fullmatch(r"INDEX\s+(00|01)\s+(\d+):(\d+):(\d+)", line, re.I)
        if match and starts and starts[-1] is None:
            if match[1] == "00":
                continue
            minutes, seconds, frames = map(int, match.groups()[1:])
            if seconds >= 60 or frames >= 75:
                raise ValueError(f"Invalid CD time in {line}")
            starts[-1] = (minutes * 60 + seconds) * 75 + frames
            continue
        raise ValueError(f"Unsupported CUE entry: {line}")

    if not source or len(starts) != 19 or starts[0] != 0 or None in starts:
        raise ValueError("Expected one data track and 18 audio tracks in a single BIN")
    size = source.stat().st_size
    if size % SECTOR or any(a >= b for a, b in zip(starts, starts[1:] + [size // SECTOR])):
        raise ValueError("Inconsistent BIN length or track boundaries")
    return source, starts


def music_cue(source, starts):
    """Keep the original audio in place, outside the dcload mount."""
    name = os.path.relpath(source, BUILD)
    if any(ch in name for ch in '"\r\n'):
        raise ValueError("Unsupported character in disc image path")
    lines = [f'FILE "{name}" BINARY']
    for i, sector in enumerate(starts, 1):
        minutes, rem = divmod(sector, 60 * 75)
        seconds, frames = divmod(rem, 75)
        mode = "MODE2/2352" if i == 1 else "AUDIO"
        lines.append(f"  TRACK {i:02d} {mode}")
        lines.append(f"    INDEX 01 {minutes:02d}:{seconds:02d}:{frames:02d}")
    return "\n".join(lines) + "\n"


def both_endian(data, offset, size):
    little = int.from_bytes(data[offset : offset + size], "little")
    big = int.from_bytes(data[offset + size : offset + size * 2], "big")
    if little != big:
        raise ValueError("ISO9660 little/big endian fields disagree")
    return little


class Disc:
    def __init__(self, raw, data_end):
        self.raw = raw
        self.data_end = data_end
        self.volume_blocks = data_end

    def block(self, lba):
        if not 0 <= lba < min(self.data_end, self.volume_blocks):
            raise ValueError(f"Data LBA out of bounds: {lba}")
        start = lba * SECTOR
        sector = self.raw[start : start + SECTOR]
        if sector[:12] != SYNC or sector[15] != 2:
            raise ValueError(f"Not a Mode 2 sector at LBA {lba}")
        if sector[16:20] != sector[20:24] or sector[18] & 0x20:
            raise ValueError(f"Not a Mode 2 Form 1 sector at LBA {lba}")
        return sector[24 : 24 + BLOCK]

    def read(self, lba, size):
        return b"".join(self.block(i) for i in range(lba, lba + (size + BLOCK - 1) // BLOCK))[:size]

    def record(self, data):
        if len(data) < 34 or data[0] != len(data):
            raise ValueError("Malformed ISO9660 directory record")
        if data[1] or data[26] or data[27] or data[25] & 0x80:
            raise ValueError("Extended, interleaved, or multi-extent records unsupported")
        if both_endian(data, 28, 2) != 1:
            raise ValueError("Unexpected volume sequence")
        name = data[33 : 33 + data[32]]
        if len(name) != data[32]:
            raise ValueError("Truncated ISO9660 identifier")
        return both_endian(data, 2, 4), both_endian(data, 10, 4), data[25], name

    def files(self, lba, size, parent="", seen=None):
        if seen is None:
            seen = set()
        if lba in seen:
            raise ValueError("Cyclic or duplicate directory extent")
        seen.add(lba)
        data, offset = self.read(lba, size), 0
        while offset < len(data):
            length = data[offset]
            if not length:
                offset = (offset // BLOCK + 1) * BLOCK
                continue
            if offset % BLOCK + length > BLOCK:
                raise ValueError("Directory record crosses a sector boundary")
            extent, count, flags, name = self.record(data[offset : offset + length])
            offset += length
            if name in (b"\x00", b"\x01"):
                continue
            name = name.decode("ascii")
            name = re.sub(r";1$", "", name)
            if name in ("", ".", "..") or any(c in name for c in "/\\:\x00"):
                raise ValueError("Unsafe ISO9660 path component")
            path = parent + name
            if flags & 2:
                yield from self.files(extent, count, path + "/", seen)
            else:
                yield {"path": path, "lba": extent, "size": count}


def embedded_tables(exe):
    """Read only the record and pose data from the Windows disc executable."""
    # File offsets in the Windows release. Check the actual tables before
    # using them so that unrelated changes to the executable are harmless.
    records = exe[0xA5204:0xA5204 + 1200] + exe[0xA5844:0xA5844 + 9040]
    poses = exe[0x9CB80:0x9CB80 + 150 * 8 * 12]
    records_hash = "84ac6919cd517dad2d52e0a093bcc8b7ed15fbfe22876c427f866c040a754515"
    poses_hash = "32bdf5288d440e4f6a5a8ade20c19580c878a273dfc647edd866ceb1cefc6b15"
    if (
        hashlib.sha256(records).hexdigest() != records_hash
        or hashlib.sha256(poses).hexdigest() != poses_hash
    ):
        raise ValueError("Unsupported Windows disc revision (record or animation data differs)")

    # The results scene displays every other frame and holds frame 149.
    # Only X, Z and yaw vary across the eight moving parts.
    animation = bytearray()
    for frame in [*range(0, 150, 2), 149]:
        for part in range(8):
            offset = (frame * 8 + part) * 12
            x, _, z, _, yaw, _ = struct.unpack_from("<6h", poses, offset)
            animation.extend(struct.pack("<3h", x, z, yaw))
    return {"RECORDS.BIN": records, "RETURN.BIN": animation}


def extract_data(raw, end):
    disc = Disc(raw, end)
    pvd = disc.block(16)
    if pvd[:7] != b"\x01CD001\x01" or both_endian(pvd, 128, 2) != BLOCK:
        raise ValueError("Expected an ISO9660 data track")
    disc.volume_blocks = both_endian(pvd, 80, 4)
    if disc.volume_blocks > end:
        raise ValueError("ISO volume extends beyond the data track")
    root, size, _, _ = disc.record(pvd[156:156 + pvd[156]])
    files = {}
    for entry in disc.files(root, size):
        name = entry["path"]
        if name in files:
            raise ValueError(f"Duplicate disc file: {name}")
        files[name] = entry["lba"], entry["size"]
    if "Stcc/STCC.EXE" not in files or "Stcc/PAUSE_BG.BMP" not in files:
        raise ValueError("Missing Windows game files on the data track")

    tables = embedded_tables(disc.read(*files["Stcc/STCC.EXE"]))
    for name, location in files.items():
        if name != "Stcc/PAUSE_BG.BMP" and not name.startswith(
            ("Stcc/Data/", "HELP/English/", "HELP/Japanese/")
        ):
            continue
        destination = DISC / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(disc.read(*location))
    for name, data in tables.items():
        (DATA / "Bin" / name).write_bytes(data)


def convert_music(raw, starts):
    """Convert the CD audio directly, without intermediate WAV or ISO files."""
    output = DATA / "DC/Music"
    output.mkdir(parents=True, exist_ok=True)
    for track, start in enumerate(starts[1:], 2):
        end = starts[track] if track < len(starts) else len(raw) // SECTOR
        path = output / f"track{track:02d}.pcm"
        print(f"Converting {path.name}", flush=True)
        subprocess.run(
            ["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", "44100",
             "-ac", "2", "-i", "pipe:0", "-ar", "22050", "-f", "s8", path],
            input=memoryview(raw)[start * SECTOR:end * SECTOR], check=True,
        )


def build_textures(work):
    from dreamcast.pack_model_textures import build_bank

    # Compile the same model readers the game uses, with the host C compiler.
    tool = work / "extract"
    subprocess.run(
        [os.getenv("HOST_CC", "cc"), "-std=gnu11", "-O2", "-Isrc",
         "tools/dreamcast/extract_model_textures.c", "src/game/model_catalog.c",
         "src/game/model_files.c", "src/game/file_path.c", "src/game/model_convert.c",
         "src/game/model_resource.c", "-o", tool],
        cwd=ROOT, check=True,
    )

    def extract(scene):
        folder = work / scene
        folder.mkdir()
        files = subprocess.check_output([tool, DATA / "Bin", folder, scene], text=True)
        return [folder / name for name in files.splitlines()]

    shared = extract("shared")
    output = DATA / "DC"
    output.mkdir(parents=True, exist_ok=True)
    for scene in subprocess.check_output([tool, "--list"], text=True).splitlines():
        print(f"Packing {scene}", flush=True)
        (output / f"{scene}.sttb").write_bytes(build_bank(extract(scene) + shared))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cue", type=Path, nargs="?", default=Path("SegaTCC.cue"))
    parser.add_argument(
        "--dreamcast", action="store_true", help="also prepare PowerVR textures and AICA music"
    )
    args = parser.parse_args()
    if args.dreamcast and not shutil.which("ffmpeg"):
        parser.error("Dreamcast music needs ffmpeg on PATH")

    source, starts = parse_cue(args.cue.resolve())
    cue = music_cue(source, starts)
    print("Extracting game files", flush=True)
    with source.open("rb") as file, mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        extract_data(raw, starts[1])
        (BUILD / "music.cue").write_text(cue, encoding="utf-8")
        if args.dreamcast:
            convert_music(raw, starts)

    if args.dreamcast:
        with tempfile.TemporaryDirectory(dir=BUILD) as work:
            build_textures(Path(work))
    print(f"Game data ready in {DISC}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, struct.error, subprocess.CalledProcessError) as error:
        sys.exit(f"Data preparation failed: {error}")
