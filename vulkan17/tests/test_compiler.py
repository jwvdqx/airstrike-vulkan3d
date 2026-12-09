#!/usr/bin/env python3
"""Synthetic end-to-end compiler test; includes no proprietary content."""
import io, json, pathlib, struct, subprocess, sys, zipfile
from PIL import Image
out=pathlib.Path(sys.argv[1]); out.mkdir(parents=True,exist_ok=True)
frame=bytearray((out/'synthetic.asvk').read_bytes())
# Four instances of one synthetic static triangle, each with a different mode.
struct.pack_into('<II',frame,32,4,0x80000001)
for i,(blend,skin,z) in enumerate(((0,'plain.tga',.2),(0,'palm.tga',.1),(1,'plain.tga',-.1),(2,'plain.tga',-.3))):
    tr=[1,0,0,0,0,1,0,0,0,0,1,0,0,0,z,1]
    frame.extend(struct.pack('<5I16f128s128s',0,0,blend,i+1,i+1,*tr,b'models/test.mdl',skin.encode()))
(out/'compiler.asvk').write_bytes(frame)
head=bytearray(120);struct.pack_into('<4sII',head,0,b'MDL!',2,1);head[12:21]=b'plain.tga'
struct.pack_into('<5I',head,76,3,3,1,3,0)
mesh=bytes(head)+struct.pack('<9f6f6H9f',-.5,-.5,0,.5,-.5,0,0,.5,0,0,0,1,0,.5,1,0,1,2,0,1,2,*([0,0,1]*3))
def tga(color):
    f=io.BytesIO();Image.new('RGBA',(8,8),color).save(f,format='TGA');return f.getvalue()
def pak(files):
    key=bytes(range(256))*4; data=bytearray(); table=bytearray()
    for name,content in files:
        pos=1040+len(data);data.extend(content);table.extend(struct.pack('<64sIII',name.encode(),pos,len(content),0))
    return struct.pack('<4I',0x3f800000,0x9999,1040+len(data),len(files))+key+data+bytes(v^key[j%1024] for j,v in enumerate(table))
with zipfile.ZipFile(out/'compiler-assets.zip','w') as z:
    z.writestr('data/pak0.apk',pak([('models/test.mdl',mesh),('plain.tga',tga((200,50,50,128))),('palm.tga',tga((20,200,20,255)))]))
    for i in (1,2):z.writestr(f'data/pak{i}.apk',pak([]))
tex=bytes([64,128,64,255])*4
uv=struct.pack('<594f',*([0,0]*297))
tiles=b'ASTXV2\0\0'+struct.pack('<I',0x80000001)+struct.pack('<5I',1,1,2,2,len(tex))+tex+struct.pack('<5I',2,0,1,3,len(uv))+uv+struct.pack('<5I',255,0,0,0,0)
(out/'compiler.astx').write_bytes(tiles)
compiler=pathlib.Path(__file__).resolve().parents[1]/'tools/compile_scene.py'
args=[sys.executable,str(compiler),str(out/'compiler.asvk'),str(out/'compiler-assets.zip'),str(out/'compiler.asvs'),'--tiles',str(out/'compiler.astx'),'--size','128']
subprocess.run(args,check=True)
r=json.loads((out/'compiler.asvs.json').read_text())
assert r['models_rendered']==4 and r['alpha_models']==1 and r['additive_models']==1 and r['captured_tiles']==1
assert r['triangles']==8192+4 and r['layers']==4
depths=[x['eye_depth'] for x in r['transparent_depth_order']]
assert len(depths)==2 and depths==sorted(depths,reverse=True)
(out/'compiler.astx').write_bytes(tiles[:8]+struct.pack('<I',0x80000002)+tiles[12:])
assert subprocess.run(args,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL).returncode!=0
(out/'compiler.astx').write_bytes(tiles)
print('PASS synthetic archive, static mesh, tile association, material modes and depth ordering')
