#pragma once
#include "frame.hpp"
#include <algorithm>
struct SceneVertex {float p[3],n[3],uv[2],mat[4];};
static_assert(sizeof(SceneVertex)==48,"scene ABI");
struct Scene {std::vector<SceneVertex> vertices;std::vector<uint32_t> indices;std::vector<uint8_t> texels;uint32_t layers=1,size=1,mips=1;};
inline uint64_t textureBytes(uint32_t size,uint32_t layers,uint32_t mips){uint64_t sum=0;for(uint32_t i=0;i<mips;i++){uint64_t s=std::max(1u,size>>i);sum+=s*s*layers*4;}return sum;}
inline Scene readScene(const char* path){
    std::ifstream f(path,std::ios::binary|std::ios::ate);require(bool(f),"cannot open scene");auto length=f.tellg();f.seekg(0);auto read=[&](void* p,size_t n){require(bool(f.read(static_cast<char*>(p),n)),"truncated scene");};
    char magic[8];uint32_t h[6];read(magic,8);read(h,sizeof h);require(((!std::memcmp(magic,"ASVKS2\0",8)&&h[0]==2)||(!std::memcmp(magic,"ASVKS3\0",8)&&h[0]==3)),"invalid scene magic/version");
    Scene s;s.layers=h[3];s.size=h[4];s.mips=h[5];require(h[1]>0&&h[1]<=3000000&&h[2]>0&&h[2]<=12000000&&h[2]%3==0&&s.layers>=1&&s.layers<=256&&s.size>=1&&s.size<=1024&&!(s.size&(s.size-1)),"bad scene dimensions");uint32_t expected=1;for(auto z=s.size;z>1;z>>=1)expected++;require(s.mips==expected,"bad mip count");auto bytes=textureBytes(s.size,s.layers,s.mips);require(bytes<=192ull*1024*1024&&length==std::streamoff(32+uint64_t(h[1])*48+uint64_t(h[2])*4+bytes),"bad scene size");
    s.vertices.resize(h[1]);s.indices.resize(h[2]);s.texels.resize(size_t(bytes));read(s.vertices.data(),s.vertices.size()*48);read(s.indices.data(),s.indices.size()*4);read(s.texels.data(),s.texels.size());
    for(auto& v:s.vertices){for(float x:v.p)require(std::isfinite(x)&&std::abs(x)<1e7f,"invalid position");for(float x:v.n)require(std::isfinite(x),"invalid normal");for(float x:v.uv)require(std::isfinite(x)&&std::abs(x)<1e6f,"invalid UV");require(std::isfinite(v.mat[0])&&v.mat[0]>=-1&&v.mat[0]<float(s.layers)&&std::floor(v.mat[0])==v.mat[0],"bad texture layer");require(v.mat[1]>=0&&v.mat[1]<=float(h[0]==3?3:1)&&std::floor(v.mat[1])==v.mat[1],"bad material mode");for(int k=2;k<4;k++)require(v.mat[k]==0||v.mat[k]==1,"bad material flags");}
    for(size_t i=0;i<s.indices.size();i++){auto j=s.indices[i];require(j<s.vertices.size(),"bad scene index");if(i%3)require(!std::memcmp(s.vertices[j].mat,s.vertices[s.indices[i-i%3]].mat,16),"triangle material mismatch");}return s;
}
inline Scene fallbackScene(const Frame& f){Scene s;s.vertices.resize(f.vertices.size());for(size_t i=0;i<s.vertices.size();i++){auto& v=s.vertices[i];std::copy_n(f.vertices[i].p,3,v.p);std::copy_n(f.vertices[i].n,3,v.n);v.mat[0]=-1;v.mat[2]=v.mat[3]=1;}s.indices=f.triangles;s.texels={255,255,255,255};return s;}
struct DrawRange {uint32_t first,count,mode;};
inline std::vector<DrawRange> drawRanges(const Scene& s){
 std::vector<DrawRange> out; bool transparent=false;
 for(uint32_t i=0;i<s.indices.size();i+=3){uint32_t mode=uint32_t(s.vertices[s.indices[i]].mat[1]);if(mode<2)mode=0;
 require(!(transparent&&mode==0),"opaque geometry after transparency");transparent|=mode>=2;
 if(out.empty()||out.back().mode!=mode)out.push_back({i,3,mode});else out.back().count+=3;}return out;
}

// Reorder only transparent triangles. Opaque/cutout order remains unchanged.
// Eye space -Z is forward in the captured OpenGL camera.
inline void sortTransparency(Scene& s,const float* view){
    struct Tri {uint32_t a,b,c;double depth;};
    std::vector<uint32_t> opaque;opaque.reserve(s.indices.size());
    std::vector<Tri> transparent;
    for(size_t i=0;i<s.indices.size();i+=3){
        uint32_t a=s.indices[i],b=s.indices[i+1],c=s.indices[i+2];
        if(s.vertices[a].mat[1]<2){opaque.insert(opaque.end(),{a,b,c});continue;}
        double d=0;
        for(auto index:{a,b,c}){const auto& p=s.vertices[index].p;
            d-=double(view[2])*p[0]+double(view[6])*p[1]+double(view[10])*p[2]+view[14];}
        transparent.push_back({a,b,c,d});
    }
    std::stable_sort(transparent.begin(),transparent.end(),[](const Tri& a,const Tri& b){return a.depth>b.depth;});
    for(auto t:transparent)opaque.insert(opaque.end(),{t.a,t.b,t.c});
    s.indices.swap(opaque);
}
