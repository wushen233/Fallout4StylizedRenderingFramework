import json,os,traceback
from pathlib import Path
import renderdoc as rd
out=Path(os.environ["F4SRF_OUT"])
try:
 cap=rd.OpenCaptureFile()
 assert cap.OpenFile(os.environ["F4SRF_RDC"],"",None).OK()
 result,r=cap.OpenCapture(rd.ReplayOptions(),None)
 assert result.OK()
 action=next(a for a in r.GetRootActions() if a.eventId==25710)
 sf=r.GetStructuredFile()
 entries=[]
 for event in action.events:
    chunk=sf.chunks[event.chunkIndex]
    if "ClearDepthStencilView" not in chunk.name:
        continue
    entries.append({chunk.GetChild(i).name:int(chunk.GetChild(i).data.basic.u) for i in range(chunk.NumChildren())})
 assert entries
 (out/"dev142-clear.json").write_text(json.dumps({"event":25710,"destination":str(action.copyDestination),"calls":entries},indent=2))
 r.Shutdown()
 cap.Shutdown()
 os._exit(0)
except Exception:
 (out/"dev142-clear.error").write_text(traceback.format_exc())
 os._exit(1)
