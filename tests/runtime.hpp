// SPDX-License-Identifier: AGPL-3.0-only
// Load only the freshly built test module (or a locally pinned 1.0.0 reference).
#pragma once
#include "ayplug_v2.h"
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>
#include <filesystem>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif
namespace qa {
using U=uint32_t;
using Bytes=std::vector<uint8_t>;
inline void check(bool valid,const char* text) {
    if(!valid)throw std::runtime_error(text);
}
struct Library {
#ifdef _WIN32
    HMODULE handle;
    explicit Library(const std::filesystem::path& path):handle(LoadLibraryW(path.c_str())){check(handle,"LoadLibrary");}
    template<class T>T find(const char* name)const{return reinterpret_cast<T>(GetProcAddress(handle,name));}
    ~Library(){FreeLibrary(handle);}
#else
    void* handle;
    explicit Library(const std::filesystem::path& path):handle(dlopen(path.c_str(),RTLD_NOW|RTLD_LOCAL)){
        if(!handle)throw std::runtime_error(dlerror());
    }
    template<class T>T find(const char* name)const{return reinterpret_cast<T>(dlsym(handle,name));}
    ~Library(){dlclose(handle);}
#endif
    Library(const Library&)=delete;
    Library& operator=(const Library&)=delete;
    const AyPluginV2& plugin()const{
        auto entry=find<AyEntryV2>("ayaori_plugin_v2");
        check(entry && !entry(0) && !entry(1) && !entry(3) && !find<AyEntry>("ayaori_plugin"),"expected ABI 2 only");
        auto* p=entry(AY_ABI_V2);
        check(p && p->abi==2 && p->size==sizeof(*p) && p->role==AY_INSTRUMENT_V2 &&
              p->flags==(AY_MIDI_V2|AY_GLIDE_V2) && p->id && std::string(p->id)=="org.ayaori.nessie" &&
              p->inputs==0 && p->outputs==2 && !p->bind && !p->reserved,"processor descriptor");
        return *p;
    }
};
struct Device {
    const AyPluginV2& api;
    void* data;
    explicit Device(const AyPluginV2& p,U sr=48000):api(p),data(p.create(sr)){check(data,"create");}
    ~Device(){api.destroy(data);}
    Device(const Device&)=delete;
    Device& operator=(const Device&)=delete;
    float get(U id)const{float v{};check(api.get(data,id,&v)==AY_OK,"read parameter");return v;}
    void set(U id,float value){check(api.set(data,id,value)==AY_OK && get(id)==value,"write parameter");}
    Bytes save()const{
        Bytes out(api.save(data,nullptr,0));
        check(!out.empty() && out.size()<=AY_MAX_STATE && api.save(data,out.data(),U(out.size()))==out.size(),"save state");
        return out;
    }
    void load(const Bytes& bytes){check(api.load(data,bytes.data(),U(bytes.size()))==AY_OK,"load state");}
};
}
