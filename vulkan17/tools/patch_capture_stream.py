#!/usr/bin/env python3
"""Patch the known Alpha 3 capture source for opt-in sampled frame transport."""
from pathlib import Path
import sys
root=Path(sys.argv[1]); p=root/'modern/bridge.c'; q=root/'modern/v17_capture.inc'
b=p.read_text(); c=q.read_text()
def patch(s,old,new):
    if s.count(old)!=1: raise ValueError('unexpected baseline: '+old[:80])
    return s.replace(old,new)
b=patch(b,'static int v17CaptureEnabled;','static int v17CaptureEnabled,v17StreamEvery;')
b=patch(b,'v17CaptureEnabled=setting("VulkanCapture",0)==1;', 'v17StreamEvery=setting("VulkanStream",0)*10;v17CaptureEnabled=setting("VulkanCapture",0)==1||v17StreamEvery>0;')
c=patch(c,'static int v17KeyWasDown,v17Recording;','static int v17KeyWasDown,v17Recording,v17Streaming;\nstatic U v17StreamTick,v17StreamSerial;')
start=c.index('static void *v17Open('); end=c.index('static void v17CloseTextures',start)
c=c[:start]+'''static int v17Path(char *path,const char *name){
    U l=IAT(ModuleFilename,0x4451cc)(0,path,1024);if(!l||l>=1024-64)return 0;while(l&&path[l-1]!='\\\\'&&path[l-1]!='/')l--;
    for(U i=0;;i++){path[l+i]=name[i];if(!name[i])break;}return 1;
}
static void *v17Open(const char *name){
    char path[1024];if(!v17Path(path,name))return 0;
    typedef void*(S *Create)(const char*,U,U,void*,U,U,void*);void *f=IAT(Create,0x44518c)(path,0x40000000,0,0,2,0x80,0);return f==(void*)~0u?0:f;
}
static int v17Publish(const char *from,const char *to){
    typedef I(S *Move)(const char*,const char*,U);static Move move;
    if(!move){void *k=IAT(Module,0x445124)("kernel32.dll");if(k)move=(Move)IAT(Export,0x445128)(k,"MoveFileExA");}
    char a[1024],b[1024];return move&&v17Path(a,from)&&v17Path(b,to)&&move(a,b,1);
}
''' + c[end:]
c=patch(c,'    if(!key)return;\n    int down=(key(0x79)&0x8000)!=0,pressed=down&&!v17KeyWasDown;v17KeyWasDown=down;if(!pressed)return;', '''    int down=key&&(key(0x79)&0x8000)!=0,pressed=down&&!v17KeyWasDown;v17KeyWasDown=down;
    int sample=v17StreamEvery>0&&++v17StreamTick>=(U)v17StreamEvery;
    if(sample)v17StreamTick=0;
    if(!pressed&&!sample)return;
    v17Streaming=!pressed&&sample;''')
c=patch(c,'    v17Header.flags=stamp|0x80000000u;','    if(v17Streaming)stamp=(stamp^++v17StreamSerial)*16777619u;\n    v17Header.flags=stamp|0x80000000u;')
c=patch(c,'v17TextureFile=v17Open("v17-terrain.astx");','v17TextureFile=v17Open(v17Streaming?"v17-stream-terrain.tmp":"v17-terrain.astx");')
c=patch(c,'    log("v17 alpha2: F10 recording native terrain materials and model draw calls");','    if(!v17Streaming)log("v17 alpha2: F10 recording native terrain materials and model draw calls");')
c=patch(c,'    if(v17TextureFile){U end[5]={255,0,0,0,0};if(!v17Write(v17TextureFile,end,sizeof end))log("v17 terrain: incomplete texture capture");v17CloseTextures();}','    int sidecarOK=0;\n    if(v17TextureFile){U end[5]={255,0,0,0,0};sidecarOK=v17Write(v17TextureFile,end,sizeof end);if(!sidecarOK)log("v17 terrain: incomplete texture capture");v17CloseTextures();}\n    if(v17Streaming&&!sidecarOK)return;')
c=patch(c,'void *file=v17Open("v17-frame.asvk");if(!file)return;','void *file=v17Open(v17Streaming?"v17-stream-frame.tmp":"v17-frame.asvk");if(!file)return;')
c=patch(c,'    ((void(*)(const char*,...))0x41e0b0)("v17 alpha2: model calls', '''    if(v17Streaming){
        /* Publish sidecar first, frame last. Stamp validates against concurrent reads. */
        if(ok&&v17Publish("v17-stream-terrain.tmp","v17-stream-terrain.astx"))
            v17Publish("v17-stream-frame.tmp","v17-stream-frame.asvk");
        return;
    }
    ((void(*)(const char*,...))0x41e0b0)("v17 alpha2: model calls''')
p.write_text(b);q.write_text(c)
