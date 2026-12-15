// SPDX-License-Identifier: AGPL-3.0-only
// Build-only factory writer. Users install the .ayplug, not this executable.
#include "v2.hpp"
#include "aypreset.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {
namespace fs=std::filesystem;
using namespace nessie::v2;
using aychip::U;
using nessie::Nessie;
constexpr std::array<const char*,15> titles{
    "01-Square-lead", "02-Reed-25pct", "03-Arcade-pluck", "04-Minor-coin",
    "05-Dive", "06-Hollow-bass", "07-Octave-steps", "08-Short-triangle",
    "09-Closed-hat", "10-Metal-spring", "11-Snare-fizz", "12-Kick-native-rate",
    "13-Kick-tape-down", "14-Drum-roll", "15-Four-pad-kit"
};
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
void writeFactory(const fs::path& dir){
    require(dir.filename()=="Presets" && dir.parent_path().filename()=="Nessie.ayplug" &&
            !fs::is_symlink(dir) && !fs::is_symlink(dir.parent_path()),"use a local build package");
    fs::create_directories(dir);
    for(const auto& item:fs::directory_iterator(dir)){
        bool known=false;
        for(auto* name:titles)if(item.path().filename()==std::string(name)+".aypreset")known=true;
        require(known && !item.is_symlink() && item.is_regular_file() && fs::hard_link_count(item.path())==1,
                "unexpected file in build Presets; use a clean build directory");
    }
    for(U i=0;i<titles.size();++i){
        const auto& desc=Nessie::patches[i];
        const U lane=U(std::countr_zero(desc.lanes));
        require(desc.id==i+1 && lane<channels,"unexpected factory patch mapping");
        Chip chip(48000);
        require(chip.data && chip.set(destination,float(lane))==AY_OK &&
                chip.set(cartridge+lane,float(desc.id))==AY_OK && chip.patch(lane)==desc.id,"factory cartridge");
        ayaori::preset::Bytes state(stateSize);
        require(chip.save(state.data(),stateSize)==stateSize,"factory snapshot");
        const auto bytes=ayaori::preset::encode(Nessie::id,state);
        require(ayaori::preset::decode(bytes,Nessie::id).state==state,"factory envelope");
        const auto path=dir/(std::string(titles[i])+".aypreset");
        std::ofstream out(path,std::ios::binary|std::ios::trunc);
        require(bool(out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()))),"factory write failed");
        out.close();require(bool(out),"factory close failed");
    }
}
}
int main(int argc,char** argv){
    try{
        require(argc==2,"pass output Presets directory");
        writeFactory(argv[1]);return 0;
    } catch(const std::exception& e){std::cerr<<"Factory: "<<e.what()<<'\n';return 1;}
}
