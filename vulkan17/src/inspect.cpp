#include "frame.hpp"
#include <iostream>
int main(int argc,char** argv){try{require(argc==2,"usage: asvk-inspect frame.asvk");auto f=readFrame(argv[1]);std::cout<<f.h.width<<"x"<<f.h.height<<" vertices="<<f.vertices.size()<<" triangles="<<f.triangles.size()/3<<" model instances="<<f.models.size()<<"\n";return 0;}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}}
