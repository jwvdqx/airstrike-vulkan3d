#pragma once
#include "../../modern/v17_capture_format.h"
#include <vector>
#include <fstream>
#include <stdexcept>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <array>
#include <algorithm>
struct Vertex {float p[3], n[3];};
struct Frame {V17Header h{};std::vector<Vertex> vertices;std::vector<uint32_t> strips;std::vector<uint32_t> triangles;std::vector<V17Model> models;};
inline void require(bool yes,const char* why){if(!yes)throw std::runtime_error(why);}
inline Frame readFrame(const char* path){
    std::ifstream f(path,std::ios::binary|std::ios::ate);require(bool(f),"cannot open capture");auto size=f.tellg();f.seekg(0);
    Frame a;auto read=[&](void* p,size_t n){if(n)require(bool(f.read(static_cast<char*>(p),n)),"truncated capture");};read(&a.h,sizeof a.h);auto& h=a.h;
    require(!std::memcmp(h.magic,"ASVKFRM",8)&&h.version==1&&h.headerBytes==sizeof h,"unsupported capture header");
    require(h.width==33&&(h.height==129||h.height==257||h.height==513)&&h.vertexCount==h.width*h.height&&h.indexCount==(h.height-1)*66&&h.modelCount<=3584,"invalid capture counts");
    require(size==std::streamoff(sizeof h+uint64_t(h.vertexCount)*24+uint64_t(h.indexCount)*4+uint64_t(h.modelCount)*sizeof(V17Model)),"capture length mismatch");
    for(auto p:{h.view,h.projection})for(int i=0;i<16;i++)require(std::isfinite(p[i]),"nonfinite camera");
    for(auto p:{h.sunDir,h.sunColor,h.fogColor,h.fogParams})for(int i=0;i<4;i++)require(std::isfinite(p[i]),"nonfinite environment");
    std::vector<float> xyz(h.vertexCount*3),norm(xyz.size());read(xyz.data(),xyz.size()*4);read(norm.data(),norm.size()*4);a.vertices.resize(h.vertexCount);
    for(size_t i=0;i<a.vertices.size();i++)for(int k=0;k<3;k++){require(std::isfinite(xyz[3*i+k])&&std::abs(xyz[3*i+k])<1e6f&&std::isfinite(norm[3*i+k])&&std::abs(norm[3*i+k])<10.f,"invalid vertex");a.vertices[i].p[k]=xyz[3*i+k];a.vertices[i].n[k]=norm[3*i+k];}
    a.strips.resize(h.indexCount);read(a.strips.data(),a.strips.size()*4);
    for(uint32_t y=0;y<h.height-1;y++){
        const uint32_t* s=a.strips.data()+y*66;
        for(uint32_t x=0;x<33;x++){uint32_t top=y*33+x;require(s[x*2]==top+33&&s[x*2+1]==top,"unknown native strip topology");}
        for(uint32_t j=0;j<64;j++){a.triangles.push_back(s[j+(j&1)]);a.triangles.push_back(s[j+1-(j&1)]);a.triangles.push_back(s[j+2]);}
    }
    a.models.resize(h.modelCount);read(a.models.data(),a.models.size()*sizeof(V17Model));
    for(const auto& m:a.models){require(m.queue<3&&m.modelId>0&&m.modelId<1024&&std::memchr(m.model,0,128)&&std::memchr(m.texture,0,128),"invalid model record");for(float f:m.transform)require(std::isfinite(f),"nonfinite transform");}
    return a;
}
inline std::array<float,16> multiply(const float* a,const float* b){std::array<float,16> c{};for(int col=0;col<4;col++)for(int row=0;row<4;row++)for(int k=0;k<4;k++)c[4*col+row]+=a[4*k+row]*b[4*col+k];return c;}
inline std::array<float,16> vulkanProjection(const float* gl){float correction[16]={1,0,0,0, 0,-1,0,0, 0,0,.5f,0, 0,0,.5f,1};return multiply(correction,gl);}
