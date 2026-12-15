// SPDX-License-Identifier: AGPL-3.0-only
#include "runtime.hpp"
#include "aypreset.hpp"
#include <fstream>
#include <iostream>
#include <set>
#include <array>
#include <cmath>
namespace {
using namespace qa;
namespace fs=std::filesystem;
void verify(const fs::path& module){
    Library lib(module);const auto& api=lib.plugin();
    const auto root=module.parent_path()/"Presets";
    std::set<U> programs;
    for(const auto& f:fs::directory_iterator(root)){
        check(!f.is_symlink() && f.is_regular_file() && f.path().extension()==".aypreset" &&
              f.file_size()<=ayaori::preset::max_bytes,"unexpected factory entry");
        Bytes bytes(f.file_size());std::ifstream input(f.path(),std::ios::binary);
        check(bool(input.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size()))),"read factory");
        const auto patch=ayaori::preset::decode(bytes,api.id);
        check(patch.media.kind.empty() && patch.media.sha256.empty(),"factory references external media");
        auto invalid=[&](const char* id){
            try{(void)ayaori::preset::decode(bytes,id);}catch(const std::exception&){return true;}return false;
        };
        check(invalid("org.ayaori.ginny"),"wrong instrument accepted");
        bytes[64]^=1;check(invalid(api.id),"bad digest accepted");
        Device p(api);p.load(patch.state);check(p.save()==patch.state,"not canonical");
        const U voice=U(p.get(1000));
        const U number=U(p.get(1101+voice));
        check(number>=1 && number<=15 && programs.insert(number).second &&
              U(std::stoi(f.path().filename().string().substr(0,2)))==number,"wrong program");
        Device ref(api);ref.set(1000,float(voice));ref.set(1101+voice,float(number));
        check(ref.save()==patch.state,"factory differs from cartridge");
        std::array<float,512> samples{};
        AyEvent on{0,AY_ON,0,9,0,voice==4?36.f:60.f,1,0};
        AyBlockV2 b{sizeof(b),256,0,nullptr,samples.data(),&on,1,0};
        bool audible=false;
        for(U j=0;j<20;++j){
            check(api.process(p.data,&b)==AY_OK,"process factory");
            for(float x:samples){check(std::isfinite(x),"non-finite factory");if(std::abs(x)>1e-5)audible=true;}
            b.position+=256;b.events=nullptr;b.count=0;
        }
        check(audible,"silent factory");
    }
    check(programs.size()==15,"missing programs");
    std::cout<<"15 canonical, playable AYP3 factory patches, cross-plug and damaged data rejected\n";
}
}
int main(int argc,char** argv){
    try{qa::check(argc==2,"pass packaged module");verify(argv[1]);return 0;}
    catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
