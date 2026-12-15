// SPDX-License-Identifier: AGPL-3.0-only
#include "audio.hpp"
#include <limits>
#include <set>
#include <cstring>

namespace {
using namespace qa;
void word(Bytes& data,U at,U v){
    check(at+4<=data.size(),"word out of range");
    uint8_t* p=data.data()+at;aychip::put(p,v);
}
void seal(Bytes& bytes){
    word(bytes,U(bytes.size()-4),aychip::hash({bytes.data(),bytes.size()-4}));
}
void verify(const AyPluginV2& p){
    check(p.parameter_count==59 && !p.create(7999) && !p.create(192001),"processor limits");
    qa::Device b(p),clone(p);
    auto factory=b.save();
    check(factory.size()==18988,"unexpected patch size");
    const auto nan=std::numeric_limits<float>::quiet_NaN();
    std::set<U> ids;
    for(U i=0;i<p.parameter_count;++i){
        auto& param=p.parameters[i];
        check(param.id && ids.insert(param.id).second && !param.lanes && param.name &&
              b.get(param.id)==param.initial,"bad initial value or ambiguous ID");
        check(p.set(b.data,param.id,nan)==AY_INVALID && p.set(b.data,param.id,param.maximum+1)==AY_INVALID,
              "bad param accepted");
        if(param.flags&AY_DISCRETE)check(p.set(b.data,param.id,param.minimum+.5f)==AY_INVALID,"fraction accepted");
    }
    check(b.save()==factory,"failed set changed patch");
    for(U i=0;i<p.parameter_count;++i){
        auto& param=p.parameters[i];
        for(float x:{param.minimum,param.maximum}){
            b.set(param.id,x);
            auto bytes=b.save();clone.load(bytes);
            check(clone.save()==bytes && clone.get(param.id)==x,"parameter not recalled");
        }
    }
    Instance a(Module{},48000);
    patch(a,4,15);
    std::array<uint8_t,4081> pad{};
    for(U i=0;i<4;i++){
        set(a,4,18,float(i));
        for(U j=0;j<pad.size();j++)pad[j]=uint8_t(7*i+j*29);
        check(a.api.sample(a.data,pad.data(),U(pad.size()))==AY_OK,"DPCM pad rejected");
    }
    set(a,0,128,-36);set(a,0,143,36);set(a,1,159,9);
    auto legacy=a.save();
    b.load(fromChip(legacy));
    auto original=b.save();
    check(original.size()==legacy.size()+20 && !std::memcmp(original.data()+16,legacy.data(),legacy.size()),"DPCM or macro changed");
    check(b.get(1101)==0 && b.get(1102)==0,"modified macros marked factory");
    b.set(1101,4);check(b.get(1101)==4,"factory reset");
    b.set(2004,0);check(b.get(1101)==0,"user control did not invalidate name");
    b.load(original);
    Bytes dst(original.size()+32,0xfa);
    check(!p.save(b.data,dst.data(),U(original.size()-1)) && dst==Bytes(dst.size(),0xfa),"short write");
    U rejects=0;
    auto bad=[&](const Bytes& bytes){
        check(p.load(b.data,bytes.data(),U(bytes.size()))==AY_INVALID && b.save()==original,"bad state accepted or mutated live");
        ++rejects;
    };
    bad(legacy);bad({});bad(Bytes(AY_MAX_STATE+1,0));bad(Bytes(original.begin(),original.end()-1));
    for(auto at:{0u,4u,8u,12u,16u,20u,24u,28u,36u,72u,16383u,18987u}){
        auto copy=original;copy[at]^=1;bad(copy);
    }
    for(U route:{5u,6u,7u,8u,32u,0x2000u,0xffffffffu}){
        auto copy=original;word(copy,8,route);seal(copy);bad(copy);
    }
    for(U at:{0u,4u,8u,12u,16u,20u,24u,28u,44u,48u,52u,56u}){
        auto copy=legacy;word(copy,at,0x7fc00000);seal(copy);bad(fromChip(copy));
    }
    auto duplicate=legacy;
    std::memcpy(duplicate.data()+32,duplicate.data()+20,12);seal(duplicate);bad(fromChip(duplicate));
    auto stale=original;stale[64]^=5;seal(stale);bad(stale);
    // A malformed event at the tail of a block must not apply its valid prefix.
    std::array<float,512> out{};
    for(AyEvent e:{reg(0x4015,31),on(16),on(0,128),on(0,60,0,0),edit(AY_GLOBAL,1000,1),
                   edit(0,1,1),edit(AY_GLOBAL,1,nan),edit(AY_GLOBAL,1101,5),glide(0,0,0,66)}){
        out.fill(1);
        AyEvent events[]{edit(AY_GLOBAL,1,.25f),e};
        AyBlockV2 block{sizeof(block),256,0,nullptr,out.data(),events,2,0};
        check(p.process(b.data,&block)==AY_INVALID && b.save()==original &&
              std::all_of(out.begin(),out.end(),[](float v){return v==0;}),"invalid block mutated state");
    }
    std::cout<<p.parameter_count<<" parameters, "<<rejects<<" rejected imports, 4x4081 bytes, bad blocks atomic\n";
}
}
int main(int argc,char** argv){
    try{
        qa::check(argc==2,"pass module");qa::Library module(argv[1]);
        verify(module.plugin());return 0;
    } catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
