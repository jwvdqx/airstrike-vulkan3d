#!/usr/bin/env python3
"""Recovered Alpha 3 native Vulkan scene compiler. No GL or game modifications."""
import argparse, io, json, pathlib, re, struct, sys, zipfile
import numpy as np
from PIL import Image
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[2]/'modern'))
from remaster_assets import entries,parse_model
HEADER=struct.Struct('<8s8I48f'); MODEL=struct.Struct('<5I16f128s128s'); CHUNK=struct.Struct('<5I')

def need(ok,msg):
    if not ok: raise ValueError(msg)
def name(b): return b.split(b'\0',1)[0].decode('ascii').lower().replace('\\','/')
def frame(path):
    b=pathlib.Path(path).read_bytes(); need(len(b)>=HEADER.size,'truncated frame'); h=HEADER.unpack_from(b)
    magic,ver,hs,w,height,nv,ni,nm,flags=h[:9]
    need(magic==b'ASVKFRM\0' and ver==1 and hs==232 and w==33 and height in (129,257,513) and nv==w*height and ni==(height-1)*66 and nm<=3584,'bad frame header')
    need(len(b)==hs+nv*24+ni*4+nm*MODEL.size,'bad frame length')
    p=np.frombuffer(b,'<f4',nv*3,hs).reshape(nv,3);n=np.frombuffer(b,'<f4',nv*3,hs+nv*12).reshape(nv,3);idx=np.frombuffer(b,'<u4',ni,hs+nv*24).reshape(-1,66)
    want=np.arange(nv,dtype=np.uint32).reshape(height,w);need(np.array_equal(idx[:,::2],want[1:]) and np.array_equal(idx[:,1::2],want[:-1]),'bad strip topology');need(np.isfinite(p).all() and np.isfinite(n).all() and np.isfinite(h[9:]).all(),'bad terrain/camera floats')
    models=[MODEL.unpack_from(b,hs+nv*24+ni*4+i*MODEL.size) for i in range(nm)]
    for m in models:
        need(m[0]<3 and 0<m[3]<1024 and np.isfinite(m[5:21]).all() and b'\0' in m[-2] and b'\0' in m[-1],'invalid model record')
    return h,p,n,idx,models

def read_tiles(path,max_tile,stamp):
    textures={};tiles={}
    with open(path,'rb') as f:
        need(f.read(8)==b'ASTXV2\0\0','bad texture sidecar magic')
        need(stamp&0x80000000 and f.read(4)==struct.pack('<I',stamp),'sidecar does not belong to this frame')
        while True:
            b=f.read(CHUNK.size);need(len(b)==CHUNK.size,'incomplete sidecar')
            kind,a,c,d,size=CHUNK.unpack(b)
            if kind==255:
                need((a,c,d,size)==(0,0,0,0) and not f.read(1),'bad sidecar terminator');break
            if kind==1:
                need(1<=a<=128 and a not in textures and 1<=c<=1024 and 1<=d<=1024 and size==c*d*4,'bad texture chunk')
                b=f.read(size);need(len(b)==size,'truncated texture');textures[a]=Image.frombytes('RGBA',(c,d),b)
            elif kind==2:
                need(a<max_tile and a not in tiles and c in textures and d<=3 and size==297*8,'bad tile chunk')
                b=f.read(size);need(len(b)==size,'truncated UVs');uv=np.frombuffer(b,'<f4').reshape(297,2);need(np.isfinite(uv).all() and np.max(np.abs(uv))<1e5,'bad UVs');tiles[a]=(c,d,uv)
            else: raise ValueError('unknown sidecar chunk')
    return textures,tiles

def assets(archive,overrides):
    a={n:d for n,d,_ in entries(archive)}
    for path in overrides:
        with zipfile.ZipFile(path) as z:
            for info in z.infolist():
                n=info.filename.lower().replace('\\','/')
                if n.startswith('data/') and n.endswith(('.mdl','.tga')):
                    a[n[5:]]=z.read(info)
    return a

def resolve(a,n,relative=''):
    n=n.lower().replace('\\','/').removeprefix('data/')
    if n in a:return n
    base=n.rsplit('/',1)[-1]; local=relative.rsplit('/',1)[0]+'/'+base if relative else ''
    if local in a:return local
    found=[k for k in a if k.rsplit('/',1)[-1]==base]
    return found[0] if len(found)==1 else None

def tris(rows):
    j=np.arange(64);return np.stack([rows[:,j+(j&1)],rows[:,j+1-(j&1)],rows[:,j+2]],axis=-1).reshape(-1)

def compile_scene(args, asset_db=None, mesh_cache=None, image_cache=None, quiet=False):
    if mesh_cache is None: mesh_cache={}
    if image_cache is None: image_cache={}
    h,p,n,idx,models=frame(args.frame); a=assets(args.assets,args.overrides) if asset_db is None else asset_db; tile_tex,tiles=read_tiles(args.tiles,len(idx)//8,h[8]) if args.tiles else ({},{})
    layers=[Image.new('RGBA',(args.size,args.size),'white')]; cache={}; vv=[];ii=[]; translucent=[]; count=0; report={'captured_tiles':len(tiles),'total_tiles':len(idx)//8,'models_in_capture':len(models),'models_rendered':0,'alpha_models':0,'additive_models':0,'skipped_models':{},'preview_texture':args.preview_texture}
    masks=set(re.findall(r'"([^"\n]+\.tga)"',(pathlib.Path(__file__).resolve().parents[2]/'modern/cutout_material.h').read_text()))
    def layer(key,image):
        if key not in cache:
            bytes_per_layer=sum(max(1,args.size>>m)**2*4 for m in range(args.size.bit_length()))
            need(len(layers)+1<=256 and (len(layers)+1)*bytes_per_layer<=192*1024**2, 'texture layer/memory budget exceeded; lower --size')
            rgba=image.convert('RGBA')
            if rgba.size!=(args.size,args.size):
                rgba=rgba.resize((args.size,args.size),Image.Resampling.LANCZOS)
            cache[key]=len(layers);layers.append(rgba)
        return cache[key]
    def image_for(key):
        if key not in image_cache:
            with Image.open(io.BytesIO(a[key])) as im: image_cache[key]=im.convert('RGBA').transpose(Image.Transpose.FLIP_TOP_BOTTOM)
        return image_cache[key]
    preview=-1
    if args.preview_texture:
        t=resolve(a,args.preview_texture);need(t is not None,'preview texture not found');preview=layer(t,image_for(t))
    def add(pos,norm,uv,mat,ind,depth=0.):
        nonlocal count
        v=np.column_stack([pos,norm,uv,np.tile(mat,(len(pos),1))]).astype('<f4');need(np.isfinite(v).all() and len(v)+count<=3000000,'scene vertex budget or nonfinite data')
        vv.append(v);indices=(ind.astype(np.uint32)+count).astype('<u4');count+=len(v)
        if mat[1]>=2:translucent.append((depth,indices))
        else:ii.append(indices)
    for tile in range(len(idx)//8):
        lo=tile*8*33; pos=p[lo:lo+297]; normal=n[lo:lo+297]; ind=tris(idx[tile*8:tile*8+8])-lo
        if tile in tiles:
            tex,wrap,uv=tiles[tile];l=layer(('terrain',tex),tile_tex[tex]);mat=(l,0,wrap&1,(wrap>>1)&1)
        else: uv=pos[:,:2]/160.;mat=(preview,0,1,1)
        add(pos,normal,uv,mat,ind)
    view=np.array(h[9:25]).reshape(4,4).T
    for m in models:
        queue,flags,blend,mid,tid=m[:5];path=name(m[-2]);skin=name(m[-1]);key=resolve(a,path)
        reason=None
        if not key:reason='missing/ambiguous model'
        elif flags & (0x1000|0x4000|0x10000):reason='special geometry pending'
        elif '/shell' in path and blend==2:reason='animated energy shell pending'
        elif flags & 4 and not(blend==2 and '/weapons/' in path):reason='special/no-depth geometry'
        else:
            try:
                if key not in mesh_cache:
                    v,uv,faces,norm,_=parse_model(a[key])
                    pairs=np.stack([faces[:,:3].ravel(),faces[:,3:].ravel()],axis=1);unique,ind=np.unique(pairs,axis=0,return_inverse=True)
                    mesh_cache[key]=(v[unique[:,0]],uv[unique[:,1]],norm[unique[:,0]],ind)
                v,uv,norm,ind=mesh_cache[key]; t=resolve(a,skin,key) if skin else resolve(a,name(a[key][12:76]),key)
                if not t:reason='missing/ambiguous texture'
                elif blend not in (0,1,2):reason='unsupported blend mode'
                else:
                    transform=np.array(m[5:21],dtype=np.float64).reshape(4,4).T;need(np.isfinite(transform).all() and np.allclose(transform[3],[0,0,0,1]),'invalid model transform')
                    normal_matrix=np.linalg.inv(transform[:3,:3]).T
                    pos=v@transform[:3,:3].T+transform[:3,3];nn=norm@normal_matrix.T;nn/=np.maximum(np.linalg.norm(nn,axis=1,keepdims=True),1e-10)
                    l=layer(t,image_for(t)) if t not in cache else cache[t]
                    mode=1 if t.rsplit('/',1)[-1] in masks and blend<=1 else 2 if blend==1 else 3 if blend==2 else 0
                    depth=-float(view[2,:3]@pos.mean(axis=0)+view[2,3])
                    add(pos,nn,uv,(l,mode,1,1),ind,depth);report['models_rendered']+=1
                    if mode==2:report['alpha_models']+=1
                    if mode==3:report['additive_models']+=1
            except (ValueError,UnicodeError,np.linalg.LinAlgError,OSError) as e:
                if 'budget' in str(e):raise
                reason='unsupported mesh/material/transform'
        if reason:report['skipped_models'][reason]=report['skipped_models'].get(reason,0)+1
    ordered=sorted(translucent,key=lambda x:-x[0]);report["transparent_depth_order"]=[{"eye_depth":d,"index_count":len(ind)} for d,ind in ordered]
    vertices=np.concatenate(vv);indices=np.concatenate(ii+[ind for _,ind in ordered]);mips=args.size.bit_length();need(len(indices)<=12000000,'index budget')
    with open(args.out,'wb') as f:
        f.write(struct.pack('<8s6I',b'ASVKS3\0\0',3,len(vertices),len(indices),len(layers),args.size,mips));f.write(vertices.tobytes());f.write(indices.tobytes())
        for mip in range(mips):
            sz=max(1,args.size>>mip)
            for im in layers:f.write((im if mip==0 else im.resize((sz,sz),Image.Resampling.BOX)).tobytes())
    report.update(vertices=len(vertices),triangles=len(indices)//3,layers=len(layers),texture_size=args.size,mip_levels=mips)
    pathlib.Path(str(args.out)+'.json').write_text(json.dumps(report,indent=2)+'\n')
    if not quiet:print(json.dumps(report,indent=2))
    return report

if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('frame');ap.add_argument('assets',help='original data.zip with pak0/1/2');ap.add_argument('out');ap.add_argument('--tiles');ap.add_argument('--overrides',action='append',default=[]);ap.add_argument('--preview-texture',help='explicit approximate material for uncaptured tiles');ap.add_argument('--size',type=int,choices=(128,256,512,1024),default=1024);compile_scene(ap.parse_args())
