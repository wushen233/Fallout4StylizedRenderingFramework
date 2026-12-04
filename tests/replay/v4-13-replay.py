import json
import os
import struct
import traceback
from pathlib import Path
import renderdoc as rd

folder = Path(os.environ["F4SRF_REPLAY_OUT"])
capture = Path(os.environ["F4SRF_REPLAY_RDC"])
report = {"capture": capture.name, "event": 42783, "rectangle": [0, 0, 24, 24], "results": {}}
status = 1
try:
    cap = rd.OpenCaptureFile()
    assert cap.OpenFile(str(capture), "", None).OK()
    result, replay = cap.OpenCapture(rd.ReplayOptions(), None)
    assert result.OK()
    replay.SetFrameEvent(report["event"], True)
    pipe = replay.GetPipelineState()
    original = pipe.GetShader(rd.ShaderStage.Pixel)
    targets = [view.resource for view in pipe.GetOutputTargets()[:2]]
    assert str(original) == "ResourceId::9389"
    assert [str(target) for target in targets] == ["ResourceId::757", "ResourceId::760"]
    textures = {texture.resourceId: texture for texture in replay.GetTextures()}
    assert all((textures[t].width, textures[t].height, textures[t].format.Name()) ==
               (1920, 1080, "R11G11B10_FLOAT") for t in targets)
    report.update(shader=str(original), targets=[str(t) for t in targets], dimensions=[1920, 1080])
    subresource = rd.Subresource(0, 0, 0)
    reference = [bytes(replay.GetTextureData(t, subresource)) for t in targets]
    for mode, label in enumerate(("captured_vs_rebuilt_stock", "rebuilt_stock_vs_neutral", "neutral_vs_npr")):
        new, errors = replay.BuildTargetShader("main", rd.ShaderEncoding.DXBC,
            (folder / f"probe-{mode}.cso").read_bytes(), rd.ShaderCompileFlags(), rd.ShaderStage.Pixel)
        assert new != rd.ResourceId.Null(), errors
        replay.ReplaceResource(original, new)
        try:
            replay.SetFrameEvent(report["event"], True)
            current = [bytes(replay.GetTextureData(t, subresource)) for t in targets]
        finally:
            replay.RemoveReplacement(original)
            replay.FreeTargetResource(new)
        runs = []
        for old, data in zip(reference, current):
            assert len(old) == len(data) == 1920 * 1080 * 4
            changed = [i for i, (a, b) in enumerate(zip(
                struct.iter_unpack("<I", old), struct.iter_unpack("<I", data))) if a != b]
            runs.append({"changed": len(changed), "outside": sum(
                not (i % 1920 < 24 and i // 1920 < 24) for i in changed)})
        report["results"][label] = runs
        reference = current
        (folder / "comparison.json").write_text(json.dumps(report, indent=2))
    replay.Shutdown()
    cap.Shutdown()
    status = 0
except Exception:
    (folder / "comparison.error").write_text(traceback.format_exc())
os._exit(status)
