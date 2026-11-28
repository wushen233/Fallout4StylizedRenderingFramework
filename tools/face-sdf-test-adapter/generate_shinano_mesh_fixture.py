#!/usr/bin/env python3
"""Bake a TEST-ONLY angle-threshold coverage DDS from the verified Shinano NIF mesh.

This is a mesh-derived fallback fixture, not the missing legacy authored SDF. It
uses the real head Shape UVs and interpolated normals to create left/right
surface-horizon thresholds, then marks only rasterized face UV texels covered.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib
import json
import math
import os
import struct
import sys
import zlib
from pathlib import Path

EXPECTED_NIF_SHA256 = "92a88b14fe9777313b58f1f0af7d2a464ec34975f6a990e033a7fa7443d17854"


def _chunk(kind: bytes, payload: bytes) -> bytes:
    return struct.pack(">I", len(payload)) + kind + payload + struct.pack(">I", zlib.crc32(kind + payload) & 0xFFFFFFFF)


def _write_png(path: Path, width: int, height: int, pixels: bytes) -> None:
    rows = b"".join(b"\0" + pixels[y * width:(y + 1) * width] for y in range(height))
    header = struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + _chunk(b"IHDR", header) + _chunk(b"IDAT", zlib.compress(rows, 6)) + _chunk(b"IEND", b""))


def _dds_rgba16(width: int, height: int, pixels: bytes) -> bytes:
    # DX10 DDS, DXGI_FORMAT_R16G16B16A16_UNORM, one 2D slice, one mip.
    flags = 0x0000100F  # CAPS | HEIGHT | WIDTH | PITCH | PIXELFORMAT
    pf = struct.pack("<II4sIIIII", 32, 0x4, b"DX10", 0, 0, 0, 0, 0)
    header = struct.pack("<7I", 124, flags, height, width, width * 8, 0, 0)
    header += struct.pack("<11I", *([0] * 11)) + pf
    header += struct.pack("<5I", 0x1000, 0, 0, 0, 0)
    dx10 = struct.pack("<5I", 11, 3, 0, 1, 0)
    return b"DDS " + header + dx10 + pixels


def _native_api(library_root: Path):
    package = library_root / "python"
    module_dir = package / "creation_lib"
    if not (module_dir / "_native.pyd").is_file():
        raise RuntimeError(f"py-creation-lib native module not found under {module_dir}")
    sys.path.insert(0, str(package))
    os.add_dll_directory(str(module_dir))
    return importlib.import_module("creation_lib._native").nif_core_native


def _position(vertex: dict, key: str) -> tuple[float, float, float]:
    value = vertex[key]
    return float(value["x"]), float(value["y"]), float(value["z"])


def _uv_to_image_pixel(u: float, v: float, size: int) -> tuple[float, float]:
    """Map NIF UV into the top-origin rows used by the game's diffuse image."""
    return u * size, v * size


def _thresholds(normal: tuple[float, float, float]) -> tuple[float, float]:
    nx, ny, _ = normal
    length = math.hypot(nx, ny)
    if length < 1.0e-6:
        return 0.5, 0.5
    nx, ny = nx / length, ny / length
    # For light=(side*sin(theta), cos(theta)), solve dot(normal, light)=0
    # on the half-circle theta in [0, pi]. The root is periodic by pi.
    # R receives character-left (negative X); G receives right (positive X).
    def threshold(side: float) -> float:
        root = math.atan2(side * nx, ny) + math.pi / 2.0
        if root < 0.0:
            root += math.pi
        elif root > math.pi:
            root -= math.pi
        return root / math.pi

    return threshold(-1.0), threshold(1.0)


def generate(nif_path: Path, output: Path, size: int, library_root: Path) -> None:
    digest = hashlib.sha256(nif_path.read_bytes()).hexdigest()
    if digest != EXPECTED_NIF_SHA256:
        raise RuntimeError(f"unexpected source NIF SHA-256: {digest}")

    api = _native_api(library_root)
    nif = api.load_nif(str(nif_path))
    matches = [block for block in nif["blocks"] if block["type_name"] == "BSSubIndexTriShape" and block["fields"].get("Name") == "head"]
    if len(matches) != 1:
        raise RuntimeError(f"expected exactly one BSSubIndexTriShape named 'head', found {len(matches)}")
    shape = matches[0]["fields"]
    vertices = shape["Vertex Data"]
    triangles = shape["Triangles"]
    if len(vertices) != 2341 or len(triangles) != 4368:
        raise RuntimeError(f"unexpected head mesh counts: {len(vertices)} vertices, {len(triangles)} triangles")

    rgba = bytearray(size * size * 8)
    covered = bytearray(size * size)
    for tri in triangles:
        indices = (int(tri["v1"]), int(tri["v2"]), int(tri["v3"]))
        source = [vertices[index] for index in indices]
        uvs = [_uv_to_image_pixel(float(v["UV"]["u"]), float(v["UV"]["v"]), size) for v in source]
        if any(not math.isfinite(c) or c < -0.01 or c > size + 0.01 for uv in uvs for c in uv):
            raise RuntimeError("NIF UV is outside the expected unit square")
        (x0, y0), (x1, y1), (x2, y2) = uvs
        denom = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
        if abs(denom) < 1.0e-8:
            continue
        min_x = max(0, math.floor(min(x0, x1, x2)))
        max_x = min(size - 1, math.ceil(max(x0, x1, x2)))
        min_y = max(0, math.floor(min(y0, y1, y2)))
        max_y = min(size - 1, math.ceil(max(y0, y1, y2)))
        normals = [_position(vertex, "Normal") for vertex in source]
        thresholds = [_thresholds(normal) for normal in normals]
        for py in range(min_y, max_y + 1):
            cy = py + 0.5
            for px in range(min_x, max_x + 1):
                cx = px + 0.5
                w0 = ((y1 - y2) * (cx - x2) + (x2 - x1) * (cy - y2)) / denom
                w1 = ((y2 - y0) * (cx - x2) + (x0 - x2) * (cy - y2)) / denom
                w2 = 1.0 - w0 - w1
                if min(w0, w1, w2) < -1.0e-6:
                    continue
                pixel = py * size + px
                if covered[pixel]:
                    continue
                nx = sum(weights * normal[0] for weights, normal in zip((w0, w1, w2), normals))
                ny = sum(weights * normal[1] for weights, normal in zip((w0, w1, w2), normals))
                nz = sum(weights * normal[2] for weights, normal in zip((w0, w1, w2), normals))
                length = math.sqrt(nx * nx + ny * ny + nz * nz)
                if not math.isfinite(length) or length < 1.0e-6:
                    continue
                left, right = _thresholds((nx / length, ny / length, nz / length))
                offset = pixel * 8
                struct.pack_into("<4H", rgba, offset, round(left * 65535), round(right * 65535), 65535, 65535)
                covered[pixel] = 1

    if sum(covered) < size * size // 100:
        raise RuntimeError("rasterized UV coverage is unexpectedly small")
    output.mkdir(parents=True, exist_ok=True)
    dds_rel = Path("Data/Textures/F4SRF/FaceSdfShinanoMeshThreshold-TEST-ONLY.dds")
    dds_path = output / dds_rel
    dds_path.parent.mkdir(parents=True, exist_ok=True)
    dds_path.write_bytes(_dds_rgba16(size, size, bytes(rgba)))

    left8 = bytearray(size * size)
    right8 = bytearray(size * size)
    coverage8 = bytearray(size * size)
    for pixel in range(size * size):
        offset = pixel * 8
        left16, right16, coverage16, _ = struct.unpack_from("<4H", rgba, offset)
        left8[pixel] = left16 >> 8
        right8[pixel] = right16 >> 8
        coverage8[pixel] = coverage16 >> 8
    _write_png(output / "Preview-R-LeftThreshold.png", size, size, bytes(left8))
    _write_png(output / "Preview-G-RightThreshold.png", size, size, bytes(right8))
    _write_png(output / "Preview-B-UVCoverage.png", size, size, bytes(coverage8))

    profile = f'''# TEST-ONLY Shinano profile. Merge into CommunityShaders/config.toml after review.
[features.FaceSDF]
load = true
enabled = true

[[features.FaceSDF.profiles]]
id = "avatars.shinano:face.mesh-test"
race_plugin = "Avatars_Race.esp"
race_local_form_id = "000001"
shape = "head"
sdf_texture = "Data\\\\Textures\\\\F4SRF\\\\FaceSdfShinanoMeshThreshold-TEST-ONLY.dds"
texture_encoding = "angle_threshold_coverage"
coverage_threshold = 0.5
angle_bias = 0.0
forward = [0.0, 1.0, 0.0]
right = [1.0, 0.0, 0.0]
up = [0.0, 0.0, 1.0]
uv_scale_bias = [0.0, 0.0, 1.0, 1.0]
softness = 0.03
strength = 1.0
'''
    (output / "FaceSDF-Shinano-Test-Profile.toml").write_text(profile, encoding="utf-8", newline="\n")
    manifest = {
        "classification": "synthetic_test_only_mesh_derived_not_legacy_authored_sdf",
        "source_nif_sha256": digest,
        "source_shape": "BSSubIndexTriShape:head",
        "vertices": len(vertices),
        "triangles": len(triangles),
        "uv_mapping": "NIF UVs map to top-origin diffuse rows: pixel_x=U*width; pixel_y=V*height",
        "threshold_model": "interpolated NIF normal horizon; solve dot(N,(side*sin(theta),cos(theta)))=0 for theta in [0,pi]",
        "threshold_channels": "R=left(-X), G=right(+X); normalized theta/pi in [0,1]",
        "coverage_channel": "B=1 on rasterized head UV triangles, else 0; A=1 reserved",
        "format": "DXGI_FORMAT_R16G16B16A16_UNORM",
        "width": size,
        "height": size,
        "covered_texels": sum(covered),
        "texture": str(dds_rel).replace("/", "\\"),
        "texture_sha256": hashlib.sha256(dds_path.read_bytes()).hexdigest(),
        "profile": "FaceSDF-Shinano-Test-Profile.toml",
        "runtime_name": "head is the exact static NIF Shape; runtime name still must match for the profile to activate",
    }
    (output / "adapter-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("nif", type=Path, help="isolated copy of the exact Shinano Head.nif")
    parser.add_argument("output", type=Path)
    parser.add_argument("--size", type=int, default=2048)
    parser.add_argument("--library-root", type=Path, default=Path("tools/bacup/py_creation_lib"))
    args = parser.parse_args()
    if not 64 <= args.size <= 2048:
        parser.error("size must be between 64 and 2048")
    generate(args.nif.resolve(), args.output.resolve(), args.size, args.library_root.resolve())


if __name__ == "__main__":
    main()
