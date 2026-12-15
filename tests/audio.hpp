// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Adapted for local, internal chip tests; no ABI 1 module required.
#include "runtime.hpp"
#include "nessie.hpp"
#include <iostream>
#include <numeric>
#include <span>
#include <utility>
namespace qa {
using Events=std::vector<AyEvent>;
using Audio=std::vector<float>;
struct Module {
    const AyApi* api=aychip::Device<nessie::Nessie>::api(1);
};
struct Instance {
    const AyApi& api;
    void* data;
    Instance(const Module& m,U sr):api(*m.api),data(api.create(sr)){check(data,"create reference");}
    ~Instance(){api.destroy(data);}
    Instance(const Instance&)=delete;
    Instance& operator=(const Instance&)=delete;
    Bytes save()const{
        Bytes out(api.save(data,nullptr,0));
        check(!out.empty() && api.save(data,out.data(),U(out.size()))==out.size(),"save chip");
        return out;
    }
};
// Offline differential probe only: wrap the original internal chip bytes.
// Neither the editor nor the production loader accepts raw 1.0 files.
inline Bytes fromChip(const Bytes& legacy){
    Bytes bytes(legacy.size()+20);auto* p=bytes.data();
    aychip::put(p,0x3253454e);aychip::put(p,1);aychip::put(p,0);aychip::put(p,U(legacy.size()));
    std::memcpy(p,legacy.data(),legacy.size());p+=legacy.size();
    aychip::put(p,aychip::hash({bytes.data(),bytes.size()-4}));
    return bytes;
}
inline AyEvent on(U lane=0,float pitch=69,U frame=0,U id=1,float velocity=1) {
    return {frame,AY_ON,lane,id,0,pitch,velocity,0};
}
inline AyEvent off(U lane,U frame,U id=1){return {frame,AY_OFF,lane,id,0,0,0,0};}
inline AyEvent glide(U lane,U frame,U length,float target,U id=1){
    return {frame,AY_GLIDE,lane,id,length,target,0,0};
}
inline AyEvent edit(U lane,U id,float value,U frame=0){return {frame,AY_PARAMETER,lane,id,0,value,0,0};}
inline AyEvent reg(U address,U byte,U frame=0){return {frame,AY_WRITE,AY_GLOBAL,address,0,float(byte),0,0};}
inline void set(Instance& s,U lane,U id,float value){
    check(s.api.set(s.data,lane,id,value)==AY_OK,"setting rejected");
}
inline float get(Instance& s,U lane,U id){
    float out;
    check(s.api.get(s.data,lane,id,&out)==AY_OK,"read rejected");return out;
}
inline void patch(Instance& s,U lane,U id){
    check(s.api.patch(s.data,lane,id)==AY_OK,"preset rejected");
}
inline Audio render(Instance& s,U frames,const Events& score,std::vector<U> blocks={256}) {
    Audio out(2*frames,42.f);
    U cursor=0,it=0;
    for(U pos=0;pos<frames;){
        U n=std::min(blocks[it++%blocks.size()],frames-pos);
        check(n && n<=256,"test block error");
        AyEvent e[256]{};
        U count=0;
        while(cursor<score.size() && score[cursor].frame<pos+n){
            check(count<256 && score[cursor].frame>=pos,"bad test event");
            e[count]=score[cursor++];e[count++].frame-=pos;
        }
        check(s.api.render(s.data,out.data()+pos*2,n,e,count)==AY_OK,"render failed");
        pos+=n;
    }
    for(float sample:out) check(std::isfinite(sample) && std::abs(sample)<=1,"nonfinite or unfilled");
    return out;
}
inline double rms(const Audio& data,U first=0,U end=0,U side=0){
    if(!end) end=U(data.size()/2);
    check(first<end && end*2<=data.size() && side<=1,"bad RMS range");
    double total=0;
    for(U i=first;i<end;i++) { double x=data[2*i+side];total+=x*x;}
    return std::sqrt(total/(end-first));
}
// Projection at physical frequency; no assumption about cycles per block.
inline double magnitude(const Audio& data,U rate,double hz,U first,U end,U side=0) {
    check(first<end && end*2<=data.size() && side<=1,"bad DFT range");
    double a=0,b=0,w=6.283185307179586*hz/rate;
    double x=1,y=0,c=std::cos(w),s=std::sin(w);
    for(U i=first;i<end;i++) {
        a+=x*data[2*i+side];b+=y*data[2*i+side];
        double xx=x*c-y*s;y=x*s+y*c;x=xx;
    }
    return 2*std::hypot(a,b)/(end-first);
}
inline double peak(const Audio& samples,U rate,double expected,U first=0,U end=0) {
    if(!end) end=U(samples.size()/2);
    double best=0,result=0;
    for(int i=-24;i<=24;i++) {
        double f=expected+i*.125;
        auto amp=magnitude(samples,rate,f,first,end);
        if(amp>best){best=amp;result=f;}
    }
    check(best>.002,"no fundamental");
    return result;
}
inline int run(int argc,char** argv,void (*test)(const Module&)) {
    try {
        (void)argc;(void)argv;test(Module{});
        return 0;
    } catch (const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
}
