// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeControlPlaneProtocol.h"

namespace vdrsuite::agent::music {
enum class Action : std::uint32_t {
    Play=1, Pause=2, Stop=3, Next=4, Previous=5, SeekRelative=6, SetLoop=7, SetShuffle=8
};
enum class ControlStatus : std::uint32_t {
    Accepted=0, Inactive=1, Invalid=2, WrongThread=3
};
struct Control {
    Action action=Action::Play;
    std::int32_t value=0;
};
inline bool validControl(const Control &c)
{
    switch(c.action) {
      case Action::Play: case Action::Pause: case Action::Stop:
      case Action::Next: case Action::Previous: return c.value==0;
      case Action::SeekRelative: return c.value!=0 && c.value>=-3600 && c.value<=3600;
      case Action::SetLoop: case Action::SetShuffle: return c.value==0 || c.value==1;
    }
    return false;
}
inline bool encodeControl(const Control &c,std::string &out)
{
    if(!validControl(c)) return false;
    std::vector<std::uint8_t> v;
    control::append32(v,1); control::append32(v,static_cast<std::uint32_t>(c.action));
    control::append32(v,static_cast<std::uint32_t>(c.value));
    out.assign(v.begin(),v.end()); return true;
}
inline bool decodeControl(const std::string &in,Control &out)
{
    if(in.size()!=12) return false;
    const std::vector<std::uint8_t> v(in.begin(),in.end());
    std::uint32_t version=0,action=0,value=0;
    if(!control::read32(v,0,version) || version!=1 ||
       !control::read32(v,4,action) || !control::read32(v,8,value)) return false;
    Control c{static_cast<Action>(action),
        value<=0x7fffffffU?static_cast<std::int32_t>(value):
        -1-static_cast<std::int32_t>(0xffffffffU-value)};
    if(!validControl(c)) return false;
    out=c; return true;
}
inline bool decodeControlStatus(const std::string &in,ControlStatus &out)
{
    if(in.size()!=1 || in[0]<'0' || in[0]>'3') return false;
    out=static_cast<ControlStatus>(in[0]-'0'); return true;
}
}
