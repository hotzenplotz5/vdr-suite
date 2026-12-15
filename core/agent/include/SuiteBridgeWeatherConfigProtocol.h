// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeControlPlaneProtocol.h"
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace vdrsuite::agent::weather {
// Private local request; the key is input only. Selected fields follow the
// provider's native setup bounds, and an unselected key is never serialized.
struct ConfigUpdate {
    bool setLocation=false;
    std::string city;
    float latitude=0, longitude=0;
    bool setInterval=false;
    int updateInterval=30;
    bool replaceApiKey=false;
    std::string apiKey;
};
inline bool validUpdate(const ConfigUpdate &u) {
    if (u.setLocation && (u.city.size()>99 ||
        u.city.find_first_of("\r\n")!=std::string::npos ||
        u.city.find('\0')!=std::string::npos ||
        !std::isfinite(u.latitude) || !std::isfinite(u.longitude) ||
        u.latitude < -90 || u.latitude > 90 || u.longitude < -180 || u.longitude > 180)) return false;
    if (u.setInterval && (u.updateInterval < 10 || u.updateInterval > 1440)) return false;
    if (u.replaceApiKey && (u.apiKey.empty() || u.apiKey.size()>99 ||
        u.apiKey.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos)) return false;
    return true;
}
inline std::uint32_t floatBits(float v) {
    static_assert(sizeof(float)==sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);
    std::uint32_t bits=0; std::memcpy(&bits,&v,sizeof(bits)); return bits;
}
inline float fromFloatBits(std::uint32_t bits) {
    float v=0; std::memcpy(&v,&bits,sizeof(v)); return v;
}
inline bool encodeUpdate(const ConfigUpdate &u, std::string &out) {
    if (!validUpdate(u)) return false;
    std::vector<std::uint8_t> v;
    control::append32(v,1);
    control::append32(v,(u.setLocation?1U:0U)|(u.setInterval?2U:0U)|(u.replaceApiKey?4U:0U));
    control::append32(v,u.setLocation?floatBits(u.latitude):0);
    control::append32(v,u.setLocation?floatBits(u.longitude):0);
    control::append32(v,u.setInterval?static_cast<std::uint32_t>(u.updateInterval):0);
    const auto city=u.setLocation?u.city.size():0;
    const auto key=u.replaceApiKey?u.apiKey.size():0;
    control::append16(v,static_cast<std::uint16_t>(city));
    control::append16(v,static_cast<std::uint16_t>(key));
    if (city) v.insert(v.end(),u.city.begin(),u.city.end());
    if (key) v.insert(v.end(),u.apiKey.begin(),u.apiKey.end());
    out.assign(v.begin(),v.end()); return true;
}
inline bool decodeUpdate(const std::string &in, ConfigUpdate &out) {
    if (in.size()<24 || in.size()>222) return false;
    const std::vector<std::uint8_t> v(in.begin(),in.end());
    std::uint32_t version=0,flags=0,lat=0,lon=0,interval=0;
    std::uint16_t city=0,key=0;
    if (!control::read32(v,0,version) || version!=1 ||
        !control::read32(v,4,flags) || flags>7 ||
        !control::read32(v,8,lat) || !control::read32(v,12,lon) ||
        !control::read32(v,16,interval) || !control::read16(v,20,city) ||
        !control::read16(v,22,key) || city>99 || key>99 ||
        in.size()!=24U+city+key || (!(flags&1U)&&(lat||lon||city)) ||
        (!(flags&2U)&&interval) || (!(flags&4U)&&key) || interval>1440) return false;
    ConfigUpdate u;
    u.setLocation=(flags&1U)!=0; u.setInterval=(flags&2U)!=0; u.replaceApiKey=(flags&4U)!=0;
    u.latitude=fromFloatBits(lat); u.longitude=fromFloatBits(lon);
    if(u.setInterval) u.updateInterval=static_cast<int>(interval);
    u.city=in.substr(24,city); u.apiKey=in.substr(24+city,key);
    if(!validUpdate(u)) return false;
    out=std::move(u); return true;
}
}
