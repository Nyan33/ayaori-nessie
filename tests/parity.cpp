// SPDX-License-Identifier: AGPL-3.0-only
#include "audio.hpp"
#include <memory>
#include <cstring>

namespace {
using namespace qa;
Audio runChip(qa::Device& s,U frames,const Events& score){
    Audio out(2*frames,42.f);
    const U layout[]{1,17,255,36,256,2,127};
    for(U pos=0,step=0,cursor=0;pos<frames;){
        U n=std::min(layout[step++%std::size(layout)],frames-pos);
        AyEvent e[256]{};
        U count=0;
        while(cursor<score.size() && score[cursor].frame<pos+n){
            check(count<256 && score[cursor].frame>=pos,"bad test event");
            e[count]=score[cursor++];e[count++].frame-=pos;
        }
        AyBlockV2 b{sizeof(b),n,pos,nullptr,out.data()+pos*2,e,count,0};
        check(s.api.process(s.data,&b)==AY_OK,"ABI2 process");
        pos+=n;
    }
    return out;
}
void parity(const Module& ref,const AyPluginV2& next){
    U cases=0;
    for(U sr:{8000,44100,48000,96000,192000})for(U clock:{0,1}){
        Instance a(ref,sr);
        qa::Device b(next,sr);
        set(a,AY_GLOBAL,2,float(clock));b.set(2,float(clock));
        for(U j=0;j<a.api.patch_count;++j){
            auto& p=a.api.patches[j];
            for(U lane=0;lane<a.api.lane_count;++lane)if(p.lanes&(1u<<lane)){
                patch(a,lane,p.id);b.set(1101+lane,float(p.id));
                const U frames=sr/4;
                const float key=lane==4?36.f:60.f;
                Events score{on(lane,key,3,101,.93f)};
                if(lane<3)score.push_back(glide(lane,frames/9,frames/16,67,101));
                score.push_back(off(lane,frames*2/3,101));
                score.push_back(on(lane,key+2,frames*3/4,102,.72f));
                score.push_back(off(lane,frames-4,102));
                auto old=render(a,frames,score),current=runChip(b,frames,score);
                check(rms(old)>.00001,"silent fixture");
                check(!std::memcmp(old.data(),current.data(),old.size()*sizeof(float)),"preset mismatch");
                ++cases;
            }
        }
        const auto bytes=a.save();
        check(bytes.size()==18968,"raw 1.0.0 .aypreset extent");
        b.load(fromChip(bytes));a.api.reset(a.data);
        Events score{on(0,48,0,1),on(1,55,0,2),on(2,36,1,3),on(3,62,15,4),
                     on(4,36,20,5),on(4,38,512,6),on(4,40,1200,7),on(4,42,1777,8),
                     {2000,AY_PANIC,AY_GLOBAL,0,0,0,0,0}};
        check(render(a,2300,score)==runChip(b,2300,score),"full legacy patch mismatch");
    }
    check(cases==200,"preset cases");
    std::cout<<cases<<" bit-identical preset renders, 10 wrapped 1.0.0 bank comparisons\n";
}
}
int main(int argc,char** argv){
    try{
        qa::check(argc==2 || argc==3,"pass built ABI 2 module [optional pinned 1.0.0 ABI 1 module]");
        qa::Library current(argv[1]);
        std::unique_ptr<qa::Library> released;
        qa::Module ref;
        if(argc==3){
            released=std::make_unique<qa::Library>(argv[2]);
            auto fn=released->find<AyEntry>("ayaori_plugin");
            qa::check(fn && (ref.api=fn(1)) && ref.api->abi==1 &&
                      ref.api->size==sizeof(AyApi) && std::string(ref.api->id)=="org.ayaori.nessie","ABI 1 reference");
            std::cout<<"Reference: external original ABI 1 module\n";
        }else std::cout<<"Reference: in-tree chip core\n";
        parity(ref,current.plugin());return 0;
    } catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
