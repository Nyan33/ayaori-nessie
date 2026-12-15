// SPDX-License-Identifier: AGPL-3.0-only
#include "v2.hpp"
namespace {
using namespace nessie::v2;
using aychip::U;
using nessie::Nessie;
void* create(U rate)noexcept{
    if(rate<8000 || rate>192000)return nullptr;
    auto* p=new(std::nothrow) Chip(rate);
    if(p && !p->data){delete p;return nullptr;}
    return p;
}
int32_t process(void* p,const AyBlockV2* b)noexcept;
constexpr AyPluginV2 descriptor{
    AY_ABI_V2,sizeof(AyPluginV2),AY_INSTRUMENT_V2,AY_MIDI_V2|AY_GLIDE_V2,
    0,2,total,0,Nessie::id,Nessie::name,"Ayaori",NESSIE_VERSION,controls.params.data(),
    create,
    [](void* p){delete static_cast<Chip*>(p);},
    [](void* p){if(p)static_cast<Chip*>(p)->reset();},
    process,
    [](const void* p,U id,float* v)->int32_t{return p?static_cast<const Chip*>(p)->get(id,v):AY_INVALID;},
    [](void* p,U id,float v)->int32_t{return p?static_cast<Chip*>(p)->set(id,v):AY_INVALID;},
    [](const void* p,Byte* dst,U cap)->U{return p?static_cast<const Chip*>(p)->save(dst,cap):0;},
    [](void* p,const Byte* src,U n)->int32_t{return p && static_cast<Chip*>(p)->restore(src,n)?AY_OK:AY_INVALID;},
    nullptr
};
int32_t process(void* p,const AyBlockV2* b)noexcept{
    return p?static_cast<Chip*>(p)->process(descriptor,b):ay_silence_v2(b,AY_INVALID);
}
}
extern "C" AY_V2_EXPORT const AyPluginV2* ayaori_plugin_v2(uint32_t version){
    return version==AY_ABI_V2?&descriptor:nullptr;
}
