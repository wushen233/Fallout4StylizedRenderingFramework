import json, os, traceback, hashlib
from pathlib import Path
import renderdoc as rd

folder=Path(os.environ["F4SRF_OUT"])
try:
    cap=rd.OpenCaptureFile()
    assert cap.OpenFile(os.environ["F4SRF_RDC"],"",None).OK()
    result, replay=cap.OpenCapture(rd.ReplayOptions(),None)
    assert result.OK()
    textures={str(t.resourceId):t for t in replay.GetTextures()}
    names={r.resourceId:r.name for r in replay.GetResources()}
    report={"captures":[]}
    def sample(eid,rid,filename=None):
        replay.SetFrameEvent(eid,True)
        t=textures["ResourceId::"+str(rid)]
        data=bytes(replay.GetTextureData(t.resourceId,rd.Subresource(0,0,0)))
        coords=[(500,340),(482,322),(530,451)]
        row=dict(event=eid,resource=rid,extent=[t.width,t.height],format=t.format.Name(),sha256=hashlib.sha256(data).hexdigest())
        if len(data)==t.width*t.height*4:
            row["probe_bytes"]={str((x,y)):list(data[4*(y*t.width+x):4*(y*t.width+x)+4]) for x,y in coords}
            row["nonzero_rgb"]=sum(any(data[i:i+3]) for i in range(0,len(data),4))
        if filename:
            save=rd.TextureSave()
            save.resourceId=t.resourceId
            save.destType=rd.FileType.PNG
            save.alpha=rd.AlphaMapping.Discard
            assert replay.SaveTexture(save,str(folder/filename)).OK()
            row["png"]=filename
            row["alpha"]="Discard"
        report["captures"].append(row)
        return data
    a=sample(17968,46141)
    b=sample(17969,46141,"head-payload-after.png")
    report["head_native_payload_changed_pixels"]=sum(a[i:i+4]!=b[i:i+4] for i in range(0,len(a),4))
    clothBefore=sample(16316,978)
    clothAfter=sample(16317,978)
    report["outfit_native_albedo_changed_pixels"]=sum(clothBefore[i:i+4]!=clothAfter[i:i+4] for i in range(0,len(clothAfter),4))
    shoeBefore=sample(17158,978)
    shoeAfter=sample(17159,978)
    state=replay.GetPipelineState()
    reflection=state.GetShaderReflection(rd.ShaderStage.Pixel)
    targets=replay.GetDisassemblyTargets(True)
    text=replay.DisassembleShader(state.GetGraphicsPipelineObject(),reflection,targets[0])
    (folder/"shoe-ps-disassembly.txt").write_text(text)
    report["shoe_shader"]={"resource":str(state.GetShader(rd.ShaderStage.Pixel)),"discard_lines":[x.strip() for x in text.splitlines() if "discard" in x.lower()]}
    report["outfit_probe_albedo_survives_later_writes"]=False
    def flatten(actions):
        for x in actions:
            yield x
            yield from flatten(x.children)
    firstLight=None
    composite=None
    for ac in flatten(replay.GetRootActions()):
        if ac.eventId<39500 or not ac.flags & rd.ActionFlags.Drawcall:
            continue
        replay.SetFrameEvent(ac.eventId,False)
        state=replay.GetPipelineState()
        name=names.get(state.GetShader(rd.ShaderStage.Pixel),"")
        if not firstLight and "DFLight.PS" in name:
            firstLight=ac.eventId
        if "DFComposite.PS" in name and state.GetOutputTargets()[0].resource != rd.ResourceId.Null():
            composite=(ac.eventId,str(state.GetOutputTargets()[0].resource))
    if firstLight:
        final=sample(firstLight,978,"albedo-at-lighting.png")
        sample(firstLight,46141,"face-payload-at-lighting.png")
        assert len(shoeBefore)==len(shoeAfter)==len(final)==1920*1080*4
        overlay=bytearray()
        differences=0
        survivors=0
        for y in range(720):
            for x in range(1280):
                i=4*(1920*y+x)
                pre=shoeBefore[i:i+4]
                post=shoeAfter[i:i+4]
                lit=final[i:i+4]
                changed=pre!=post
                same=post==lit
                differences+=changed
                survivors+=changed and same
                overlay.extend((45,240,190) if changed and same else (250,85,55) if changed else bytes(int(v*.52) for v in lit[:3]))
        (folder/"shoe-albedo-difference.ppm").write_bytes(b"P6\n1280 720\n255\n"+overlay)
        report["shoe_albedo_observed_changes"] = differences
        report["shoe_albedo_unchanged_at_lighting"] = survivors
        ii=4*(451*1920+530)
        report["outfit_probe_albedo_survives_later_writes"]=clothBefore[ii:ii+4]!=clothAfter[ii:ii+4] and clothAfter[ii:ii+4]==final[ii:ii+4]
    if composite:
        sample(composite[0],int(composite[1].split("::")[-1]),"composite-before-presentation.png")
    (folder/"evidence.json").write_text(json.dumps(report,indent=2))
    replay.Shutdown()
    cap.Shutdown()
    os._exit(0)
except Exception:
    (folder/"error.txt").write_text(traceback.format_exc())
    os._exit(1)
