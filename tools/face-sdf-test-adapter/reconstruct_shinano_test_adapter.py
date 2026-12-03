#!/usr/bin/env python3
"""Reconstruct a local, test-only Shinano angle-threshold Face SDF adapter.

Run with the Python environment that can load py-creation-lib's NIF extension
and has numpy/OpenCV installed. Blender performs the directional shadow bakes;
the archived threshold-map implementation interpolates each sweep.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib
import json
import os
import shutil
import struct
import subprocess
import sys
import zipfile
from pathlib import Path

import cv2
import numpy as np

EXPECTED_NIF_SHA256 = "92a88b14fe9777313b58f1f0af7d2a464ec34975f6a990e033a7fa7443d17854"
BAKER_REFERENCE = "e54ac0c8c7ef6a6237f5242de0600c71fe1183ca"
THRESHOLD_REFERENCE = "f240c425b6e530828cd85a447407e12ce10f0d91"
RACE_PLUGIN = "Avatars_Race.esp"
RACE_LOCAL_FORM_ID = "000001"
RACE_EDITOR_ID = "ShinanoRace"
SHAPE_NAME = "head"


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def load_nif_api(library_root: Path):
    package = library_root / "python"
    module_dir = package / "creation_lib"
    if not (module_dir / "_native.pyd").is_file():
        raise RuntimeError(f"py-creation-lib NIF extension missing: {module_dir / '_native.pyd'}")
    sys.path.insert(0, str(package))
    os.add_dll_directory(str(module_dir))
    return importlib.import_module("creation_lib._native").nif_core_native


def extract_mesh(nif_path: Path, json_path: Path, library_root: Path) -> dict:
    digest = sha256(nif_path)
    if digest != EXPECTED_NIF_SHA256:
        raise RuntimeError(f"Shinano source NIF hash mismatch: {digest}")
    nif = load_nif_api(library_root).load_nif(str(nif_path))
    matches = [
        block for block in nif["blocks"]
        if block["type_name"] == "BSSubIndexTriShape" and block["fields"].get("Name") == SHAPE_NAME
    ]
    if len(matches) != 1:
        raise RuntimeError(f"Expected one BSSubIndexTriShape named {SHAPE_NAME!r}; found {len(matches)}")
    fields = matches[0]["fields"]
    vertices = fields["Vertex Data"]
    triangles = fields["Triangles"]
    if len(vertices) != 2341 or len(triangles) != 4368:
        raise RuntimeError(f"Unexpected Shinano head mesh: {len(vertices)} vertices, {len(triangles)} triangles")

    def triple(value: dict) -> list[float]:
        return [float(value[axis]) for axis in ("x", "y", "z")]

    mesh = {
        "source_nif_sha256": digest,
        "source_shape": "BSSubIndexTriShape:head",
        "vertices": [
            {"position": triple(vertex["Vertex"]), "normal": triple(vertex["Normal"]),
             "uv": [float(vertex["UV"]["u"]), float(vertex["UV"]["v"])]}
            for vertex in vertices
        ],
        "triangles": [[int(triangle[key]) for key in ("v1", "v2", "v3")] for triangle in triangles],
    }
    json_path.parent.mkdir(parents=True, exist_ok=True)
    json_path.write_text(json.dumps(mesh, separators=(",", ":")), encoding="utf-8")
    return mesh


def dds_rgba16(width: int, height: int, pixels: bytes) -> bytes:
    flags = 0x0000100F  # CAPS | HEIGHT | WIDTH | PITCH | PIXELFORMAT
    pixel_format = struct.pack("<II4sIIIII", 32, 0x4, b"DX10", 0, 0, 0, 0, 0)
    header = struct.pack("<7I", 124, flags, height, width, width * 8, 0, 0)
    header += struct.pack("<11I", *([0] * 11)) + pixel_format
    header += struct.pack("<5I", 0x1000, 0, 0, 0, 0)
    dx10 = struct.pack("<5I", 11, 3, 0, 1, 0)  # R16G16B16A16_UNORM, TEXTURE2D
    return b"DDS " + header + dx10 + pixels


def rasterize_uv_coverage(mesh: dict, size: int) -> np.ndarray:
    """Reference mask in top-origin game diffuse image rows: y=V*H."""
    result = np.zeros((size, size), dtype=np.uint8)
    vertices = mesh["vertices"]
    for triangle in mesh["triangles"]:
        points = [vertices[index] for index in triangle]
        uv = np.asarray([[p["uv"][0] * size, p["uv"][1] * size] for p in points], dtype=np.float64)
        (x0, y0), (x1, y1), (x2, y2) = uv
        denominator = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
        if abs(denominator) < 1.0e-10:
            continue
        x_min = max(0, int(np.floor(uv[:, 0].min())))
        x_max = min(size - 1, int(np.ceil(uv[:, 0].max())))
        y_min = max(0, int(np.floor(uv[:, 1].min())))
        y_max = min(size - 1, int(np.ceil(uv[:, 1].max())))
        if x_min > x_max or y_min > y_max:
            continue
        xs = np.arange(x_min, x_max + 1, dtype=np.float64) + 0.5
        ys = np.arange(y_min, y_max + 1, dtype=np.float64) + 0.5
        xx, yy = np.meshgrid(xs, ys)
        w0 = ((y1 - y2) * (xx - x2) + (x2 - x1) * (yy - y2)) / denominator
        w1 = ((y2 - y0) * (xx - x2) + (x0 - x2) * (yy - y2)) / denominator
        w2 = 1.0 - w0 - w1
        result[y_min : y_max + 1, x_min : x_max + 1] |= (np.minimum(np.minimum(w0, w1), w2) >= -1.0e-8).astype(np.uint8)
    return result


def write_preview(path: Path, pixels: np.ndarray) -> None:
    if not cv2.imwrite(str(path), pixels):
        raise RuntimeError(f"Failed writing preview image: {path}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nif", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--blender", required=True, type=Path)
    parser.add_argument("--library-root", type=Path, default=Path("tools/bacup/py_creation_lib"))
    parser.add_argument("--threshold-source", required=True, type=Path)
    parser.add_argument("--baker-commit", default=BAKER_REFERENCE)
    parser.add_argument("--threshold-commit", default=THRESHOLD_REFERENCE)
    parser.add_argument("--resolution", type=int, default=2048)
    parser.add_argument("--samples", type=int, default=16)
    args = parser.parse_args()
    if not args.nif.is_file() or not args.blender.is_file() or not args.threshold_source.is_dir():
        parser.error("NIF, Blender executable, or threshold source path does not exist")
    if args.resolution != 2048:
        parser.error("The local adapter contract requires a 2048x2048 DDS")
    cv2.setNumThreads(2)

    output = args.output.resolve()
    work = output / "source-data"
    package = output / "MO2-Test-Adapter"
    if output.exists() and any(output.iterdir()):
        raise RuntimeError(f"Refusing to overwrite non-empty output directory: {output}")
    work.mkdir(parents=True, exist_ok=True)
    package.mkdir(parents=True, exist_ok=True)

    mesh_json = work / "mesh.json"
    mesh = extract_mesh(args.nif.resolve(), mesh_json, args.library_root.resolve())
    masks_dir = work / "masks"
    masks_dir.mkdir()
    worker = Path(__file__).with_name("blender_bake_shinano_masks.py").resolve()
    command = [
        str(args.blender.resolve()), "--background", "--factory-startup", "--python", str(worker), "--",
        "--mesh-json", str(mesh_json), "--output", str(masks_dir), "--resolution", str(args.resolution),
        "--samples", str(args.samples), "--frame-count", "9", "--threshold-frac", "0.05", "--margin", "8",
    ]
    blender = subprocess.run(command, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False)
    (work / "blender-bake.log").write_text(blender.stdout, encoding="utf-8")
    if blender.returncode != 0 or "BLENDER_BAKE_COMPLETE" not in blender.stdout:
        raise RuntimeError(f"Blender bake failed; inspect {work / 'blender-bake.log'}")

    sys.path.insert(0, str(args.threshold_source.resolve()))
    sdftool = importlib.import_module("sdftool")
    maps_dir = work / "threshold-maps"
    maps_dir.mkdir()
    thresholds: dict[str, np.ndarray] = {}
    for side in ("left", "right"):
        paths = sorted(masks_dir.glob(f"{side}_*.png"))
        if len(paths) != 9:
            raise RuntimeError(f"Expected 9 ordered {side} angle masks; found {len(paths)}")
        target = maps_dir / f"{side}_threshold.png"
        sdftool.generate_shadow_threshold_map([str(path) for path in paths], str(target), bit_depth=16, color_mode="gray")
        image = cv2.imread(str(target), cv2.IMREAD_UNCHANGED)
        if image is None or image.dtype != np.uint16 or image.shape != (args.resolution, args.resolution):
            raise RuntimeError(f"Unexpected threshold map output: {target}")
        thresholds[side] = image

    coverage_path = masks_dir / "uv_coverage.png"
    coverage = cv2.imread(str(coverage_path), cv2.IMREAD_GRAYSCALE)
    if coverage is None or coverage.shape != (args.resolution, args.resolution):
        raise RuntimeError("Blender did not produce the expected UV coverage image")
    coverage16 = np.where(coverage >= 128, 65535, 0).astype(np.uint16)
    reference_coverage = rasterize_uv_coverage(mesh, args.resolution)
    baked_coverage = (coverage16 != 0).astype(np.uint8)
    intersection = int(np.count_nonzero((reference_coverage != 0) & (baked_coverage != 0)))
    union = int(np.count_nonzero((reference_coverage != 0) | (baked_coverage != 0)))
    coverage_iou = intersection / union if union else 0.0
    if coverage_iou < 0.98:
        raise RuntimeError(f"Blender UV Coverage does not match the NIF/game diffuse (U,V) row reference: IoU={coverage_iou:.6f}")
    rgba = np.stack((thresholds["left"], thresholds["right"], coverage16, np.full_like(coverage16, 65535)), axis=-1)

    texture_rel = Path("Data/Textures/F4SRF/FaceSdfShinano-Reconstructed-TEST-ONLY.dds")
    dds_path = package / texture_rel
    dds_path.parent.mkdir(parents=True, exist_ok=True)
    dds_path.write_bytes(dds_rgba16(args.resolution, args.resolution, rgba.astype("<u2", copy=False).tobytes()))
    write_preview(work / "Preview-R-LeftThreshold.png", thresholds["left"])
    write_preview(work / "Preview-G-RightThreshold.png", thresholds["right"])
    write_preview(work / "Preview-B-UVCoverage.png", coverage16)

    profile = f'''# Reconstructed, TEST-ONLY Shinano adapter. Not a final authored material resource.
[features.FaceSDF]
load = true
enabled = true

[[features.FaceSDF.profiles]]
id = "avatars.shinano:face.reconstructed-test"
race_plugin = "{RACE_PLUGIN}"
race_local_form_id = "{RACE_LOCAL_FORM_ID}"
shape = "{SHAPE_NAME}"
sdf_texture = "Data\\\\Textures\\\\F4SRF\\\\FaceSdfShinano-Reconstructed-TEST-ONLY.dds"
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
    (package / "FaceSDF-Shinano-Test-Profile.toml").write_text(profile, encoding="utf-8", newline="\n")
    adapter_readme = f'''# Shinano Face SDF reconstructed test adapter

This local-only package contains a reconstructed, test-only directional shadow-threshold texture. It was baked from the isolated `{SHAPE_NAME}` Shape in a copy of Shinano `Head.nif`; it is not the missing legacy DDS and has not received visual art approval.

## Adapter identity

- Race plugin: `{RACE_PLUGIN}`
- Plugin-local RACE FormID: `{RACE_LOCAL_FORM_ID}` (`{RACE_EDITOR_ID}`)
- Static NIF Shape selector: `{SHAPE_NAME}`. Runtime name preservation is still unverified.
- Basis candidate: Right `+X`, Forward `+Y`, Up `+Z`; handedness `cross(Right, Forward) = Up`.
- UV: source NIF UVs with Blender bake V flipped; saved image/DDS top-origin rows align to the game diffuse at `y = V * height`.
- DDS: 2048x2048 linear `R16G16B16A16_UNORM`; R/G are left/right 0-180 degree angle thresholds, B is UV coverage, A reserved.

## Local MO2 installation

Install this folder as a separate MO2 mod named `F4SRF - Shinano Face SDF TEST ONLY`. Merge the TOML settings into the active Community Shaders `config.toml` under the existing `[features.FaceSDF]` / profile entries; do not replace unrelated configuration. Keep the FaceSDF feature enabled and leave all other feature settings unchanged. Restart the game after the Owner installs and orders the mod.

The producer is currently limited to Immediate prepass draws. CommandBuffer replay association is not proven, so a zero immediate profile-match count means this adapter does not cover the current draw route. Producer Debug is not final lighting. The formal lighting consumer remains fail-closed.

This package does not include or modify any NIF, ESP, game file, or user profile. Do not redistribute this privately derived test texture.
'''
    (package / "README.md").write_text(adapter_readme, encoding="utf-8", newline="\n")

    blender_version_line = next((line.strip() for line in blender.stdout.splitlines() if line.startswith("Blender ")), "UNKNOWN")
    manifest = {
        "classification": "reconstructed_local_test_only_not_legacy_dds_not_art_approved",
        "source_nif_sha256": mesh["source_nif_sha256"],
        "source_shape": mesh["source_shape"],
        "vertices": len(mesh["vertices"]),
        "triangles": len(mesh["triangles"]),
        "blender": blender_version_line,
        "blender_baker_reference_commit": args.baker_commit,
        "threshold_map_reference_commit": args.threshold_commit,
        "threshold_tool_version": sdftool.VERSION,
        "threshold_runtime": {"numpy": np.__version__, "opencv": cv2.__version__},
        "bake": {"resolution": args.resolution, "frames_per_direction": 9, "cycles_samples": args.samples, "direction_contract": "source-facing-v2", "directions": ["light sweep -X => R character-left", "light sweep +X => G character-right"], "threshold_fraction": 0.05, "uv_bake_margin_px": 8, "coverage_bake_margin_px": 0},
        "uv_mapping": "NIF UV V flipped for Blender bake; saved image/DDS top-origin rows match game diffuse y=V*height",
        "dds": {"width": args.resolution, "height": args.resolution, "format": "DXGI_FORMAT_R16G16B16A16_UNORM", "color_space": "linear data", "channels": {"R": "left sweep normalized 0..180 degree threshold", "G": "right sweep normalized 0..180 degree threshold", "B": "binary UV coverage from separate emission bake", "A": "reserved, set to 1"}},
        "adapter": {"race_plugin": RACE_PLUGIN, "race_local_form_id": RACE_LOCAL_FORM_ID, "race_editor_id": RACE_EDITOR_ID, "static_shape_selector": SHAPE_NAME, "basis_candidate": {"right": [1, 0, 0], "forward": [0, 1, 0], "up": [0, 0, 1]}, "runtime_shape_name": "unknown until bounded in-game eligible draw telemetry"},
        "texture": str(texture_rel).replace("/", "\\"),
        "texture_sha256": sha256(dds_path),
        "coverage_texels": int(np.count_nonzero(coverage16)),
        "coverage_fraction": float(np.count_nonzero(coverage16) / coverage16.size),
        "coverage_reference_iou": coverage_iou,
        "tool_invocation": "Blender background worker; threshold-map generate_shadow_threshold_map(bit_depth=16,color_mode=gray); 2 CPU threads for Blender and OpenCV",
    }
    (package / "adapter-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    (work / "adapter-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    zip_path = output / "FaceSDF-Shinano-Reconstructed-TestAdapter-MO2.zip"
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
        for path in sorted(package.rglob("*")):
            if path.is_file():
                archive.write(path, Path("F4SRF - Shinano Face SDF TEST ONLY") / path.relative_to(package))
    print(json.dumps({"package": str(package), "zip": str(zip_path), "dds_sha256": manifest["texture_sha256"], "manifest": manifest}, indent=2))


if __name__ == "__main__":
    main()
