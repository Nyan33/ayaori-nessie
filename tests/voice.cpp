// SPDX-License-Identifier: AGPL-3.0-only
#include "audio.hpp"
#include <cstring>
namespace {
using namespace qa;
struct Compare {
    Instance old;
    qa::Device now;
    U pos=0,comparisons=0;
    explicit Compare(const AyPluginV2& p):old(Module{},48000),now(p){
        U preset[]{1,2,6,9,15};
        for(U lane=0;lane<5;++lane)patch(old,lane,preset[lane]);
    }
    void block(const Events& score,const Events& reference) {
        auto expected=render(old,256,reference);
        std::array<float,512> out{};
        AyBlockV2 b{sizeof(b),256,pos,nullptr,out.data(),score.data(),U(score.size()),0};
        check(now.api.process(now.data,&b)==AY_OK,"process routed");
        check(std::memcmp(out.data(),expected.data(),sizeof(out))==0,"routed voices diverged");
        pos+=256;++comparisons;
    }
    void idle(U n){while(n--)block({},{});}
    void test(){
        // MIDI 1 targets each panel voice. A focus switch cannot move a
        // sounding note, route its glide to another chip or lose note-off.
        for(U voice=0;voice<5;++voice){
            now.set(1000,float(voice));
            block({on(0,60,7,5)},{on(voice,60,7,5)});
            now.set(1000,float((voice+1)%5));
            block({glide(0,5,199,70,5)},voice<3?Events{glide(voice,5,199,70,5)}:Events{});
            idle(2);
            block({off(0,11,5)},{off(voice,11,5)});idle(8);
        }
        // A retrigger reuses its placement ID while the previous note is
        // live. The original owner must not be stranded after a focus change.
        now.set(1000,0);
        block({on(0,48,8,99)},{on(0,48,8,99)});
        now.set(1000,2);
        block({on(0,62,20,99)},{on(0,62,20,99)});
        block({off(0,18,99)},{off(0,18,99)});idle(7);
        block({on(0,62,20,99)},{on(2,62,20,99)});
        block({off(0,32,99)},{off(2,32,99)});idle(3);
        // Direct channels ignore focus. Colliding IDs on different MIDI
        // channels do not suppress a valid voice; old stolen owners do.
        now.set(1000,1);
        block({on(0,51,0,9),on(1,63,8,9),off(0,12,9)},
              {on(1,51,0,9),on(1,63,8,9)});
        idle(2);
        block({on(2,55,0,9),on(3,62,7,9),on(4,38,10,9),on(15,35,89,9),off(15,90,9)},
              {on(2,55,0,9),on(3,62,7,9),on(4,38,10,9)});
        block({off(2,2,9),off(1,33,9),off(4,42,9),off(3,50,9)},
              {off(2,2,9),off(1,33,9),off(4,42,9),off(3,50,9)});
        idle(8);
        now.set(1000,0);
        block({on(0,69,0,6),on(0,54,30,7),off(0,31,6),glide(0,32,55,85,6)},
              {on(0,69,0,6),on(0,54,30,7)});
        block({edit(AY_GLOBAL,2000+4,3,7),edit(AY_GLOBAL,1,.25f,107),off(0,254,7)},
              {edit(0,4,3,7),edit(AY_GLOBAL,1,.25f,107),off(0,254,7)});
        Events full;
        for(U i=0;i<AY_MAX_EVENTS;i++)full.push_back(on(0,48+(i%24),i,i+1));
        block(full,full);
        AyEvent panic{7,AY_PANIC,AY_GLOBAL,0,0,0,0,0};
        block({panic,off(0,8,256)},{panic});idle(2);
        now.set(1000,4);
        const auto snapshot=now.save();now.set(1000,1);now.load(snapshot);
        check(now.get(1000)==4,"selector not saved");
        old.api.reset(old.data);
        block({on(0,42,4,33)},{on(4,42,4,33)});
        now.api.reset(now.data);old.api.reset(old.data);
        block({off(0,33,33)},{});idle(2);
        std::cout<<comparisons<<" matched routed blocks\n";
    }
};
}
int main(int argc,char** argv){
    try{
        qa::check(argc==2,"pass module");qa::Library module(argv[1]);
        Compare(module.plugin()).test();return 0;
    } catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
