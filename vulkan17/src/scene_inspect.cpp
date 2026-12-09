#include "scene.hpp"
#include <iostream>
int main(int argc,char**argv){try{require(argc==2,"usage: asvk-scene-inspect scene.asvs");auto s=readScene(argv[1]);auto ranges=drawRanges(s);std::cout<<s.vertices.size()<<" vertices, "<<s.indices.size()/3<<" triangles, "<<s.layers<<" texture layers, "<<s.mips<<" mip levels\n";for(auto r:ranges)std::cout<<"mode="<<r.mode<<" first="<<r.first<<" triangles="<<r.count/3<<"\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
