import hashlib, json, os, struct, traceback, zlib
from pathlib import Path
import renderdoc as rd

folder = Path(os.environ["F4SRF_OUT"])
root = Path(os.environ["F4SRF_CAPTURE_DIR"])
cases = [
    ("dev138", "Fallout4_OG_0.6.0.0_20261204_182641_capture.rdc", 17159, 42179, [(480,703),(500,340),(600,678)]),
    ("dev140", "Fallout4_OG_0.6.0.0_20261204_185400_capture.rdc", 16811, 0, [(509,666),(579,676),(523,345),(600,678)]),
]
def png(path, pixels):
    w,h=1280,720
    raw=b"".join(b"\0"+pixels[y*w*3:(y+1)*w*3] for y in range(h))
    def chunk(k,v):
        return struct.pack(">I",len(v))+k+v+struct.pack(">I",zlib.crc32(k+v))
    path.write_bytes(b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",w,h,8,2,0,0,0))+chunk(b"IDAT",zlib.compress(raw))+chunk(b"IEND",b""))
def digest(data):
    return hashlib.sha256(data).hexdigest()
def run(label, file, eid, light, probes):
    cap=rd.OpenCaptureFile()
    assert cap.OpenFile(str(root/file),"",None).OK()
    result,r=cap.OpenCapture(rd.ReplayOptions(),None)
    assert result.OK()
    try:
        r.SetFrameEvent(eid,True)
        pipe=r.GetPipelineState()
        ps=pipe.GetShader(rd.ShaderStage.Pixel)
        reflection=pipe.GetShaderReflection(rd.ShaderStage.Pixel)
        text=r.DisassembleShader(pipe.GetGraphicsPipelineObject(),reflection,r.GetDisassemblyTargets(True)[0])
        assert not any(x.strip().split(" ")[-1].startswith("discard") or "discard_" in x.lower() or "odepth" in x.lower() for x in text.splitlines())
        targets=[x.resource for x in pipe.GetOutputTargets()]
        assert len(targets)==8 and str(targets[0])=="ResourceId::978"
        depth=pipe.GetDepthTarget().resource
        tex=next(t for t in r.GetTextures() if t.resourceId==targets[0])
        w,h=tex.width,tex.height
        assert (w,h)==(1920,1080)
        if not light:
            names={x.resourceId:x.name for x in r.GetResources()}
            for action in r.GetRootActions():
                if action.eventId < 39000 or not action.flags & rd.ActionFlags.Drawcall:
                    continue
                r.SetFrameEvent(action.eventId,False)
                if "DFLight.PS" in names.get(r.GetPipelineState().GetShader(rd.ShaderStage.Pixel),""):
                    light=action.eventId
                    break
        def read(res):
            return bytes(r.GetTextureData(res,rd.Subresource(0,0,0)))
        def at(event,res):
            r.SetFrameEvent(event,True)
            return read(res)
        baseline=at(eid,targets[0])
        baseDepth=read(depth)
        nativeHashes=[digest(read(t)) for t in targets]
        baselineLit=at(light,targets[0]) if light else None
        marker,err=r.BuildTargetShader("main",rd.ShaderEncoding.DXBC,(folder/"marker.cso").read_bytes(),rd.ShaderCompileFlags(),rd.ShaderStage.Pixel)
        assert marker!=rd.ResourceId.Null(),err
        r.ReplaceResource(ps,marker)
        try:
            prev=at(eid-1,targets[0])
            post=at(eid,targets[0])
            assert baseDepth==read(depth), "Replacement changed native depth/stencil"
            lit=at(light,targets[0]) if light else None
            key=bytes([255,0,255,0])
            owned={i for i in range(w*h) if prev[i*4:i*4+4]!=key and post[i*4:i*4+4]==key}
            assert owned
            outside=sum(i%w>=1280 or i//w>=720 for i in owned)
            assert outside==0
            surviving={i for i in owned if lit is not None and lit[i*4:i*4+4]==key and baselineLit[i*4:i*4+4]!=key}
            pixels=bytearray()
            for y in range(720):
                for x in range(1280):
                    i=y*w+x
                    pixels.extend((30,244,175) if i in surviving else (255,66,90) if i in owned else bytes(v//2 for v in baseline[4*i:4*i+3]))
            png(folder/f"{label}-isolated-coverage.png",pixels)
        finally:
            r.RemoveReplacement(ps)
            r.FreeTargetResource(marker)
        assert at(eid,targets[0])==baseline and read(depth)==baseDepth
        assert [digest(read(t)) for t in targets]==nativeHashes
        return dict(capture=file,draw=eid,consumer=light,ps=str(ps),rt0=str(targets[0]),depth=str(depth),face_payload=str(targets[6]),
            marked=len(owned),outside=outside,marker_remaining_at_lighting=len(surviving),
            samples=[dict(x=x,y=y,marked=y*w+x in owned,remaining=y*w+x in surviving) for x,y in probes],
            native_depth_equal=True,native_mrt_restore_equal=True)
    finally:
        r.Shutdown()
        cap.Shutdown()
try:
    results=[]
    for case in cases:
        results.append(run(*case))
        (folder/"isolated-evidence.json").write_text(json.dumps(results,indent=2))
    os._exit(0)
except Exception:
    (folder/"isolated-error.txt").write_text(traceback.format_exc())
    os._exit(1)
