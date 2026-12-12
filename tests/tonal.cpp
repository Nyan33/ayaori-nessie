// SPDX-License-Identifier: AGPL-3.0-only
#include "audio.hpp"
#include "nessie.hpp"
using namespace qa;
using namespace nessie;
static void test(const Module& m) {
    for(U sr:{44100,48000}) for(U lane:{0,1,2}) {
        Instance s(m,sr);
        for(float midi:{57,69,76}) {
            s.api.reset(s.data);
            auto out=render(s,sr,{on(lane,midi)});
            double cpu=39375000./22.,divider=lane==2 ? 32.:16.;
            double ideal=hz(midi);
            double hardware=cpu/(divider*std::round(cpu/(divider*ideal)));
            double observed=peak(out,sr,ideal,sr/10);
            std::cout<<m.api->lanes[lane].name<<" "<<sr<<" MIDI "<<midi
                <<" expected "<<hardware<<" measured "<<observed<<" Hz\n";
            check(std::abs(observed-hardware)<.15,"timer drift");
            check(rms(out,sr/10)>.01,"silent tone");
            for(U t=0;t<sr;t++) check(out[t*2]==out[2*t+1],"NES is mono");
        }
    }
    for(int d=0;d<4;d++) {
        Pulse p{};p.length=1;p.period=63;p.env.control=B(0x1f|(d<<6));
        U count=0;
        for(int i=0;i<8;i++){p.dutyIndex=B(i);count+=p.value()!=0;}
        check(count==std::array<U,4>{1,2,4,6}[d],"duty table");
    }
    Triangle t{};t.period=11;t.length=t.linear=1;
    U history[16]{};
    for(int i=0;i<32*12;i++) {t.clock();++history[t.dac];}
    for(U x:history) check(x==24,"triangle staircase");
    auto held=t.dac;t.linear=0;
    for(int i=0;i<200;i++) t.clock();
    check(held==t.dac,"triangle hold");
}
int main(int argc,char** argv){return run(argc,argv,test);}
