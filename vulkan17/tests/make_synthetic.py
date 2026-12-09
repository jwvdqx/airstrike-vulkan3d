#!/usr/bin/env python3
"""Generate a wholly synthetic terrain and material/depth fixture (no game assets)."""
import pathlib, struct, sys
out=pathlib.Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
w,h=33,129
identity=[1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]
xyz=[c for y in range(h) for x in range(w) for c in (x/16-1,y/64-1,0.)]
norm=[0.,0.,1.]*(w*h)
strips=[i for y in range(h-1) for x in range(w) for i in ((y+1)*w+x,y*w+x)]
header=struct.pack('<8s8I48f',b'ASVKFRM\0',1,232,w,h,w*h,len(strips),0,0,*identity,*identity,0,0,1,0,0.62,0.62,0.62,0,0.1,0.15,0.2,1,0,0,0,0)
(out/'synthetic.asvk').write_bytes(header+struct.pack(f'<{len(xyz)}f',*xyz)+struct.pack(f'<{len(norm)}f',*norm)+struct.pack(f'<{len(strips)}I',*strips))
verts=[]; indices=[]
def quad(x0,y0,x1,y1,z,layer,mode):
    n=len(verts);verts.extend((x,y,z,0,0,1,u,v,layer,mode,0,0) for x,y,u,v in ((x0,y0,0,0),(x1,y0,1,0),(x1,y1,1,1),(x0,y1,0,1)));indices.extend(n+i for i in (0,1,2,0,2,3))
quad(-.9,-.8,.9,.8,.4,0,0)
quad(-.7,-.6,-.1,.6,.1,1,1)
quad(.1,-.6,.7,.6,.1,2,2)
quad(-.7,-.6,-.1,.6,.2,3,3)
quad(.1,-.6,.7,.6,.2,3,3)
layers=4;size=8; mips=4
tex=bytearray()
for dim in (8,4,2,1):
    for layer in range(layers):
        for y in range(dim):
            for x in range(dim):
                c=((40,100,40,255),(200,30,20,255 if x<dim/2 else 0),(20,40,180,128),(50,20,0,255))[layer]
                tex.extend(c)
(out/'synthetic.asvs').write_bytes(struct.pack('<8s6I',b'ASVKS3\0\0',3,len(verts),len(indices),layers,size,mips)+b''.join(struct.pack('<12f',*v) for v in verts)+struct.pack(f'<{len(indices)}I',*indices)+tex)
