"""Replay the four class-5 DFLight variants against dev.143 capture 200708."""
import hashlib
import json
import os
from pathlib import Path
import traceback

import renderdoc as rd

folder = Path(os.environ["F4SRF_OUT"])
capture = rd.OpenCaptureFile()
light_event, composite_marker, display_event = 46873, 48244, 51905
subresource = rd.Subresource(0, 0, 0)
points = {"face": (784,491), "leg": (810,786), "hand": (969,692), "cloth": (765,611)}
report = {"light_event": light_event, "composite_marker": composite_marker, "display_event": display_event}

def save_image(replay, resource, path):
    settings = rd.TextureSave()
    settings.resourceId = resource
    settings.destType = rd.FileType.PNG
    settings.alpha = rd.AlphaMapping.Discard
    assert replay.SaveTexture(settings, str(path)).OK()

def word_changes(a, b):
    assert len(a) == len(b) == width * height * 4
    aa, bb = memoryview(a).cast("I"), memoryview(b).cast("I")
    return [i for i, (x, y) in enumerate(zip(aa, bb)) if x != y]

def r11_rgb(data, offset):
    word = int.from_bytes(data[offset:offset+4], "little")
    def unpack(bits, mantissa):
        exponent, fraction = bits >> mantissa, bits & ((1 << mantissa) - 1)
        return ((1 + fraction/(1 << mantissa)) * 2**(exponent-15)
                if exponent else fraction * 2**(1-15-mantissa))
    return [unpack(word & 2047, 6), unpack((word >> 11) & 2047, 6), unpack(word >> 22, 5)]

def actions(entries):
    for action in entries:
        yield action
        yield from actions(action.children)

try:
    assert capture.OpenFile(os.environ["F4SRF_RDC"], "", None).OK()
    status, replay = capture.OpenCapture(rd.ReplayOptions(), None)
    assert status.OK()
    textures = {t.resourceId:t for t in replay.GetTextures()}
    names = {r.resourceId:r.name for r in replay.GetResources()}
    events = {action.eventId:action for action in actions(replay.GetRootActions())}
    def read(resource):
        return bytes(replay.GetTextureData(resource, subresource))

    replay.SetFrameEvent(light_event, True)
    pipe = replay.GetPipelineState()
    original = pipe.GetShader(rd.ShaderStage.Pixel)
    assert str(original) == "ResourceId::10498"
    target = [view.resource for view in pipe.GetOutputTargets()[:2]]
    assert [str(value) for value in target] == ["ResourceId::757", "ResourceId::760"]
    assert all(textures[r].format.Name() == "R11G11B10_FLOAT" for r in target)
    reflected = pipe.GetShaderReflection(rd.ShaderStage.Pixel)
    report["reflected_slots"] = {r.name:r.fixedBindNumber for r in reflected.readOnlyResources}
    original_raw = bytes(reflected.rawBytes)
    report["original_shader_sha256"] = hashlib.sha256(original_raw).hexdigest()
    (folder/"captured.hlsl-disassembly.txt").write_text(
        replay.DisassembleShader(pipe.GetGraphicsPipelineObject(), reflected, replay.GetDisassemblyTargets(True)[0]),
        encoding="utf-8")
    material = next(r for r in textures if str(r) == "ResourceId::624")
    width, height = textures[material].width, textures[material].height
    assert textures[material].format.Name() == "R8G8B8A8_UNORM"
    classes = read(material)[3::4]
    assert len(classes) == width*height and classes.count(5) == 15714
    face_resource = next(r for r in textures if str(r) == "ResourceId::25033")
    assert textures[face_resource].format.Name() == "R8G8B8A8_UNORM"
    face = read(face_resource)[2::4]
    assert len(face) == len(classes)
    replay.SetFrameEvent(composite_marker, True)
    composite = []
    for action in actions(events[composite_marker].children):
        if action.flags & rd.ActionFlags.Drawcall:
            replay.SetFrameEvent(action.eventId, True)
            pipe = replay.GetPipelineState()
            shader_name = names.get(pipe.GetShader(rd.ShaderStage.Pixel), "")
            if "DFComposite" in shader_name:
                views = [v.resource for v in pipe.GetOutputTargets() if v.resource in textures]
                if views:
                    composite.append((action.eventId, views[0], shader_name))
    assert composite
    report["composites"] = [[e,str(r),n] for e,r,n in composite]
    display = next(r for r in textures if str(r) == "ResourceId::35")
    report["modes"] = {}
    for name in ("captured", "native", "native-repeat", "neutral", "soft", "hard"):
        replacement = None
        if name != "captured":
            replacement, error = replay.BuildTargetShader("main", rd.ShaderEncoding.DXBC,
                (folder/f"{'native' if name == 'native-repeat' else name}.cso").read_bytes(), rd.ShaderCompileFlags(), rd.ShaderStage.Pixel)
            assert replacement != rd.ResourceId.Null(), error
            replay.ReplaceResource(original, replacement)
        try:
            replay.SetFrameEvent(light_event, True)
            data = [read(resource) for resource in target]
            if name == "captured":
                captured = data
            if name == "native":
                native = data
            reference = captured if name in ("captured", "native") else native
            changes = [word_changes(before, after) for before, after in zip(reference, data)]
            mode = {"diffuse_changed": len(changes[0]), "specular_changed": len(changes[1]),
                    "outside_class_5": sum(classes[i] != 5 for i in changes[0]),
                    "probes": {label:r11_rgb(data[0],(y*width+x)*4) for label,(x,y) in points.items()}}
            if name in ("soft", "hard") and changes[0]:
                sampled = [(index, r11_rgb(reference[0], index*4), r11_rgb(data[0], index*4))
                           for index in changes[0]]
                index, before, after = max(sampled, key=lambda row: max(abs(x-y) for x,y in zip(row[1], row[2])))
                mode["max_channel_delta_pixel"] = {"xy": [index%width, index//width], "native": before, "npr": after}
                mode["exact_face_marker_changed"] = sum(face[index] == 255 for index in changes[0])
            for i, (event, resource, _) in enumerate(composite):
                replay.SetFrameEvent(event, True)
                if name in ("native", "neutral", "soft", "hard"):
                    save_image(replay, resource, folder/f"{name}-composite-{i}.png")
                value = hashlib.sha256(read(resource)).hexdigest()
                mode[f"composite_{i}_sha256"] = value
            replay.SetFrameEvent(display_event, True)
            mode["display_sha256"] = hashlib.sha256(read(display)).hexdigest()
            if name not in ("captured", "native-repeat"):
                save_image(replay, display, folder/f"{name}-display.png")
            report["modes"][name] = mode
            (folder/"skin-comparison.json").write_text(json.dumps(report,indent=2))
        finally:
            if replacement is not None:
                replay.RemoveReplacement(original)
                replay.FreeTargetResource(replacement)
    repeated = report["modes"]["native-repeat"]
    assert repeated["diffuse_changed"] == repeated["specular_changed"] == 0
    report["native_repeat_composite_hash_matches"] = [
        repeated[f"composite_{i}_sha256"] == report["modes"]["native"][f"composite_{i}_sha256"]
        for i in range(len(composite))
    ]
    neutral = report["modes"]["neutral"]
    assert neutral["diffuse_changed"] == neutral["specular_changed"] == 0
    report["neutral_composite_hash_matches"] = [
        neutral[f"composite_{i}_sha256"] == report["modes"]["native"][f"composite_{i}_sha256"]
        for i in range(len(composite))
    ]
    for name in ("soft", "hard"):
        mode = report["modes"][name]
        assert mode["diffuse_changed"] > 0
        assert mode["outside_class_5"] == mode["specular_changed"] == 0
    report["direct_target_checks_passed"] = True
    (folder/"skin-comparison.json").write_text(json.dumps(report,indent=2))
    replay.Shutdown()
    capture.Shutdown()
except Exception:
    (folder/"skin-error.txt").write_text(traceback.format_exc())
    os._exit(1)
os._exit(0)
