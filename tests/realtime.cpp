// SPDX-License-Identifier: AGPL-3.0-only
// Compile the actual processor entry in this test so the C++ heap probe also
// sees calls on platforms with per-DLL allocators. Dynamic package tests run
// separately. This does not claim to instrument arbitrary system allocators.
#include "ayplug_v2.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#ifdef _WIN32
#include <malloc.h>
#endif

namespace {
bool observe=false;
unsigned allocations=0, releases=0;
void* reserve(std::size_t count,std::size_t alignment=0) noexcept {
    if(observe)++allocations;
    count=count?count:1;
    if(!alignment)return std::malloc(count);
#ifdef _WIN32
    return _aligned_malloc(count,alignment);
#else
    void* p=nullptr;
    return posix_memalign(&p,alignment,count)==0?p:nullptr;
#endif
}
void drop(void* p,bool aligned=false) noexcept {
    if(p && observe)++releases;
#ifdef _WIN32
    if(aligned){_aligned_free(p);return;}
#else
    (void)aligned;
#endif
    std::free(p);
}
void* checked(std::size_t count,std::size_t alignment=0){
    if(auto* p=reserve(count,alignment))return p;
    throw std::bad_alloc();
}
}
void* operator new(std::size_t n){return checked(n);}
void* operator new[](std::size_t n){return checked(n);}
void* operator new(std::size_t n,const std::nothrow_t&) noexcept{return reserve(n);}
void* operator new[](std::size_t n,const std::nothrow_t&) noexcept{return reserve(n);}
void* operator new(std::size_t n,std::align_val_t a){return checked(n,std::size_t(a));}
void* operator new[](std::size_t n,std::align_val_t a){return checked(n,std::size_t(a));}
void operator delete(void* p) noexcept{drop(p);}
void operator delete[](void* p) noexcept{drop(p);}
void operator delete(void* p,std::size_t) noexcept{drop(p);}
void operator delete[](void* p,std::size_t) noexcept{drop(p);}
void operator delete(void* p,const std::nothrow_t&) noexcept{drop(p);}
void operator delete[](void* p,const std::nothrow_t&) noexcept{drop(p);}
void operator delete(void* p,std::align_val_t) noexcept{drop(p,true);}
void operator delete[](void* p,std::align_val_t) noexcept{drop(p,true);}
void operator delete(void* p,std::size_t,std::align_val_t) noexcept{drop(p,true);}
void operator delete[](void* p,std::size_t,std::align_val_t) noexcept{drop(p,true);}

int main(){
    const auto* api=ayaori_plugin_v2(AY_ABI_V2);
    if(!api)return 1;
    observe=true;
    auto* p=api->create(48000);
    observe=false;
    if(!p || !allocations)return 2; // The hook must observe control-thread setup.
    allocations=releases=0;
    std::array<AyEvent,AY_MAX_EVENTS> events{};
    std::array<float,2*AY_MAX_BLOCK> pcm{};
    for(uint32_t i=0;i<events.size();++i)
        events[i]={i,AY_ON,i%5,i+1,0,float(36+(i%36)),.8f,0};
    events[128]={128,AY_PARAMETER,AY_GLOBAL,1,0,.7f,0,0};
    events[255]={255,AY_PANIC,AY_GLOBAL,0,0,0,0,0};
    AyBlockV2 b{sizeof(b),AY_MAX_BLOCK,0,nullptr,pcm.data(),events.data(),AY_MAX_EVENTS,0};
    bool valid=true,audible=false;
    observe=true;
    for(uint32_t t=0;t<1024;++t){
        if(t%8==0)api->reset(p);
        b.frames=t%4==0?1:t%4==1?17:t%4==2?255:256;
        b.count=b.frames;
        valid&=api->process(p,&b)==AY_OK;
        b.position+=b.frames;
        for(uint32_t j=0;j<2*b.frames;j++){
            valid&=std::isfinite(pcm[j]);
            audible|=std::abs(pcm[j])>.00001f;
        }
    }
    b.reserved=1;
    valid&=api->process(p,&b)==AY_INVALID;
    observe=false;
    api->destroy(p);
    std::printf("1024 blocks, 128 resets, bad-block reject: %u C++ allocations, %u releases\n",
                allocations,releases);
    return valid && audible && !allocations && !releases ? 0 : 3;
}
