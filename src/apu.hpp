// SPDX-License-Identifier: AGPL-3.0-only
// Register-driven audio side of a 2A03/2A07. All timers use CPU cycles.
#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <cmath>

namespace nessie {
using U=uint32_t;
using B=uint8_t;
inline constexpr B lengths[32]={
    10,254,20,2,40,4,80,6,160,8,60,10,14,12,26,14,
    12,16,24,18,48,20,96,22,192,24,72,26,16,28,32,30};
inline constexpr U noiseTicks[2][16]={
    {4,8,16,32,64,96,128,160,202,254,380,508,762,1016,2034,4068},
    {4,8,14,30,60,88,118,148,188,236,354,472,708,944,1890,3778}};
inline constexpr U bitTicks[2][16]={
    {428,380,340,320,286,254,226,214,190,160,142,128,106,84,72,54},
    {398,354,316,298,276,236,210,198,176,148,132,118,98,78,66,50}};
struct Envelope {
    B control{},decay{},divider{};
    bool start{};
    void tick() {
        if(start) {start=false;decay=15;divider=control&15;}
        else if(divider) --divider;
        else {
            divider=control&15;
            if(decay) --decay;
            else if(control&32) decay=15;
        }
    }
    B value() const {return control&16 ? control&15 : decay;}
};
struct Pulse {
    Envelope env;
    U period{},timer{};
    B length{},dutyIndex{},sweep{},divider{};
    bool reload{};
    int target(bool first) const {
        int amount=int(period>>(sweep&7));
        return int(period)+((sweep&8) ? -amount-int(first) : amount);
    }
    bool muted() const {return period<8 || (!(sweep&8) && target(false)>2047);}
    void half(bool first) {
        if(length && !(env.control&32)) --length;
        if(!divider && (sweep&128) && (sweep&7) && !muted())
            period=U(target(first));
        if(!divider || reload) {divider=(sweep>>4)&7;reload=false;}
        else --divider;
    }
    void clock() {
        if(timer) --timer;
        else {timer=2*period+1;dutyIndex=(dutyIndex+1)&7;}
    }
    B value() const {
        constexpr B masks[4]={2,6,30,249};
        return (!length || muted() || !(masks[env.control>>6]&(1<<dutyIndex))) ? 0 : env.value();
    }
};
struct Triangle {
    U period{},timer{};
    B length{},linear{},control{},index{},dac{};
    bool reload{};
    void quarter() {
        if(reload) linear=control&127;
        else if(linear) --linear;
        if(!(control&128)) reload=false;
    }
    void clock() {
        if(timer) --timer;
        else {
            timer=period;
            if(length && linear) {
                index=(index+1)&31;
                dac=index<16 ? 15-index : index-16;
            }
        }
    }
};
struct Noise {
    Envelope env;
    B length{},control{};
    U timer{},shift{1};
    void clock(bool pal) {
        if(timer) --timer;
        else {
            timer=noiseTicks[pal][control&15]-1;
            U feedback=(shift^(shift>>((control&128)?6:1)))&1;
            shift=(shift>>1)|(feedback<<14);
        }
    }
    B value() const {return length && !(shift&1) ? env.value() : 0;}
};
struct Dmc {
    U timer{},remaining{},address{};
    B control{},start{},size{},dac{},buffer{},bits{8},shift{};
    bool silent{true},ready{},irq{};
    void restart() {address=0xc000u+64u*start;remaining=16u*size+1;}
    void clock(bool pal,const B* rom,U n) {
        if(!ready && remaining) {
            U index=address-0xc000u;
            buffer=index<n ? rom[index] : 0;
            ready=true;
            if(++address==0x10000) address=0x8000;
            if(!--remaining) {
                if(control&64) restart();
                else if(control&128) irq=true;
            }
        }
        if(timer) {--timer;return;}
        timer=bitTicks[pal][control&15]-1;
        if(!silent) {
            if(shift&1) {if(dac<=125) dac+=2;}
            else if(dac>=2) dac-=2;
        }
        shift>>=1;
        if(!--bits) {
            bits=8;silent=!ready;
            if(ready) {shift=buffer;ready=false;}
        }
    }
};
struct Apu {
    Pulse pulse[2]{};
    Triangle triangle;
    Noise noise;
    Dmc dmc;
    bool pal{},five{},irq{},inhibit{},odd{};
    B enabled{},pending{},frameDelay{},blockTick{};
    U cycle{};
    void quarter() {
        pulse[0].env.tick();pulse[1].env.tick();
        noise.env.tick();triangle.quarter();
    }
    void half() {
        pulse[0].half(true);pulse[1].half(false);
        if(triangle.length && !(triangle.control&128)) --triangle.length;
        if(noise.length && !(noise.env.control&32)) --noise.length;
    }
    void sequence() {
        constexpr U q[2][5]={{7457,14913,22371,29829,37281},{8313,16627,24939,33253,41565}};
        ++cycle;
        auto& table=q[pal];
        U last=table[five?4:3];
        if(cycle==table[0] || cycle==table[2]) {quarter();blockTick=2;}
        if(cycle==table[1] || cycle==last) {quarter();half();blockTick=2;}
        if(!five && !inhibit && cycle>=last-1) irq=true;
        if(cycle>last) cycle=0;
        if(frameDelay && !--frameDelay) {
            five=(pending&128)!=0;cycle=0;
            if(five && !blockTick) {quarter();half();}
        }
        if(blockTick) --blockTick;
        odd=!odd;
    }
    void clock(const B* rom,U n) {
        sequence();
        pulse[0].clock();pulse[1].clock();triangle.clock();
        noise.clock(pal);dmc.clock(pal,rom,n);
    }
    void write(U a,B x) {
        if(a>=0x4000 && a<0x4008) {
            U i=(a>>2)&1;auto& p=pulse[i];
            switch(a&3) {
            case 0:p.env.control=x;break;
            case 1:p.sweep=x;p.reload=true;break;
            case 2:p.period=(p.period&0x700)|x;break;
            case 3:p.period=(p.period&255)|((x&7)<<8);
                if(enabled&(1u<<i)) p.length=lengths[x>>3];
                p.dutyIndex=0;p.env.start=true;break;
            }
            return;
        }
        switch(a) {
        case 0x4008:triangle.control=x;break;
        case 0x400a:triangle.period=(triangle.period&0x700)|x;break;
        case 0x400b:triangle.period=(triangle.period&255)|((x&7)<<8);
            if(enabled&4) triangle.length=lengths[x>>3];
            triangle.reload=true;break;
        case 0x400c:noise.env.control=x;break;
        case 0x400e:noise.control=x;break;
        case 0x400f:if(enabled&8) noise.length=lengths[x>>3];noise.env.start=true;break;
        case 0x4010:dmc.control=x;if(!(x&128)) dmc.irq=false;break;
        case 0x4011:dmc.dac=x&127;break;
        case 0x4012:dmc.start=x;break;
        case 0x4013:dmc.size=x;break;
        case 0x4015:
            enabled=x&31;
            for(U i=0;i<2;++i) if(!(enabled&(1u<<i))) pulse[i].length=0;
            if(!(enabled&4)) triangle.length=0;
            if(!(enabled&8)) noise.length=0;
            dmc.irq=false;
            if(!(enabled&16)) dmc.remaining=0;
            else if(!dmc.remaining) dmc.restart();
            break;
        case 0x4017:
            pending=x;inhibit=x&64;frameDelay=odd?4:3;if(inhibit) irq=false;
            break;
        }
    }
    B status() {
        B result=B((pulse[0].length!=0)|((pulse[1].length!=0)<<1)|
            ((triangle.length!=0)<<2)|((noise.length!=0)<<3)|((dmc.remaining!=0)<<4)|
            (irq<<6)|(dmc.irq<<7));
        irq=false;
        return result;
    }
};
// Nonlinear DAC branches share a node. Do not mix independent float voices.
struct Network {
    float pulses[31]{};
    float tnd[16][16][128]{};
    Network() {
        for(int p=0;p<=30;p++) pulses[p]=float(95.88*p/(8128.+100.*p));
        for(int t=0;t<16;t++) for(int n=0;n<16;n++) for(int d=0;d<128;d++) {
            double q=t/8227.+n/12241.+d/22638.;
            tnd[t][n][d]=float(159.79*q/(1.+100.*q));
        }
    }
    float mix(const Apu& a) const {
        return pulses[a.pulse[0].value()+a.pulse[1].value()]+
               tnd[a.triangle.dac][a.noise.value()][a.dmc.dac];
    }
};
struct Filter {
    double dc{},mid{},lp{},a{},b{},c{};
    void reset(double rate) {
        *this={};
        auto alpha=[=](double f){return 1.-std::exp(-6.283185307179586*f/rate);};
        a=alpha(90);b=alpha(440);c=alpha(14000);
    }
    double process(double input) {
        dc+=a*(input-dc);input-=dc;
        mid+=b*(input-mid);input-=mid;
        lp+=c*(input-lp);return lp;
    }
};
}
