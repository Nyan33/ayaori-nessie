// SPDX-License-Identifier: AGPL-3.0-only
#include "audio.hpp"
#include "nessie.hpp"
using namespace qa;
using namespace nessie;
static void test(const Module& m) {
    for(bool shortMode:{false,true}) {
        Noise n;n.control=shortMode?128:0;
        U period=0;
        do {n.timer=0;n.clock(false);++period;} while(n.shift!=1 && period<=32767);
        std::cout<<"Noise recurrence: "<<period<<" shifts\n";
        check(period==(shortMode?93u:32767u),"LFSR period");
    }
    Envelope e{};e.start=true;e.control=2;
    e.tick();check(e.decay==15,"start envelope");
    e.tick();e.tick();check(e.decay==15,"divider early");
    e.tick();check(e.decay==14,"divider late");
    for(U t=0;t<42;++t) e.tick();
    check(!e.decay,"decay to zero");e.control=32;e.divider=0;e.tick();
    check(e.decay==15,"loop decay");
    Pulse p{},q{};p.period=q.period=100;p.sweep=q.sweep=137;
    p.half(true);q.half(false);
    check(p.period==49 && q.period==50,"sweep negation mismatch");
    p.period=7;check(p.muted(),"ultrasonic pulse");
    p.period=1536;p.sweep=129;check(p.muted(),"sweep overflow");
    Dmc d{};d.control=0x8f;d.dac=64;d.restart();
    B sample=0x05;
    for(int i=0;i<8;i++){d.timer=0;d.clock(false,&sample,1);}
    check(d.dac==64 && d.irq && !d.silent,"buffer or IRQ");
    for(int x:{66,64,66,64,62,60,58,56}) {
        d.timer=0;d.clock(false,&sample,1);check(d.dac==x,"LSB-first step");
    }
    d={};d.address=0xffff;d.remaining=3;
    d.clock(false,&sample,1);
    check(d.address==0x8000 && d.remaining==2,"read wrap");
    d={};d.control=0xc0;d.restart();d.clock(false,&sample,1);
    check(!d.irq && d.remaining==1,"loop before IRQ");
    d={};d.dac=126;d.silent=false;d.shift=1;d.clock(false,&sample,1);
    check(d.dac==126,"DPCM saturation");
    Instance s(m,48000);
    auto noise=render(s,12000,{on(3,60)});
    set(s,3,noiseMode,1);
    auto metallic=render(s,12000,{on(3,60)});
    check(noise!=metallic && rms(noise)>.01 && rms(metallic)>.01,"noise mode");
    check(s.api.sample(s.data,&sample,1)==AY_OK,"legal DPCM size");
    check(s.api.sample(s.data,&sample,2)==AY_INVALID,"illegal DPCM size");
    set(s,4,repeat,1);
    auto dpcm=render(s,12000,{on(4,60),off(4,7200)});
    std::cout<<"External sample attack RMS "<<rms(dpcm,0,500)<<" after release "<<rms(dpcm,10500)<<"\n";
    check(rms(dpcm,0,500)>.001 && rms(dpcm,10500)<1.e-6,"sample gate");
    Byte alternate=0xaa;
    check(s.api.sample(s.data,&alternate,1)==AY_OK,"install looping sample");
    auto looped=render(s,24000,{on(4,60)});
    check(rms(looped,12000)>.0005,"loop did not play");
    auto backup=s.save();
    check(s.api.sample(s.data,&sample,1)==AY_OK,"change sample");
    check(s.api.load(s.data,backup.data(),U(backup.size()))==AY_OK,"sample restore");
    check(looped==render(s,24000,{on(4,60)}),"restored sample differs");
    set(s,0,decay,1);set(s,0,gate,2);
    auto fade=render(s,12000,{on()});
    check(rms(fade,1000,2000)>.02 && rms(fade,10000)<1.e-6,"decay did not release");
    std::cout<<"Pulse sweep 100 -> 49/50; DMC LSB, wrap, IRQ, loop, saturation, sample recall passed\n";
}
int main(int argc,char** argv){return run(argc,argv,test);}
