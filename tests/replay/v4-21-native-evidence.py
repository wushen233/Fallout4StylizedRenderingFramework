import hashlib,json,os,re,traceback
from pathlib import Path
import renderdoc as rd
folder=Path(os.environ["F4SRF_OUT"])
root=Path(os.environ["F4SRF_CAPTURE_DIR"])
cases=[
 ("dev138","182641",17159),
 ("dev140","185400",16811),
 ("dev142","193711",18986),
 ("dev143","200708",18870),
]
def run(tag, suffix, eid):
 cap=rd.OpenCaptureFile()
 assert cap.OpenFile(str(root/f"Fallout4_OG_0.6.0.0_20261204_{suffix}_capture.rdc"),"",None).OK()
 result,r=cap.OpenCapture(rd.ReplayOptions(),None)
 assert result.OK()
 try:
    r.SetFrameEvent(eid,True)
    p=r.GetPipelineState()
    idx=p.GetIBuffer()
    data=bytes(r.GetBufferData(idx.resourceId,idx.byteOffset,30120*idx.byteStride))
    assert len(data)==60240
    digest=lambda b:hashlib.sha256(b).hexdigest()
    evidence={"eid":eid,"index_id":str(idx.resourceId),"index_offset":idx.byteOffset,"indices_sha256":digest(data)}
    if tag!="dev143":return evidence
    tex={t.resourceId:t for t in r.GetTextures()}
    names={x.resourceId:x.name for x in r.GetResources()}
    dsv=p.GetDepthTarget().resource
    vp=p.GetViewport(0)
    sc=p.GetScissor(0)
    evidence.update(viewport=[vp.x,vp.y,vp.width,vp.height,vp.minDepth,vp.maxDepth],
      scissor=[sc.x,sc.y,sc.width,sc.height],scissor_enabled=r.GetD3D11PipelineState().rasterizer.state.scissorEnable,
      dsv=str(dsv), allocation=[tex[dsv].width,tex[dsv].height],dsv_format=tex[dsv].format.Name())
    vs=p.GetShaderReflection(rd.ShaderStage.Vertex)
    shader=r.DisassembleShader(p.GetGraphicsPipelineObject(),vs,r.GetDisassemblyTargets(True)[0])
    evidence["skin_cb_declarations"]=[line.strip() for line in shader.splitlines() if re.search(r"cb(?:9|10)\[",line) and "dcl_constantbuffer" in line]
    mesh=r.GetPostVSData(0,0,rd.MeshDataStage.VSOut)
    evidence["post_vs"]={"num_indices":mesh.numIndices,"stride":mesh.vertexByteStride}
    sf=r.GetStructuredFile()
    def walk(actions):
      for action in actions:
        yield action
        yield from walk(action.children)
    actions=list(walk(r.GetRootActions()))
    clears=[]
    for ac in actions:
      if ac.eventId<eid or not ac.flags & rd.ActionFlags.ClearDepthStencil: continue
      for ev in ac.events:
        chunk=sf.chunks[ev.chunkIndex]
        if "ClearDepthStencilView" not in chunk.name: continue
        fields={}
        for i in range(chunk.NumChildren()):
          child=chunk.GetChild(i)
          fields[child.name]=str(child.data.basic.u)
        clears.append({"eid":ac.eventId,"copyDestination":str(ac.copyDestination),"fields_u64":fields})
    evidence["clears"]=clears
    depth_view=p.GetDepthTarget()
    evidence["dsv_view_format"]=depth_view.format.Name()
    def surface(event,resource):
      r.SetFrameEvent(event,True)
      return bytes(r.GetTextureData(resource,rd.Subresource(0,0,0)))
    before=surface(27428,dsv)
    after=surface(27429,dsv)
    evidence["clear_depth_bytes"]={"stride":len(before)//(1920*1080),"before_sha256":digest(before),"after_sha256":digest(after)}
    if len(before)==len(after)==1920*1080*4:
      evidence["clear_depth_bytes"]["changed_low_24_bits"]=sum(before[i:i+3]!=after[i:i+3] for i in range(0,len(before),4))
      evidence["clear_depth_bytes"]["changed_high_8_bits"]=sum(before[i+3]!=after[i+3] for i in range(0,len(before),4))
    evidence["canonical"]={"dispatch":26974,"source":"ResourceId::551","output":"ResourceId::27247"}
    evidence["swap_candidates"]=[{"name":names.get(t.resourceId,""),"extent":[t.width,t.height],"resource":str(t.resourceId)} for t in tex.values() if "swap" in names.get(t.resourceId,"").lower() or "backbuffer" in names.get(t.resourceId,"").lower()]
    for ac in actions:
      if ac.eventId<26965 or not ac.flags & rd.ActionFlags.Drawcall:continue
      r.SetFrameEvent(ac.eventId,False)
      p=r.GetPipelineState()
      if "DFLight.PS" not in names.get(p.GetShader(rd.ShaderStage.Pixel),""):continue
      evidence["lighting"]={"eid":ac.eventId,"dsv":str(p.GetDepthTarget().resource)}
      # Raw D3D11 PS slots, including canonical depth when bound by the substrate.
      d=r.GetD3D11PipelineState()
      evidence["ps_state_members"]=[n for n in dir(d.pixelShader) if not n.startswith("_")]
      break
    return evidence
 finally:
    r.Shutdown()
    cap.Shutdown()
try:
 existing=folder/"evidence.json"
 result=json.loads(existing.read_text()) if existing.is_file() and os.environ.get("F4SRF_LATEST_ONLY") else {}
 for case in cases[-1:] if os.environ.get("F4SRF_LATEST_ONLY") else cases:
   result[case[0]]=run(*case)
   (folder/"evidence.json").write_text(json.dumps(result,indent=2))
 os._exit(0)
except Exception:
 (folder/"error.txt").write_text(traceback.format_exc())
 os._exit(1)
