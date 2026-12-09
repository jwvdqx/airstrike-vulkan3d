#!/usr/bin/env python3
"""Experimental local capture bridge: game remains in OpenGL. Linux preview."""
import argparse, pathlib, subprocess, tempfile, time, struct, threading, queue, sys
from types import SimpleNamespace
from compile_scene import assets, compile_scene

def stamp(data, offset):
    return struct.unpack_from("<I",data,offset)[0]

def read_pair(directory):
    f=(directory/"v17-stream-frame.asvk").read_bytes()
    t=(directory/"v17-stream-terrain.astx").read_bytes()
    if len(f)<232 or len(t)<12 or f[:8]!=b"ASVKFRM\0" or t[:8]!=b"ASTXV2\0\0" or stamp(f,36)!=stamp(t,8):
        raise ValueError("incomplete or mismatched capture")
    return f,t,stamp(f,36)

def quote(p):
    # std::quoted compatible, not shell escaping.
    return '"'+str(p).replace('\\','\\\\').replace('"','\\"')+'"'

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--game",type=pathlib.Path,required=True)
    ap.add_argument("--assets",type=pathlib.Path,required=True)
    ap.add_argument("--build",type=pathlib.Path,required=True)
    ap.add_argument("--overrides",action="append",default=[])
    ap.add_argument("--size",type=int,choices=(128,256,512,1024),default=256)
    ap.add_argument("--headless",action="store_true")
    ap.add_argument("--frames",type=int,default=0,help="stop after N distinct snapshots; 0 waits continuously")
    ap.add_argument("--output",type=pathlib.Path,help="optional PPM output overwritten each frame")
    ap.add_argument("--idle-timeout",type=float,default=120)
    a=ap.parse_args()
    if a.frames<0 or a.idle_timeout<=0:ap.error("invalid limits")
    db=assets(a.assets,a.overrides);meshes={};images={}
    cmd=[str((a.build/"asvk-render").resolve()),"--stream",str((a.build/"terrain.vert.spv").resolve()),str((a.build/"terrain.frag.spv").resolve())]
    if not a.headless:cmd.append("--window")
    if a.output:cmd.extend(["--output",str(a.output.resolve())])
    p=subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,bufsize=1)
    lines=queue.Queue()
    def reader():
        for line in p.stdout:
            print(line,end="",flush=True)
            if line.startswith("ASVK_FRAME_OK "):lines.put(line)
        lines.put(None)
    thread=threading.Thread(target=reader,daemon=True);thread.start()
    count=0;last=None;last_activity=time.monotonic()
    print("Waiting for sampled capture; OpenGL remains active.",flush=True)
    try:
        with tempfile.TemporaryDirectory(prefix="asvk-stream-") as tmp:
            d=pathlib.Path(tmp); fp=d/"frame.asvk"; tp=d/"terrain.astx"; sp=d/"scene.asvs"
            while not a.frames or count<a.frames:
                if p.poll() is not None:raise RuntimeError("preview renderer exited")
                if time.monotonic()-last_activity>a.idle_timeout:raise TimeoutError("no new valid capture")
                try:f,t,current=read_pair(a.game)
                except (OSError,ValueError,struct.error):time.sleep(.1);continue
                if current==last:time.sleep(.05);continue
                fp.write_bytes(f);tp.write_bytes(t)
                opts=SimpleNamespace(frame=fp,tiles=tp,out=sp,assets=a.assets,overrides=a.overrides,size=a.size,preview_texture=None)
                try:report=compile_scene(opts,db,meshes,images,quiet=True)
                except (OSError,ValueError,struct.error) as e:
                    # Do not feed malformed or mismatched snapshots to Vulkan.
                    print("Dropped capture:",e,flush=True);last=current;continue
                p.stdin.write(quote(fp)+" "+quote(sp)+"\n");p.stdin.flush()
                ack=lines.get(timeout=60)
                if ack is None:raise RuntimeError("renderer ended before acknowledging frame")
                count+=1;last=current;last_activity=time.monotonic()
                print(f"Preview frame {count}: {report['models_rendered']}/{report['models_in_capture']} models; {len(meshes)} cached meshes; {len(images)} cached textures",flush=True)
    except KeyboardInterrupt:
        print("Preview stopped. Original game remains active.")
    except (OSError,RuntimeError,TimeoutError,queue.Empty) as e:
        print("Vulkan preview stopped; OpenGL remains active:",e,file=sys.stderr);return 1
    finally:
        try:p.stdin.close()
        except OSError:pass
        try:p.wait(timeout=5)
        except subprocess.TimeoutExpired:p.terminate();p.wait(timeout=5)
        thread.join(timeout=1)
    return 0 if p.returncode==0 else 1

if __name__=="__main__":sys.exit(main())
