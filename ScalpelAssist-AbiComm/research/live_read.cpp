#define NOMINMAX
#include <Windows.h>
#include <iostream>
#include <iomanip>
#include <vector>
#include "../src/kernel_memory.hpp"
int wmain(int argc,wchar_t**argv) {try {if(argc<4)return 2;scalpel::KernelMemoryReader r(wcstoul(argv[1],nullptr,0));auto a=_wcstoui64(argv[2],nullptr,0);auto n=wcstoul(argv[3],nullptr,0);if(!a)a=r.image_base();std::vector<unsigned char>b(n);r.bytes(a,b.data(),n);std::cout<<std::hex<<"base="<<r.image_base()<<" address="<<a<<'\n';for(unsigned i=0;i<n;i+=4){float f{};unsigned u{};memcpy(&u,b.data()+i,std::min(4ul,n-i));memcpy(&f,&u,4);std::cout<<std::hex<<a+i<<" "<<u<<std::dec<<" "<<f<<'\n';}return 0;}catch(const std::exception&e){std::cerr<<e.what();return 1;}}

