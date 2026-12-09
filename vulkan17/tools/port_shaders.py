#!/usr/bin/env python3
"""Generate explicit Vulkan GLSL, std140 ABI metadata and SPIR-V from remaster sources."""
import argparse,json,pathlib,re,subprocess
ROOT=pathlib.Path(__file__).resolve().parents[1]
PROGRAMS={k:(k+'.vert',k+'.frag') for k in ('terrain','object','effect','fog','water','projectile_depth')}
PROGRAMS.update({k:('fog.vert',k+'.frag') for k in ('terrain_composite','ao','aa','test_shadow_filter')})
PROGRAMS.update({'bloom':('fog.vert','bloom.frag'),'display':('fog.vert','display.frag'),'ui':('ui.vert','ui.frag')})
INCLUDES={k.upper():k+'.glsl' for k in ('lighting','surface','sun','atmosphere','volume','particle_volume','shadow','vfx')}
DECL=re.compile(r'\buniform\s+(\w+)\s+([^;]+);')
IO=re.compile(r'^\s*(flat\s+)?(in|out)\s+(\w+)\s+([^;]+);',re.M)
ITEM=re.compile(r'^(\w+)(?:\[(\d+)\])?$')
COMPAT=[('mat4','legacyModelView',0),('mat4','legacyProjection',0),('mat4','legacyProjectionInverse',0),('mat4','legacyMVP',0),('mat3','legacyNormalMatrix',0),('mat4','legacyTextureMatrix',2),('vec4','legacyFogColor',0),('vec4','legacyFogParams',0),('vec4','modernTuning',0)]
ATTR=[('vec4','legacyVertex'),('vec3','legacyNormal'),('vec4','legacyVertexColor'),('vec4','legacyTexCoord0'),('vec4','legacyTexCoord1'),('vec4','legacyTexCoord2'),('vec4','instanceCenter'),('vec4','instanceMeta'),('vec4','instanceColor'),('float','instanceProxy')]
REPLACE={'gl_Vertex':'legacyVertex','gl_Normal':'legacyNormal','gl_Color':'legacyVertexColor','gl_MultiTexCoord0':'legacyTexCoord0','gl_MultiTexCoord1':'legacyTexCoord1','gl_MultiTexCoord2':'legacyTexCoord2','gl_ModelViewMatrix':'legacyModelView','gl_ProjectionMatrix':'legacyProjection','gl_ProjectionMatrixInverse':'legacyProjectionInverse','gl_ModelViewProjectionMatrix':'legacyMVP','gl_NormalMatrix':'legacyNormalMatrix','gl_TextureMatrix':'legacyTextureMatrix','gl_VertexID':'gl_VertexIndex','gl_FragColor':'outColor'}
LIMITS={'lightCount':32,'dynamicShadowCount':4,'cloudShadowCount':16,'particleLightCount':12,'cloudRotorCount':4,'volumeCount':12,'wakeCount':8,'washCount':8,'splashCount':12,'fixtureCount':4,'transitionCount':64}

def fields(typ,items):
    for raw in items.split(','):
        m=ITEM.fullmatch(raw.strip())
        if not m:raise ValueError(raw)
        yield typ,m[1],int(m[2] or 0)

def expand(src,file):
    s=(src/file).read_text()
    for key,inc in INCLUDES.items():
        marker='// @'+key+'@'
        if marker in s:s=s.replace(marker,(src/inc).read_text())
    local='#define LOCAL_SHADOW_FRAGMENT' in s
    s=re.sub(r'#ifdef LOCAL_SHADOW_FRAGMENT\n(.*?)#else\n(.*?)#endif',lambda m:m[1 if local else 2],s,flags=re.S)
    s=re.sub(r'^\s*#(?:version|define LOCAL_SHADOW_FRAGMENT)[^\n]*','',s,flags=re.M)
    s=re.sub(r'/\*.*?\*/|//[^\n]*','',s,flags=re.S)
    return s

def collect(s):
    return [f for m in DECL.finditer(s) for f in fields(*m.groups())]

def merge(seq):
    out={}
    for t,n,a in seq:
        if n in out and out[n]!=(t,n,a):raise ValueError('conflicting uniform '+n)
        out[n]=(t,n,a)
    return list(out.values())

def align(n,a):return (n+a-1)//a*a

def layout(fields_):
    offset=0;result=[]
    for t,n,a in fields_:
        size,base={'float':(4,4),'int':(4,4),'vec2':(8,8),'vec3':(12,16),'vec4':(16,16),'mat3':(48,16),'mat4':(64,16)}[t]
        stride=align(size,16) if a else 0
        offset=align(offset,16 if a else base)
        result.append(dict(name=n,type=t,count=a,offset=offset,array_stride=stride,matrix_stride=16 if t.startswith('mat') else 0))
        offset+=stride*a if a else size
    return result,align(offset,16)

def generate(src,out,program,modernize):
    v,f=(expand(src,file) for file in PROGRAMS[program]);all_fields=merge(COMPAT+collect(v)+collect(f))
    ub=[x for x in all_fields if not x[0].startswith('sampler')];samplers=[x for x in all_fields if x[0].startswith('sampler')]
    meta,total=layout(ub)
    def decl(t,n,a):return f'{t} {n}'+(f'[{a}]' if a else '')+';'
    block='layout(std140,set=0,binding=0) uniform LegacyState {\n'+'\n'.join(f'    layout(offset={m["offset"]}) '+decl(m['type'],m['name'],m['count']) for m in meta)+'\n};\n'
    vs_out={n:(t,bool(q)) for m in IO.finditer(v) for q,d,t,names in [m.groups()] if d=='out' for _,n,_ in fields(t,names)}
    fs_in={n:(t,bool(q)) for m in IO.finditer(f) for q,d,t,names in [m.groups()] if d=='in' for _,n,_ in fields(t,names)}
    for n,value in fs_in.items():
        if vs_out.get(n)!=value:raise ValueError(f'{program}: varying mismatch {n}')
    locations={n:i for i,n in enumerate(vs_out)}
    def stage(s,vert):
        used={n for _,n,_ in collect(s)}
        s=DECL.sub('',s)
        def io(m):
            q,d,t,names=m.groups();result=[]
            for _,n,a in fields(t,names):
                if vert and d=='in':continue
                result.append(f'layout(location={locations[n]}) {q or ""}{d} '+decl(t,n,a))
            return '\n'.join(result)
        s=IO.sub(io,s)
        for k,value in REPLACE.items():s=re.sub(r'\b'+k+r'\b',value,s)
        for k,value in {'color':'legacyFogColor','end':'legacyFogParams.y','scale':'legacyFogParams.z','density':'legacyFogParams.w'}.items():s=s.replace('gl_Fog.'+k,value)
        s=s.replace('ftransform()','(legacyMVP*legacyVertex)')
        s=re.sub(r"\bpatch\b","legacyPatch",s)
        if modernize:
            for count,limit in LIMITS.items():s=re.sub(r'(<\s*)'+count+r'\b',rf'\g<1>clamp({count},0,{limit})',s)
            s=s.replace('vec4 q=dynamicShadowMatrices[face]', 'if(face<0||face>=8)return 1.0;\n        vec4 q=dynamicShadowMatrices[face]')
            s=s.replace('normalize(mat3(objectWorld)*legacyNormal)','normalize(transpose(inverse(mat3(objectWorld)))*legacyNormal)')
            if program=='water' and not vert:
                s=s.replace('return normalize(vec3(-g*fade,1.0));', '''vec2 k=vec2(.79,-.61),j=vec2(-.57,-.92);
    float footprint=max(length(dFdx(p)),length(dFdy(p)));
    float micro=1.-smoothstep(.35,1.7,footprint);
    g+=clamp(modernTuning.x,0.,1.)*micro*(k*.016*cos(dot(p,k)+t*2.3)+j*.012*cos(dot(p,j)-t*1.9));
    return normalize(vec3(-g*fade,1.0));''')
                s=s.replace('vec3 shine=vec3(0.0);vec3 h=sunDir.xyz+v;', 'float variance=max(dot(dFdx(n),dFdx(n)),dot(dFdy(n),dFdy(n)));\n    vec3 shine=vec3(0.0);vec3 h=sunDir.xyz+v;')
                s=s.replace('float glint=pow(max(dot(n,normalize(h)),0.0),160.0);', '''float exponent=160./(1.+clamp(modernTuning.y,0.,1.)*160.*variance);
        float glint=pow(max(dot(n,normalize(h)),0.0),exponent)*sqrt(exponent/160.);''')
        if vert:
            s=re.sub(r'\bvoid\s+main\s*\(', 'void legacyMain(',s,count=1)
            s+='\nvoid main(){legacyMain();gl_Position.z=(gl_Position.z+gl_Position.w)*0.5;}\n'
            pre='\n'.join(f'layout(location={i}) in {t} {n};' for i,(t,n) in enumerate(ATTR) if re.search(r'\b'+n+r'\b',s))+'\n'
        else:pre='layout(location=0) out vec4 outColor;\n'
        sam='\n'.join(f'layout(set=0,binding={i+1}) uniform '+decl(t,n,a) for i,(t,n,a) in enumerate(samplers) if n in used)
        return '#version 450\n// Generated; logical GL row order; Vulkan 0..1 clip depth.\n'+block+pre+sam+'\n'+s
    for ext,s in [('vert',v),('frag',f)]: (out/f'{program}.{ext}').write_text(stage(s,ext=='vert'))
    used_attrs=[dict(type=t,name=n,location=i) for i,(t,n) in enumerate(ATTR) if re.search(r'layout\(location='+str(i)+r'\) in '+t+' '+n+r';',(out/f'{program}.vert').read_text())]
    return dict(ubo_size=total,uniforms=meta,samplers=[dict(name=n,type=t,binding=i+1) for i,(t,n,a) in enumerate(samplers)],attributes=used_attrs,varyings=locations)

def main():
    p=argparse.ArgumentParser();p.add_argument('--source',type=pathlib.Path,default=ROOT/'legacy');p.add_argument('--out',type=pathlib.Path,required=True);p.add_argument('--compiler',default='glslangValidator');p.add_argument('--validator',default='spirv-val');p.add_argument('--strict-parity',action='store_true');p.add_argument('--program',action='append',choices=tuple(PROGRAMS));a=p.parse_args();a.out.mkdir(parents=True,exist_ok=True)
    manifest={}
    for program in a.program or PROGRAMS:
        manifest[program]=generate(a.source,a.out,program,not a.strict_parity)
        for ext in ('vert','frag'):
            path=a.out/f'{program}.{ext}';spv=path.with_suffix(path.suffix+'.spv')
            subprocess.run([a.compiler,'-V','--target-env','vulkan1.0',str(path),'-o',str(spv)],check=True)
            subprocess.run([a.validator,'--target-env','vulkan1.0',str(spv)],check=True)
        subprocess.run([a.compiler,'-V','--target-env','vulkan1.0','-l',str(a.out/f'{program}.vert'),str(a.out/f'{program}.frag'),'-o',str(a.out/f'{program}.linked.spv')],check=True)
    (a.out/'abi.json').write_text(json.dumps(manifest,indent=2)+'\n')
if __name__=='__main__':main()
