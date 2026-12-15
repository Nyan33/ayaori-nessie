// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "v2.hpp"
#include <stdexcept>
#include <vector>
namespace chipui {
struct Instrument:nessie::v2::Chip {
    Instrument():Chip(48000){if(!data)throw std::bad_alloc();}
    std::vector<uint8_t> save()const {
        std::vector<uint8_t> out(nessie::v2::stateSize);
        if(!Chip::save(out.data(),uint32_t(out.size())))throw std::runtime_error("Cannot save instrument");
        return out;
    }
    bool load(std::span<const uint8_t> bytes){
        return bytes.size()<=AY_MAX_STATE && restore(bytes.data(),uint32_t(bytes.size()));
    }
    bool replacePad(const uint8_t* src,uint32_t size){
        if(target!=4 || api.sample(data,src,size)!=AY_OK)return false;
        // A custom sample is part of the sound even when all dials still
        // match a cartridge. Never label that bank as an untouched preset.
        manual|=1u<<4;
        return true;
    }
    uint32_t lane()const{return target;}
    bool setLane(uint32_t lane){
        if(lane>=nessie::v2::channels)return false;
        target=lane;return true;
    }
    static uint32_t idFor(uint32_t lane,uint32_t key){return nessie::v2::idFor(lane,key);}
};
} // namespace chipui
