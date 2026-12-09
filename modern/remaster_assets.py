"""Read-only subset of the recovered remaster asset tools for scene compilation."""
import struct, zipfile
import numpy as np

def need(ok,msg):
    if not ok: raise ValueError(msg)

def entries(archive):
    with zipfile.ZipFile(archive) as z:
        for i in range(3):
            b=z.read(f'data/pak{i}.apk')
            need(len(b)>=1040,'truncated archive')
            magic, marker, off, count=struct.unpack_from('<4I',b)
            need((magic,marker)==(0x3f800000,0x9999) and 1040<=off<=len(b) and off+count*76==len(b),'invalid archive header')
            key=b[16:1040]; table=bytes(v^key[j%1024] for j,v in enumerate(b[off:]))
            for j in range(count):
                r=table[j*76:j*76+76]; name=r[:64].split(b'\0')[0].decode('ascii').replace('\\','/').lower(); pos,size,enc=struct.unpack_from('<III',r,64)
                need(name and not name.startswith('/') and '..' not in name.split('/') and 1040<=pos<=off and pos+size<=off and enc in (0,1),'invalid archive record')
                d=b[pos:pos+size]
                if enc:d=bytes(v^key[k%1024] for k,v in enumerate(d))
                yield name,d,enc

def parse_model(d):
    if len(d)<120 or struct.unpack_from('<4sII',d)!=(b'MDL!',2,1):raise ValueError('not a supported static normal mesh')
    nv,nu,nf,nn,nt=struct.unpack_from('<5I',d,76)
    if not (0<nv<=1024 and 0<nu<=65535 and 0<nf<=65535 and nn==nv and len(d)==120+12*nv+8*nu+12*nf+12*nn+56*nt):raise ValueError('unrecognized mesh layout')
    p=120; v=np.frombuffer(d,'<f4',nv*3,p).reshape(-1,3).astype(float);p+=nv*12
    uv=np.frombuffer(d,'<f4',nu*2,p).reshape(-1,2).astype(float);p+=nu*8
    f=np.frombuffer(d,'<u2',nf*6,p).reshape(-1,6).astype(int);p+=nf*12
    n=np.frombuffer(d,'<f4',nn*3,p).reshape(-1,3).astype(float);p+=nn*12
    if f[:,:3].max()>=nv or f[:,3:].max()>=nu or not all(np.isfinite(a).all() for a in (v,uv,n)):raise ValueError('invalid geometry')
    return v,uv,f,n,d[p:]
