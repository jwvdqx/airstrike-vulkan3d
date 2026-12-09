#!/usr/bin/env python3
"""Render neutral geometry under opposing sun directions; check linear-light contrast."""
import os,pathlib,struct,subprocess,sys
b=pathlib.Path(sys.argv[1])
frame=bytearray((b/'synthetic.asvk').read_bytes())
# ASVK header: 40 bytes, two mat4 (128 bytes), then sunDir.
struct.pack_into('<4f',frame,168,0,0,-1,0)
(b/'natural-away.asvk').write_bytes(frame)
env=dict(os.environ,ASVK_LIGHTING='natural')
def render(frame,name):
    out=b/(name+'.ppm')
    p=subprocess.run([str(b/'asvk-render'),str(frame),str(b/'terrain.vert.spv'),str(b/'terrain.frag.spv'),str(out),str(b/'synthetic.asvs')],env=env,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,check=True)
    assert 'Validation Error' not in p.stdout and 'VUID-' not in p.stdout,p.stdout
    magic,dims,maxval,data=out.read_bytes().split(b'\n',3)
    w,h=map(int,dims.split())
    assert magic==b'P6' and maxval==b'255'
    # Center is an unobstructed opaque green texel.
    i=(h//2*w+w//2)*3
    return tuple(data[i:i+3])
front=render(b/'synthetic.asvk','natural-front')
away=render(b/'natural-away.asvk','natural-away')
assert all(a>b for a,b in zip(front,away)),(front,away)
assert 35<=away[1]<=60 and 75<=front[1]<=100,(front,away)
print('PASS natural lighting: direct sun',front,'opposing sun',away)
