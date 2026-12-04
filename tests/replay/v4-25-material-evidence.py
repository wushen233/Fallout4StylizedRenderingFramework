import collections
import hashlib
import json
import os
import traceback
from pathlib import Path

import renderdoc as rd

out = Path(os.environ["F4SRF_OUT"])
capture = rd.OpenCaptureFile()
try:
    assert capture.OpenFile(os.environ["F4SRF_RDC"], "", None).OK()
    status, replay = capture.OpenCapture(rd.ReplayOptions(), None)
    assert status.OK()
    def read(resource):
        return bytes(replay.GetTextureData(resource, rd.Subresource(0, 0, 0)))

    textures = {texture.resourceId: texture for texture in replay.GetTextures()}
    names = {resource.resourceId: resource.name for resource in replay.GetResources()}
    captures = {}
    for event in (18870, 19551, 46873):
        replay.SetFrameEvent(event, True)
        pipeline = replay.GetPipelineState()
        targets = [target.resource for target in pipeline.GetOutputTargets() if target.resource in textures]
        captures[str(event)] = [[str(resource), names.get(resource), textures[resource].format.Name()] for resource in targets]
    material_id = next(resource for resource in textures if str(resource) == "ResourceId::624")
    payload_id = next(resource for resource in textures if str(resource) == "ResourceId::25033")
    assert all(textures[x].format.Name() == "R8G8B8A8_UNORM" for x in (material_id, payload_id))
    width, height = textures[material_id].width, textures[material_id].height
    assert (width, height) == (textures[payload_id].width, textures[payload_id].height)
    material = read(material_id)
    payload = read(payload_id)
    assert len(material) == len(payload) == width * height * 4
    hist = collections.Counter(material[3::4])
    face_hist = collections.Counter()
    coords = []
    for i, marker in enumerate(payload[2::4]):
        if marker == 255:
            face_hist[material[4*i+3]] += 1
            coords.append((i % width, i // width))
    face_bounds = [min(x for x,y in coords), min(y for x,y in coords), max(x for x,y in coords), max(y for x,y in coords)] if coords else None
    face_point = min(coords, key=lambda p: abs(p[0] - (face_bounds[0]+face_bounds[2])/2) + abs(p[1] - (face_bounds[1]+face_bounds[3])/2)) if coords else None
    replay.SetFrameEvent(18870, True)
    targets = replay.GetPipelineState().GetOutputTargets()
    profile = targets[7].resource if len(targets)>7 else None
    profile_data = None
    if profile in textures and textures[profile].format.Name() == "R8_UNORM":
        replay.SetFrameEvent(46873, True)
        profile_data = read(profile)
        assert len(profile_data) == width*height
    def evidence(point):
        x, y = point
        i = y*width+x
        return {"point": point, "material": list(material[4*i:4*i+4]), "face": list(payload[4*i:4*i+4]), "profile": profile_data[i] if profile_data else None}
    points = {
        "face": (784, 491), "leg": (810, 786), "hand": (969, 692),
        "cloth": (765, 611), "boot": (725, 1022), "eye": (765, 492),
        "hair": (782, 451), "background": (1150, 750),
    }
    samples = {name: evidence(point) for name, point in points.items()}
    skin_population = collections.Counter(
        f"{p}/{f}" for c, p, f in zip(material[3::4], profile_data, payload[2::4]) if c == 5
    ) if profile_data else {}
    if profile_data:
        (out / "profile.bin").write_bytes(profile_data)
    (out / "classes.bin").write_bytes(material[3::4])
    (out / "face.bin").write_bytes(payload[2::4])
    (out / "material-evidence.json").write_text(json.dumps({
        "event": 46873, "targets": captures, "extent": [width,height], "profiles": str(profile),
        "material_sha256": hashlib.sha256(material).hexdigest(), "class_histogram": dict(sorted(hist.items())),
        "exact_face_marker_histogram": dict(sorted(face_hist.items())), "face_bounds": face_bounds,
        "samples": samples, "class5_profile_face_population": skin_population}, indent=2))
    for resource, filename in ((next(r for r in textures if str(r) == "ResourceId::618"), "albedo.png"),
                               (next(r for r in textures if str(r) == "ResourceId::35"), "scene.png")):
        replay.SetFrameEvent(51905 if filename == "scene.png" else 46873, True)
        settings = rd.TextureSave()
        settings.resourceId = resource
        settings.destType = rd.FileType.PNG
        settings.alpha = rd.AlphaMapping.Discard
        assert replay.SaveTexture(settings, str(out / filename)).OK()
    history = {}
    for name, (x, y) in points.items():
        replay.SetFrameEvent(46873, True)
        mods = replay.PixelHistory(material_id, x, y, rd.Subresource(0, 0, 0), rd.CompType.UNorm)
        history[name] = []
        for mod in mods:
            if mod.eventId > 46873 or not mod.Passed():
                continue
            pre = list(mod.preMod.col.floatValue)
            post = list(mod.postMod.col.floatValue)
            if pre == post:
                continue
            replay.SetFrameEvent(mod.eventId, False)
            ps = replay.GetPipelineState().GetShader(rd.ShaderStage.Pixel)
            history[name].append({"event": mod.eventId, "ps": str(ps), "name": names.get(ps), "pre": pre, "post": post})
        (out / "material-writers.json").write_text(json.dumps(history, indent=2))
    replay.Shutdown()
    capture.Shutdown()
except Exception:
    (out / "error.txt").write_text(traceback.format_exc())
    os._exit(1)
os._exit(0)

