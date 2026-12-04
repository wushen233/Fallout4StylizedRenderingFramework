import hashlib,json,os,struct,traceback
from pathlib import Path
import renderdoc as rd

folder=Path(os.environ["F4SRF_OUT"])
capture=Path(os.environ["F4SRF_RDC"])

try:
    cap=rd.OpenCaptureFile()
    assert cap.OpenFile(str(capture),"",None).OK()
    result,r=cap.OpenCapture(rd.ReplayOptions(),None)
    assert result.OK()
    tex={str(t.resourceId):t for t in r.GetTextures()}
    albedo=tex["ResourceId::978"].resourceId
    size=1920*1080
    def read(resource):
        return bytes(r.GetTextureData(resource,rd.Subresource(0,0,0)))
    output=r.CreateOutput(rd.CreateHeadlessWindowingData(1920,1080),rd.ReplayOutputType.Texture)
    def native_overlay(event):
        r.SetFrameEvent(event,True)
        state=r.GetPipelineState()
        targets=[v.resource for v in state.GetOutputTargets()]
        assert len(targets)==8 and targets[0]==albedo
        depth=state.GetDepthTarget().resource
        baseline=[hashlib.sha256(read(x)).hexdigest() for x in [*targets,depth]]
        config=rd.TextureDisplay()
        config.resourceId=albedo
        config.overlay=rd.DebugOverlay.Depth
        output.SetTextureDisplay(config)
        output.Display()
        resource=output.GetDebugOverlayTexID()
        assert resource!=rd.ResourceId.Null()
        data=read(resource)
        assert len(data)==8*size
        r.SetFrameEvent(event,True)
        assert [hashlib.sha256(read(x)).hexdigest() for x in [*targets,depth]]==baseline
        return bytearray(int(g>red and g>b) for red,g,b,a in struct.iter_unpack("<4e",data)),targets[6],str(depth)
    shoe,face,dsv=native_overlay(18986)
    r.SetFrameEvent(18986,True)
    pipe=r.GetPipelineState()
    vs=pipe.GetShader(rd.ShaderStage.Vertex)
    ps=pipe.GetShader(rd.ShaderStage.Pixel)
    reflection=pipe.GetShaderReflection(rd.ShaderStage.Vertex)
    dis=r.DisassembleShader(pipe.GetGraphicsPipelineObject(),reflection,r.GetDisassemblyTargets(True)[0])
    cbs=[line.strip() for line in dis.splitlines() if "dcl_constantbuffer" in line.lower()]
    (folder/"dev142-shoe-vs.txt").write_text(dis)
    mesh=r.GetPostVSData(0,0,rd.MeshDataStage.VSOut)
    postvs={"vertexResource":str(mesh.vertexResourceId),"vertexStride":mesh.vertexByteStride,"indices":mesh.numIndices}
    # The final scene depth equality is a conservative filter. It cannot distinguish
    # later equal-depth writers and is never an engine authorization.
    d=tex[dsv].resourceId
    shoeDepth=read(d)
    names={x.resourceId:x.name for x in r.GetResources()}
    light=0
    for action in r.GetRootActions():
        if action.eventId<40000 or not action.flags & rd.ActionFlags.Drawcall:
            continue
        r.SetFrameEvent(action.eventId,False)
        if "DFLight.PS" in names.get(r.GetPipelineState().GetShader(rd.ShaderStage.Pixel),""):
            light=action.eventId
            break
    assert light
    r.SetFrameEvent(light,True)
    finalDepth=read(d)
    lateDepth=finalDepth
    r.SetFrameEvent(25709,True)
    finalDepth=read(d)
    faceData=read(face)
    stride=len(finalDepth)//size
    assert stride in (4,8) and len(shoeDepth)==len(finalDepth) and len(faceData)==4*size
    packed=bytearray(size)
    for y in range(720):
        for x in range(1280):
            i=y*1920+x
            match=shoeDepth[stride*i:stride*(i+1)]==finalDepth[stride*i:stride*(i+1)]
            packed[i]=int(shoe[i]) | (int(match)<<1) | (int(faceData[i*4+2]==255)<<2)
    (folder/"dev142-shoe-input.bin").write_bytes(packed)
    report={"draw":18986,"first_lighting":light,"vs":str(vs),"ps":str(ps),"dsv":dsv,"face":str(face),
        "vs_cb_slots":cbs,"post_vs":postvs,"depth_stride":stride,"pre_clear_consumer":25709,"clear_event":25710,
        "shoe_depth_matches_at_first_lighting":sum(bool(shoe[i]) and shoeDepth[stride*i:stride*(i+1)]==lateDepth[stride*i:stride*(i+1)] for i in range(size)),"shoe_coverage":sum(shoe),
        "native_mrt_unchanged":True,"gpu_input_sha256":hashlib.sha256(packed).hexdigest(),
        "samples":{str((x,y)):packed[y*1920+x] for x,y in [(480,682),(558,681),(525,343),(579,684)]}}
    (folder/"dev142-evidence.json").write_text(json.dumps(report,indent=2))
    output.Shutdown()
    r.Shutdown()
    cap.Shutdown()
    os._exit(0)
except Exception:
    (folder/"dev142.error").write_text(traceback.format_exc())
    os._exit(1)
