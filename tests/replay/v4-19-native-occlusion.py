import hashlib,json,os,struct,traceback,zlib
from pathlib import Path
import renderdoc as rd

folder=Path(os.environ["F4SRF_OUT"])
capture=Path(os.environ["F4SRF_RDC"])

def png(path,pixels):
    w,h=1280,720
    def chunk(k,v):
        return struct.pack(">I",len(v))+k+v+struct.pack(">I",zlib.crc32(k+v))
    raw=b"".join(b"\0"+pixels[y*w*3:(y+1)*w*3] for y in range(h))
    path.write_bytes(b"\x89PNG\r\n\x1a\n"+chunk(b"IHDR",struct.pack(">IIBBBBB",w,h,8,2,0,0,0))+chunk(b"IDAT",zlib.compress(raw))+chunk(b"IEND",b""))

try:
    cap=rd.OpenCaptureFile()
    assert cap.OpenFile(str(capture),"",None).OK()
    result,r=cap.OpenCapture(rd.ReplayOptions(),None)
    assert result.OK()
    tex={str(t.resourceId):t for t in r.GetTextures()}
    albedo=tex["ResourceId::978"].resourceId
    dsv=tex["ResourceId::911"].resourceId
    def read(rid):
        return bytes(r.GetTextureData(rid,rd.Subresource(0,0,0)))
    output=r.CreateOutput(rd.CreateHeadlessWindowingData(1920,1080),rd.ReplayOutputType.Texture)
    def native_overlay(event):
        r.SetFrameEvent(event,True)
        state=r.GetPipelineState()
        targets=[v.resource for v in state.GetOutputTargets()]
        assert len(targets)==8 and targets[0]==albedo and state.GetDepthTarget().resource==dsv
        baseline=[hashlib.sha256(read(x)).hexdigest() for x in [*targets,dsv]]
        config=rd.TextureDisplay()
        config.resourceId=albedo
        config.overlay=rd.DebugOverlay.Depth
        output.SetTextureDisplay(config)
        output.Display()
        overlay=output.GetDebugOverlayTexID()
        assert overlay!=rd.ResourceId.Null()
        data=read(overlay)
        samples=[]
        for x,y in [(482,660),(550,680),(480,703),(500,340)]:
            stride=len(data)//(1920*1080)
            i=(y*1920+x)*stride
            samples.append(list(data[i:i+stride]))
        (folder/f"overlay-{event}-sample.json").write_text(json.dumps({"length":len(data),"samples":samples}))
        r.SetFrameEvent(event,True)
        assert [hashlib.sha256(read(x)).hexdigest() for x in [*targets,dsv]]==baseline
        return data
    shoe=native_overlay(17159)
    later=native_overlay(17495)
    stride=len(shoe)//(1920*1080)
    assert len(shoe)==len(later)
    def color(data,i):
        raw=data[i*stride:(i+1)*stride]
        return struct.unpack("<4e",raw) if stride==8 else raw
    def covered(data,i):
        pix=color(data,i)
        return pix[1]>pix[0] and pix[1]>pix[2]
    report={"shoe":17159,"later_body_material":17495,"gbuffer_and_dsv_preserved":True,"stride":stride,"probes":[]}
    for x,y in [(482,660),(550,680),(480,703),(500,340)]:
        i=y*1920+x
        s=covered(shoe,i)
        l=covered(later,i)
        report["probes"].append(dict(x=x,y=y,shoe_depth_overlay=s,later_depth_overlay=l,shoe_after_two_events=s and not l))
    pixels=bytearray()
    for y in range(720):
        for x in range(1280):
            i=y*1920+x
            s,l=covered(shoe,i),covered(later,i)
            pixels.extend((255,80,60) if s and l else (30,244,175) if s else (0,0,0))
    png(folder/"two-writer-diagnostic.png",pixels)
    skin=read(tex["ResourceId::43886"].resourceId)
    report["later_bc7_first_mip_sha256"]=hashlib.sha256(skin).hexdigest()
    report["later_bc7_first_mip_bytes"]=len(skin)
    (folder/"v19-native-overlay.json").write_text(json.dumps(report,indent=2))
    output.Shutdown()
    r.Shutdown()
    cap.Shutdown()
    os._exit(0)
except Exception:
    (folder/"v19-native-overlay.error").write_text(traceback.format_exc())
    os._exit(1)
