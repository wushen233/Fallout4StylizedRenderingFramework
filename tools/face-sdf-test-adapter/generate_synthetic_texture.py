#!/usr/bin/env python3
"""Generate a deterministic, synthetic two-channel Face SDF texture preview."""

from __future__ import annotations

import argparse
import base64
import hashlib
import json
import math
import struct
import zlib
from pathlib import Path


def _chunk(kind: bytes, payload: bytes) -> bytes:
    return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", zlib.crc32(kind + payload) & 0xFFFFFFFF)


def _png(width: int, height: int, rgb: bytes) -> bytes:
    rows = b"".join(b"\0" + rgb[y * width * 3 : (y + 1) * width * 3] for y in range(height))
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", header) + _chunk(b"IDAT", zlib.compress(rows, 9)) + _chunk(b"IEND", b"")


def _dds_rg8(width: int, height: int, pixels: bytes) -> bytes:
    # DDS_HEADER with a DX10 FourCC extension; DXGI_FORMAT_R8G8_UNORM = 49.
    flags = 0x00001007  # CAPS | HEIGHT | WIDTH | PITCH | PIXELFORMAT
    pixel_format = struct.pack("<II4sIIIII", 32, 0x4, b"DX10", 0, 0, 0, 0, 0)
    header = struct.pack("<7I", 124, flags, height, width, width * 2, 0, 0)
    header += struct.pack("<11I", *([0] * 11)) + pixel_format
    header += struct.pack("<5I", 0x1000, 0, 0, 0, 0)  # texture caps + reserved fields
    dx10 = struct.pack("<5I", 49, 3, 0, 1, 0)  # RG8_UNORM, TEXTURE2D, one array slice
    return b"DDS " + header + dx10 + pixels


def generate(output: Path, size: int = 256) -> None:
    output.mkdir(parents=True, exist_ok=True)
    channels = bytearray()
    preview_width, preview_height = size * 2, size
    preview = bytearray(preview_width * preview_height * 3)
    for y in range(size):
        v = (y + 0.5) / size
        row = bytearray()
        for x in range(size):
            u = (x + 0.5) / size
            wave = 0.16 * math.sin((v - 0.5) * math.pi * 1.5)
            right_boundary = 0.5 + wave
            left_boundary = 0.5 - wave
            red = round(max(0.0, min(1.0, 0.5 + (u - right_boundary) * 1.5)) * 255)
            green = round(max(0.0, min(1.0, 0.5 + (left_boundary - u) * 1.5)) * 255)
            row.extend((red, green))
            for channel_index, value in enumerate((red, green)):
                px = channel_index * size + x
                offset = (y * preview_width + px) * 3
                preview[offset : offset + 3] = bytes((value, value, value))
        channels.extend(row)

    dds_path = output / "Data" / "Textures" / "F4SRF" / "FaceSdfSynthetic-RG8-TEST-ONLY.dds"
    png_path = output / "FaceSdfSynthetic-Channels.png"
    svg_path = output / "FaceSdfSynthetic-Channels.svg"
    dds_path.parent.mkdir(parents=True, exist_ok=True)
    dds_path.write_bytes(_dds_rg8(size, size, bytes(channels)))
    png_path.write_bytes(_png(preview_width, preview_height, bytes(preview)))
    encoded = base64.b64encode(png_path.read_bytes()).decode("ascii")
    svg_path.write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{preview_width}" height="{size + 34}" viewBox="0 0 {preview_width} {size + 34}">'
        f'<text x="8" y="22" font-family="sans-serif" font-size="16">R: right-light field</text>'
        f'<text x="{size + 8}" y="22" font-family="sans-serif" font-size="16">G: left-light field</text>'
        f'<image x="0" y="34" width="{preview_width}" height="{size}" href="data:image/png;base64,{encoded}"/>'
        f'<path d="M {size} 34 V {size + 34}" stroke="#ff00ff" stroke-width="1"/></svg>',
        encoding="utf-8",
    )
    manifest = {
        "status": "synthetic_test_only_not_installable_without_verified_profile",
        "texture": "Data\\Textures\\F4SRF\\FaceSdfSynthetic-RG8-TEST-ONLY.dds",
        "format": "DXGI_FORMAT_R8G8_UNORM",
        "width": size,
        "height": size,
        "array_size": 1,
        "sha256": hashlib.sha256(dds_path.read_bytes()).hexdigest(),
        "preview_png_sha256": hashlib.sha256(png_path.read_bytes()).hexdigest(),
        "preview_svg_sha256": hashlib.sha256(svg_path.read_bytes()).hexdigest(),
        "missing_adapter_facts": ["Shinano Race plugin Local FormID", "runtime Face Shape selector", "author-verified UV-to-face mapping", "author-approved model-space basis"],
    }
    (output / "adapter-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--size", type=int, default=256)
    args = parser.parse_args()
    if args.size < 16 or args.size > 2048:
        parser.error("size must be between 16 and 2048")
    generate(args.output, args.size)


if __name__ == "__main__":
    main()
