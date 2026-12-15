// SPDX-License-Identifier: AGPL-3.0-only
// The original chip driver stays behind the new ABI. Never cast its AyApi
// table or treat a global ABI2 event as a raw register write.
#pragma once
#include "nessie.hpp"
#include "aycheck_v2.h"

namespace nessie::v2 {
using Byte=std::uint8_t;
using Driver=aychip::Device<Nessie>;
constexpr U channels=5;
constexpr U destination=1000;
constexpr U cartridge=1101;
constexpr U magic=0x3253454eu; // NES2, little-endian
constexpr U overhead=20;
constexpr U rawSize=18968;
constexpr U stateSize=rawSize+overhead;
static_assert(stateSize<=AY_MAX_STATE);

constexpr U idFor(U lane,U key){
    if(lane==AY_GLOBAL)return key;
    if(lane>=channels)return 0;
    if(!key)return cartridge+lane;
    // Signed macro values have a 16-cell grid per hardware channel. They are
    // edited as one transaction, not misrepresented as global parameters.
    return key<aychip::arp ? 2000+lane*256+key : 0;
}
struct Presets { U first,last,initial; const char* labels; };
constexpr Presets bank[channels]={
    {1,5,1,"User patch|Square lead|Reed 25%|Arcade pluck|Minor coin|Dive"},
    {1,5,2,"User patch|Square lead|Reed 25%|Arcade pluck|Minor coin|Dive"},
    {6,8,6,"User patch|Hollow bass|Octave steps|Short triangle"},
    {9,11,9,"User patch|Closed hat|Metal spring|Snare fizz"},
    {12,15,15,"User patch|Kick · native rate|Kick · tape down|Drum roll|Four-pad kit"}
};
struct Target {U lane,key;};
constexpr U total=[]{
    U n=1+channels;
    for(const auto& p:Nessie::params)if(!(p.flags&AY_MACRO))
        n+=p.lanes?std::popcount(p.lanes):1;
    return n;
}();
static_assert(total<=AY_MAX_PARAMS);
struct Table {
    std::array<AyParam,total> params{};
    std::array<Target,total> map{};
    constexpr Table(){
        U j=0;
        auto add=[&](AyParam p,U lane,U key){
            params[j]=p;map[j++]={lane,key};
        };
        add({destination,0,AY_DISCRETE,0,4,0,"Piano Roll voice","Master",
             "Pulse 1|Pulse 2|Triangle|Noise|DPCM"},AY_GLOBAL,0);
        for(auto p:Nessie::params)if(!p.lanes)add(p,AY_GLOBAL,p.id);
        for(U i=0;i<channels;++i){
            const auto group=Nessie::lanes[i].name;
            const auto& b=bank[i];
            add({cartridge+i,0,AY_DISCRETE,float(b.first-1),float(b.last),float(b.initial),
                 "Cartridge",group,b.labels},i,0);
            for(auto p:Nessie::params)if((p.lanes&(1u<<i)) && !(p.flags&AY_MACRO)){
                const auto k=p.id;
                p.id=idFor(i,k);p.lanes=0;p.group=group;
                // The original panel opened with a complete five-lane patch.
                if(i==1 && k==duty)p.initial=1;
                if(i==1 && k==amp)p.initial=14;
                if(i==3 && k==noiseRate)p.initial=2;
                if(i==3 && k==decay)p.initial=1;
                if(i==3 && k==gate)p.initial=4;
                if(i==4 && k==mapping)p.initial=1;
                add(p,i,k);
            }
        }
    }
    U find(U id)const noexcept {return ay_index_v2(params.data(),total,id);}
};
inline constexpr Table controls{};

struct Chip {
    const AyApi& api=*Driver::api(1);
    void* const data;
    U target=0;
    U manual=0;
    struct Owner {U source{},note{};};
    std::array<Owner,channels> voice{};

    explicit Chip(U sr):data(api.create(sr)){
        if(data)for(U lane=0;lane<channels;++lane)api.patch(data,lane,bank[lane].initial);
    }
    ~Chip(){if(data)api.destroy(data);}
    Chip(const Chip&)=delete;
    Chip& operator=(const Chip&)=delete;
    void reset()noexcept{api.reset(data);voice={};}

    // A name is not stored in raw legacy settings. Identify a preset only
    // if all of its channel controls (including every dormant step) match.
    U patch(U lane)const noexcept {
        if(lane>=channels || (manual&(1u<<lane)))return 0;
        aychip::Settings values{};
        for(U id=bank[lane].first;id<=bank[lane].last;++id){
            for(const auto& p:Nessie::params)if(permitted(p,lane))values.at(lane,p.id)=p.initial;
            Nessie::patch(values,lane,id);
            bool match=true;
            for(const auto& p:Nessie::params)if(permitted(p,lane)){
                float actual{};
                if(api.get(data,lane,p.id,&actual)!=AY_OK || values.at(lane,p.id)!=actual){
                    match=false;break;
                }
            }
            if(match)return id;
        }
        return 0;
    }
    int32_t get(U id,float* out)const noexcept {
        const auto i=controls.find(id);
        if(!out || i==total)return AY_INVALID;
        const auto [lane,key]=controls.map[i];
        if(id==destination){*out=float(target);return AY_OK;}
        if(!key){
            auto index=patch(lane);
            *out=float(index?index:bank[lane].first-1);
            return AY_OK;
        }
        return api.get(data,lane,key,out);
    }
    int32_t set(U id,float value)noexcept {
        const auto i=controls.find(id);
        if(i==total || !ay_value_v2(&controls.params[i],value))return AY_INVALID;
        const auto [lane,key]=controls.map[i];
        if(id==destination){target=U(value);return AY_OK;}
        if(!key){
            if(U(value)<bank[lane].first){manual|=1u<<lane;return AY_OK;}
            if(api.patch(data,lane,U(value))!=AY_OK)return AY_INVALID;
            manual&=~(1u<<lane);
        }else if(api.set(data,lane,key,value)!=AY_OK)return AY_INVALID;
        // The legacy control-thread setter starts a fresh performance.
        voice={};return AY_OK;
    }
    U save(Byte* out,U cap)const noexcept {
        if(!out)return cap==0?stateSize:0;
        if(cap<stateSize)return 0;
        auto cursor=out;
        put(cursor,magic);put(cursor,1);put(cursor,target|(manual<<8));put(cursor,rawSize);
        if(api.save(data,cursor,rawSize)!=rawSize)return 0;
        cursor+=rawSize;put(cursor,hash({out,stateSize-4}));
        return stateSize;
    }
    bool restore(const Byte* src,U n)noexcept {
        // A runtime patch is always a complete NES2 envelope. Conversion of
        // old raw settings exists only in differential tests, not in this API.
        if(!src || n!=stateSize)return false;
        const auto* sum=src+n-4;
        if(hash({src,n-4})!=take(sum) || take(src)!=magic || take(src)!=1)return false;
        const U route=take(src);
        if((route&~0x1f07u) || (route&7u)>=channels || take(src)!=rawSize)return false;
        // The original driver validates schema, chip tag, all 213 unique
        // typed pairs, exact four-pad bank extent and inner checksum before
        // touching the running engine. A rejected import leaves it intact.
        if(api.load(data,src,rawSize)!=AY_OK)return false;
        target=route&7u;manual=route>>8;voice={};return true;
    }

    int32_t process(const AyPluginV2& descriptor,const AyBlockV2* b)noexcept {
        if(!ay_validate_block_v2(&descriptor,b))return ay_silence_v2(b,AY_INVALID);
        AyEvent events[AY_MAX_EVENTS];U count=0;
        auto routes=voice;
        for(U j=0;j<b->count;++j){
            auto e=b->events[j];
            if(e.kind==AY_PARAMETER){
                const auto mapped=controls.map[controls.find(e.id)];
                e.lane=mapped.lane;e.id=mapped.key;
            }else if(e.kind==AY_PANIC){
                routes={};
            }else if(e.kind==AY_ON){
                if(e.lane>=channels)continue;
                auto dest=e.lane?e.lane:target;
                // A host can retrigger an existing placement before OFF.
                // Keep one owner even if the selector moved in the meantime;
                // otherwise the old lane would be left sounding forever.
                for(U i=0;i<channels;++i)if(routes[i].source==e.lane && routes[i].note==e.id){
                    dest=i;break;
                }
                routes[dest]={e.lane,e.id};e.lane=dest;
            }else{
                // OFF and GLIDE follow the original attack, not a later
                // selector change. Stolen or foreign voice IDs are silent.
                U i=0;
                for(;i<channels;++i)if(routes[i].source==e.lane && routes[i].note==e.id)break;
                if(i==channels || (e.kind==AY_GLIDE && i>=3))continue;
                if(e.kind==AY_OFF)routes[i]={};
                e.lane=i;
            }
            events[count++]=e;
        }
        auto rc=api.render(data,b->output,b->frames,events,count);
        if(rc==AY_OK)voice=routes;
        else if(rc==AY_BUSY)voice={};
        return rc;
    }
};
} // namespace nessie::v2
