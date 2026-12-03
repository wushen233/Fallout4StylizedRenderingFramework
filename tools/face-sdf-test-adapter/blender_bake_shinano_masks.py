"""Bake directional binary face masks and UV coverage with installed Blender.

This worker consumes JSON extracted from an isolated Shinano NIF copy. It does
not read or modify the NIF or any installed game/MO2 files.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import sys
from pathlib import Path

import bpy
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bake_direction_contract import sun_yaw_degrees


def parse_args() -> argparse.Namespace:
    argv = __import__("sys").argv
    argv = argv[argv.index("--") + 1 :] if "--" in argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--mesh-json", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--resolution", required=True, type=int)
    parser.add_argument("--samples", required=True, type=int)
    parser.add_argument("--frame-count", default=9, type=int)
    parser.add_argument("--threshold-frac", default=0.05, type=float)
    parser.add_argument("--margin", default=8, type=int)
    return parser.parse_args(argv)


def make_mesh(data: dict) -> bpy.types.Object:
    vertices = [tuple(float(c) for c in vertex["position"]) for vertex in data["vertices"]]
    faces = [tuple(int(index) for index in face) for face in data["triangles"]]
    mesh = bpy.data.meshes.new("ShinanoHead_ isolated bake mesh")
    mesh.from_pydata(vertices, [], faces)
    mesh.update()

    uv_layer = mesh.uv_layers.new(name="UVMap")
    for polygon in mesh.polygons:
        polygon.use_smooth = True
        for loop_index in polygon.loop_indices:
            vertex_index = mesh.loops[loop_index].vertex_index
            u, v = data["vertices"][vertex_index]["uv"]
            # Blender's bake output is vertically opposite the game diffuse
            # image for this NIF. Flip V so saved PNG/DDS rows align with the
            # sampled diffuse texture (top-origin image row y = V * height).
            uv_layer.data[loop_index].uv = (u, 1.0 - v)

    custom_normals = [tuple(float(c) for c in vertex["normal"]) for vertex in data["vertices"]]
    setter = getattr(mesh, "normals_split_custom_set_from_vertices", None)
    if setter is not None:
        setter(custom_normals)
        print("NIF vertex normals: applied through mesh custom split normals")
    else:
        print("NIF vertex normals: API unavailable; using smooth normals recalculated from exact NIF triangles")

    obj = bpy.data.objects.new("ShinanoFaceSDF_BakeOnly", mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    return obj


def make_bake_material(image: bpy.types.Image, emission: bool) -> bpy.types.Material:
    material = bpy.data.materials.new("FaceSDF_Bake_Emission" if emission else "FaceSDF_Bake_DirectDiffuse")
    material.use_nodes = True
    nodes = material.node_tree.nodes
    nodes.clear()
    output = nodes.new("ShaderNodeOutputMaterial")
    shader = nodes.new("ShaderNodeEmission" if emission else "ShaderNodeBsdfDiffuse")
    if emission:
        shader.inputs["Color"].default_value = (1.0, 1.0, 1.0, 1.0)
    else:
        shader.inputs["Color"].default_value = (1.0, 1.0, 1.0, 1.0)
    material.node_tree.links.new(shader.outputs[0], output.inputs["Surface"])
    image_node = nodes.new("ShaderNodeTexImage")
    image_node.image = image
    for node in nodes:
        node.select = False
    image_node.select = True
    nodes.active = image_node
    return material


def save_mask(image: bpy.types.Image, path: Path, threshold: float, despeckle_passes: int = 1) -> None:
    raw = np.empty(image.size[0] * image.size[1] * 4, dtype=np.float32)
    image.pixels.foreach_get(raw)
    rgba = raw.reshape((-1, 4))
    mask = (rgba[:, 0] > threshold).astype(np.uint8).reshape((image.size[1], image.size[0]))
    for _ in range(despeckle_passes):
        neighbors = sum(
            np.roll(np.roll(mask, dy, axis=0), dx, axis=1)
            for dy in (-1, 0, 1)
            for dx in (-1, 0, 1)
        )
        mask = (neighbors >= 5).astype(np.uint8)
    image.pixels.foreach_set(np.repeat(mask.reshape(-1, 1), 4, axis=1).astype(np.float32).ravel())
    image.filepath_raw = str(path)
    image.file_format = "PNG"
    image.save()


def main() -> None:
    args = parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    data = json.loads(args.mesh_json.read_text(encoding="utf-8"))
    obj = make_mesh(data)
    if not obj.data.uv_layers:
        raise RuntimeError("The selected NIF Shape has no UV layer")

    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = args.samples
    scene.cycles.device = "CPU"
    scene.render.threads_mode = "FIXED"
    scene.render.threads = 2
    scene.render.bake.use_pass_color = False
    scene.render.bake.use_pass_direct = True
    scene.render.bake.use_pass_indirect = False
    scene.world = None
    scene.render.resolution_x = args.resolution
    scene.render.resolution_y = args.resolution
    scene.render.resolution_percentage = 100

    image = bpy.data.images.new("FaceSDF_MaskTarget", args.resolution, args.resolution, alpha=False, float_buffer=True)
    image.colorspace_settings.name = "Non-Color"
    diffuse = make_bake_material(image, emission=False)
    obj.data.materials.clear()
    obj.data.materials.append(diffuse)

    sun_data = bpy.data.lights.new("FaceSDF_BakeSun", "SUN")
    sun_data.energy = 1.0
    sun_data.angle = 0.0
    sun = bpy.data.objects.new("FaceSDF_BakeSun", sun_data)
    scene.collection.objects.link(sun)

    # Shinano's verified candidate face-forward axis is model +Y. Blender's
    # Sun local -Z ray is rotated so the front light comes from that direction.
    angles = np.linspace(0.0, 180.0, args.frame_count)
    try:
        for side_name in ("left", "right"):
            ref_max = None
            for index, angle in enumerate(angles):
                yaw = math.radians(sun_yaw_degrees(side_name, float(angle)))
                sun.rotation_euler = (math.radians(90.0), 0.0, yaw)
                bpy.context.view_layer.update()
                bpy.ops.object.bake(type="DIFFUSE", pass_filter={"DIRECT"}, margin=args.margin, use_clear=True)
                raw = np.empty(args.resolution * args.resolution * 4, dtype=np.float32)
                image.pixels.foreach_get(raw)
                ref_max = float(raw[0::4].max()) if ref_max is None else ref_max
                if index == 0 and (not math.isfinite(ref_max) or ref_max <= 0.0):
                    raise RuntimeError("Front-lit bake is black; +Y front-light convention did not illuminate the source mesh")
                out_path = args.output / f"{side_name}_{index:02d}_{round(float(angle)):03d}deg.png"
                save_mask(image, out_path, args.threshold_frac * ref_max, despeckle_passes=1)
                print(f"BAKED {side_name} {float(angle):.3f} {out_path}", flush=True)

        # Coverage is a separate emission bake; it is not inferred from any
        # lighting mask, so shadowed UV texels remain covered.
        coverage_image = bpy.data.images.new("FaceSDF_CoverageTarget", args.resolution, args.resolution, alpha=False, float_buffer=True)
        coverage_image.colorspace_settings.name = "Non-Color"
        emission = make_bake_material(coverage_image, emission=True)
        obj.data.materials.clear()
        obj.data.materials.append(emission)
        bpy.ops.object.bake(type="EMIT", margin=0, use_clear=True)
        coverage_path = args.output / "uv_coverage.png"
        coverage_image.filepath_raw = str(coverage_path)
        coverage_image.file_format = "PNG"
        coverage_image.save()
        print(f"BAKED coverage {coverage_path}", flush=True)
    finally:
        bpy.data.objects.remove(sun, do_unlink=True)
        bpy.data.lights.remove(sun_data)
        bpy.data.materials.remove(diffuse)
        if "emission" in locals():
            bpy.data.materials.remove(emission)
        bpy.data.images.remove(image)
        if "coverage_image" in locals():
            bpy.data.images.remove(coverage_image)

    print(f"BLENDER_BAKE_COMPLETE {bpy.app.version_string} {args.resolution} {args.frame_count} {args.samples}", flush=True)


if __name__ == "__main__":
    main()
