// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "aychip.hpp"
#include "apu.hpp"

namespace nessie {
using namespace aychip;
enum : U {mode=3,duty=4,decay=5,sweep=6,direction=7,divider=8,noiseMode=9,
          rate=10,repeat=11,initial=12,amp=13,gate=14,linear=15,noiseRate=16,dmcTrack=17,slot=18,mapping=19,keys=20,rates=24};
struct Nessie {
    static constexpr auto id="org.ayaori.nessie",name="Nessie";
    static constexpr U tag=0x3153454e,maxSample=4081;
    static constexpr auto lanes=std::to_array<AyLane>({
        {"Pulse 1",AY_PITCH,0},{"Pulse 2",AY_PITCH,0},{"Triangle",AY_PITCH,0},
        {"Noise",0,0},{"DPCM",AY_SAMPLE,0}});
    static constexpr auto params=controls<31,3,3,31,11>(std::to_array<AyParam>({
        {mode,0,discrete,0,1,0,"Frame unit","Master","4-step|5-step"},
        {duty,3,knob,0,3,2,"Duty","Tone","12.5%|25%|50%|75%"},
        {amp,11,knob,0,15,12,"Level","Tone",nullptr},
        {decay,11,knob,0,16,0,"Envelope","Tone",nullptr},
        {gate,15,discrete,0,32,0,"Length index","Tone",nullptr},
        {sweep,3,knob,0,7,0,"Sweep shift","Sweep",nullptr},
        {direction,3,knob,0,1,1,"Direction","Sweep","Pitch down|Pitch up"},
        {divider,3,knob,0,7,3,"Divider","Sweep",nullptr},
        {linear,4,discrete,0,127,0,"Linear count","Tone",nullptr},
        {noiseMode,8,knob,0,1,0,"Feedback","Tone","Long|Short"},
        {noiseRate,8,knob,0,16,16,"Period","Tone",nullptr},
        {rate,16,knob,0,15,12,"Bit rate","Sample",nullptr},
        {repeat,16,knob,0,1,0,"Loop","Sample","Once|Repeat"},
        {initial,16,discrete,0,127,64,"Initial DAC","Sample",nullptr},
        {dmcTrack,16,discrete,0,1,0,"Key rate","Sample","Fixed|C4 = root"},
        {slot,16,discrete,0,3,0,"Sample slot","Sample","A|B|C|D"},
        {mapping,16,discrete,0,1,0,"Key map","Sample","Single|Four pads"},
        {keys,16,discrete,0,127,36,"A note","Pads",nullptr},
        {keys+1,16,discrete,0,127,38,"B note","Pads",nullptr},
        {keys+2,16,discrete,0,127,40,"C note","Pads",nullptr},
        {keys+3,16,discrete,0,127,42,"D note","Pads",nullptr},
        {rates,16,discrete,0,16,16,"A rate","Pads",nullptr},
        {rates+1,16,discrete,0,16,16,"B rate","Pads",nullptr},
        {rates+2,16,discrete,0,16,16,"C rate","Pads",nullptr},
        {rates+3,16,discrete,0,16,16,"D rate","Pads",nullptr}
    }),"Duty");
    static constexpr auto patches=std::to_array<AyPatch>({
        {1,3,"Square lead"},{2,3,"Reed 25%"},{3,3,"Arcade pluck"},{4,3,"Minor coin"},
        {5,3,"Dive"},{6,4,"Hollow bass"},{7,4,"Octave steps"},{8,4,"Short triangle"},
        {9,8,"Closed hat"},{10,8,"Metal spring"},{11,8,"Snare fizz"},
        {12,16,"Kick · native rate"},{13,16,"Kick · tape down"},{14,16,"Drum roll"},{15,16,"Four-pad kit"}});
    static bool glide(U i,const Settings&) {return i<3;}
    static bool sampleValid(U size){return size && size<=maxSample && (size-1)%16==0;}
    static bool bankValid(U size){return size==16388;}
    static void install(Settings& s,const B* bytes,U size) {
        U index=U(s.integer(4,slot));
        B* block=s.bytes+4096*index;
        std::fill_n(block,4096,B(0));
        std::memcpy(block,bytes,size);
        s.bytes[16384+index]=B((size-1)/16);
        s.count=16388;
    }
    static void factory(Settings& s) {
        // Four original percussion transients encoded as 1-bit delta changes.
        U rng=12345;
        for(U pad=0;pad<4;pad++) {
            B data[257]{};
            double phase=0;
            int dac=64;
            for(U j=0;j<sizeof(data)*8;j++) {
                double t=double(j)*106./1789773.;
                phase+=6.28318530718*((pad==2?112.:46.)+162.*std::exp(-t*48.))*106./1789773.;
                rng=rng*1664525u+1013904223u;
                double n=double(rng>>16)/32768.-1.;
                double y=pad==1?n*.74+std::sin(phase*3.)*.26:pad==3?n:std::sin(phase);
                int target=64+int(50.*std::exp(-t*(pad==3?87.:30.))*y);
                bool up=target>dac;
                if(up) data[j/8]|=B(1u<<(j&7));
                dac+=up?2:-2;
            }
            s.at(4,slot)=float(pad);install(s,data,sizeof(data));
        }
        s.at(4,slot)=0;
    }
    static void patch(Settings& s,U i,U which) {
        auto set=[&](U k,int x){s.at(i,k)=float(x);};
        switch(which) {
        case 2:set(duty,1);set(amp,14);break;
        case 3:set(duty,0);set(decay,3);set(gate,1);break;
        case 4:s.sequence(i,{0,3,7,12},18);set(duty,1);set(color+1,0);set(color+2,2);break;
        case 5:set(sweep,3);set(direction,0);set(divider,1);break;
        case 7:s.sequence(i,{0,0,12,0},8);break;
        case 8:set(linear,12);break;
        case 9:set(noiseRate,2);set(decay,1);set(gate,4);break;
        case 10:set(noiseRate,8);set(noiseMode,1);set(decay,6);set(gate,7);break;
        case 11:set(noiseRate,7);set(decay,2);set(gate,5);break;
        case 13:set(rate,8);break;
        case 14:set(repeat,1);set(dmcTrack,1);break;
        case 15:set(mapping,1);break;
        default:break;
        }
    }
    static bool accepts(U a) {return (a>=0x4000 && a<=0x4013 && a!=0x4009 && a!=0x400d) ||
        a==0x4015 || a==0x4017;}
    Apu a{};
    Network mixer;
    Filter filter{};
    uint64_t phase{},denominator{},clock{};
    double cpu{};
    U last[3]{},pad{};
    void reset(const Settings& s,U sampleRate) {
        a={};a.pal=s.pal();a.five=s.integer(AY_GLOBAL,mode)!=0;
        clock=a.pal?26601712u:39375000u;
        U div=a.pal?16:22;
        cpu=double(clock)/div;
        denominator=uint64_t(sampleRate)*div;
        phase=0;filter.reset(sampleRate);
        for(auto& previous:last) previous=65535;
    }
    void write(U address,B val) {a.write(address,val);}
    void stop(U i,const Settings&) {a.write(0x4015,B(a.enabled&~(1u<<i)&(a.dmc.remaining?31:15)));}
    void update(U i,const Voice& v,const Settings& s) {
        auto get=[&](U k){return s.integer(i,k);};
        double pitch=v.note(s,i);
        if(i==4) {
            if(v.attack) {
                pad=U(get(slot));
                if(get(mapping)) for(U j=0;j<4;j++) if(get(keys+j)==int(std::lround(v.pitch))) {pad=j;break;}
            }
            int base=get(rates+pad)==16?get(rate):get(rates+pad);
            int keyOffset=get(dmcTrack)?int(std::lround(v.pitch))-60:0;
            int macroOffset=int(std::lround(pitch-v.pitch));
            U index=U(std::clamp(base+keyOffset+macroOffset,0,15));
            a.write(0x4010,B(index|(get(repeat)<<6)));
            if(v.attack) {
                a.write(0x4011,B(get(initial)));a.write(0x4012,B(pad*64));
                a.write(0x4013,s.bytes[16384+pad]);a.write(0x4015,B(a.enabled|16));
            }
            return;
        }
        if(v.attack) a.write(0x4015,B((a.enabled&(a.dmc.remaining?31:15))|(1u<<i)));
        int len=get(gate);
        B lengthByte=B(std::max(len-1,0)<<3);
        if(i!=2) {
            int env=get(decay),levelValue=std::lround(get(amp)*v.amplitude(s,i));
            B control=B((len?0:32)|(env?env-1:16|levelValue));
            if(i==3) {
                int num=get(noiseRate);
                if(num==16) num=15-(int(std::round(pitch))&15);
                else num=std::clamp(num-int(std::lround(pitch-v.pitch)),0,15);
                a.write(0x400c,control);
                a.write(0x400e,B((get(noiseMode)<<7)|num));
                if(v.attack) a.write(0x400f,lengthByte);
                return;
            }
            U reg=0x4000+4*i;
            a.write(reg,B((v.timbre(s,i,get(duty))<<6)|control));
            auto sw=B(get(sweep)?128|(get(divider)<<4)|(get(direction)<<3)|get(sweep):8);
            if(v.attack || a.pulse[i].sweep!=sw) a.write(reg+1,sw);
        }
        U timer=U(std::clamp(std::lround(cpu/((i==2?32.:16.)*hz(pitch)))-1L,i==2?0L:8L,2047L));
        if(v.attack) {
            if(i==2) {
                int count=get(linear);
                a.write(0x4008,B(count?count:(len?127:255)));
            }
            U reg=0x4002+4*i;
            a.write(reg,B(timer));a.write(reg+1,B(lengthByte|(timer>>8)));
        } else if(timer!=last[i]) {
            // Musical legato: a virtual atomic timer change avoids a $4003
            // phase restart. Raw AY_WRITE always preserves the register side effects.
            if(i==2) a.triangle.period=timer;
            else a.pulse[i].period=timer;
        }
        last[i]=timer;
    }
    bool frame(const Settings& s,float& l,float& r) {
        phase+=clock;
        U ticks=U(phase/denominator);phase%=denominator;
        double sum=0;
        for(U j=0;j<ticks;++j) {
            a.clock(s.bytes,16384);sum+=mixer.mix(a);
        }
        l=r=float(filter.process(sum/ticks)*2.);
        return true;
    }
};
}
