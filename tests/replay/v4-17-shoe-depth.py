import os,json,traceback
from pathlib import Path
import renderdoc as rd
folder=Path(os.environ["F4SRF_OUT"])
try:
 cap=rd.OpenCaptureFile()
 assert cap.OpenFile(os.environ["F4SRF_RDC"],"",None).OK()
 result,r=cap.OpenCapture(rd.ReplayOptions(),None)
 assert result.OK()
 r.SetFrameEvent(17159,True)
 p=r.GetD3D11PipelineState()
 om=p.outputMerger
 evidence={}
 for name,o in [("depth",om.depthStencilState),("blend",om.blendState),("raster",p.rasterizer.state)]:
  evidence[name]={n:getattr(o,n) for n in dir(o) if not n.startswith("_") and isinstance(getattr(o,n), (str,bool,int,float)) and n!="thisown"}
 (folder/"shoe-om.json").write_text(json.dumps(evidence,indent=2))
 output=r.CreateOutput(rd.CreateHeadlessWindowingData(1920,1080),rd.ReplayOutputType.Texture)
 texture=next(t.resourceId for t in r.GetTextures() if str(t.resourceId)=="ResourceId::978")
 config=rd.TextureDisplay()
 config.resourceId=texture
 config.overlay=rd.DebugOverlay.Depth
 output.SetTextureDisplay(config)
 output.Display()
 overlay=output.GetDebugOverlayTexID()
 assert overlay!=rd.ResourceId.Null()
 save=rd.TextureSave()
 save.resourceId=overlay
 save.destType=rd.FileType.PNG
 assert r.SaveTexture(save,str(folder/"shoe-native-depth-overlay.png")).OK()
 output.Shutdown()
 r.Shutdown()
 cap.Shutdown()
 os._exit(0)
except Exception:
 (folder/"depth-error.txt").write_text(traceback.format_exc())
 os._exit(1)
