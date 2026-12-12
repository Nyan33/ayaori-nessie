// SPDX-License-Identifier: AGPL-3.0-only
#include "audio.hpp"
#include "nessie.hpp"
using namespace qa;
using namespace nessie;
static void test(const Module& m) {
    for(bool pal:{false,true}) for(bool five:{false,true}) {
        Apu a{};a.pal=pal;a.five=five;
        U q1=pal?8313:7457,q2=pal?16627:14913,q3=pal?24939:22371;
        U last=pal?(five?41565:33253):(five?37281:29829);
        a.triangle.linear=10;a.triangle.length=6;
        for(U i=1;i<=last+1;i++) {
            a.sequence();
            U quarters=(i>=q1)+(i>=q2)+(i>=q3)+(i>=last);
            U halves=(i>=q2)+(i>=last);
            check(a.triangle.linear==10-quarters && a.triangle.length==6-halves,"frame phase");
            check(a.irq==(!five && i>=last-1),"frame IRQ");
        }
        check(a.cycle==0,"frame duration");
        std::cout<<(pal?"PAL":"NTSC")<<' '<<(five?5:4)<<"-step: "<<last+1<<" cycles\n";
    }
    Apu counter{};counter.triangle.length=10;
    counter.write(0x4017,0x80);
    counter.sequence();counter.sequence();check(counter.triangle.length==10,"early reload");
    counter.sequence();check(counter.triangle.length==9 && counter.five,"reload");
    counter={};counter.cycle=14910;counter.triangle.length=10;
    counter.write(0x4017,0x80);
    for(int i=0;i<3;i++) counter.sequence();
    check(counter.triangle.length==9,"frame and mode change double clock");
    Network mixer;
    check(mixer.pulses[0]==0 && mixer.tnd[0][0][0]==0,"idle offset");
    double fraction=(mixer.tnd[15][0][127]-mixer.tnd[0][0][127])/mixer.tnd[15][0][0];
    std::cout<<"Triangle AC at maximum DMC = "<<fraction<<" of idle\n";
    check(fraction>.41 && fraction<.46,"TND interaction");
    check(mixer.pulses[30]<2*mixer.pulses[15],"pulse DAC nonlinearity");
    for(bool pal:{false,true}) {
        Instance s(m,48000);
        set(s,AY_GLOBAL,region,pal);
        auto managed=render(s,48000,{on()});
        double cpu=pal?26601712./16.:39375000./22.;
        double expected=cpu/(16*std::round(cpu/(16*440.)));
        double got=peak(managed,48000,440,4096);
        std::cout<<"A4 "<<(pal?"PAL ":"NTSC ")<<got<<" Hz, expected "<<expected<<'\n';
        check(std::abs(got-expected)<.15,"region timer");
        U timer=U(std::lround(cpu/7040.))-1;
        s.api.reset(s.data);
        auto raw=render(s,48000,{reg(0x4015,1),reg(0x4000,0xbc),reg(0x4001,8),
                                 reg(0x4002,timer&255),reg(0x4003,timer>>8)});
        check(managed==raw,"managed and raw paths disagree");
    }
    Instance kit(m,48000);patch(kit,4,15);
    std::array<Audio,4> sound;
    for(U i=0;i<4;i++) {
        kit.api.reset(kit.data);sound[i]=render(kit,12000,{on(4,float(36+2*i))});
        check(rms(sound[i])>.0001,"silent pad");
        for(U j=0;j<i;j++) check(sound[i]!=sound[j],"identical pads");
    }
    set(kit,4,slot,1);
    Byte newData=170;check(kit.api.sample(kit.data,&newData,1)==AY_OK,"install B");
    for(U i=0;i<4;i++) {
        kit.api.reset(kit.data);
        check((render(kit,12000,{on(4,float(36+2*i))})!=sound[i])==(i==1),"sample-bank isolation");
    }
}
int main(int argc,char** argv){return run(argc,argv,test);}
