// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvNativeRelay.h"
#include "IptvLiveHttpInput.h"
#include "IptvPlaybackIdentity.h"
#include "Database.h"
#include <arpa/inet.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <poll.h>
#include <sqlite3.h>
#include <sys/socket.h>
#include <unistd.h>

namespace vdrsuite::iptv {
namespace {
struct Fd { int n; ~Fd(){if(n>=0)::close(n);} };
using Clock=std::chrono::steady_clock;
bool input(int fd,int ms) {
    pollfd p{fd,POLLIN,0};
    return ::poll(&p,1,ms)>0&&(p.revents&POLLIN);
}
bool sendAll(int fd,const char* data,size_t n) {
    while(n) {
        const auto sent=::send(fd,data,n,MSG_NOSIGNAL);
        if(sent<=0)return false;
        data+=sent;n-=sent;
    }
    return true;
}
bool vdrPeer(unsigned client,unsigned server,unsigned user) {
    // Match the *client* socket, not the listener or accepted server socket.
    std::ifstream table("/proc/net/tcp");
    for(std::string line;std::getline(table,line);) {
        unsigned local=0,remote=0,uid=0;
        if(std::sscanf(line.c_str()," %*d: 0100007F:%x 0100007F:%x 01 %*s %*s %*s %u",
            &local,&remote,&uid)==3&&local==client&&remote==server)return uid==user;
    }
    return false;
}
bool crcOk(const unsigned char* data,size_t length) {
    std::uint32_t crc=0xffffffff;
    for(size_t i=0;i<length;++i) {
        crc^=std::uint32_t(data[i])<<24;
        for(int bit=0;bit<8;++bit)crc=(crc<<1)^((crc&0x80000000)?0x04c11db7u:0u);
    }
    return crc==0;
}
unsigned pid(const unsigned char* p){return ((p[0]&31u)<<8)|p[1];}
unsigned length12(const unsigned char* p){return ((p[0]&15u)<<8)|p[1];}
// Deliberately narrow: complete, single-section PSI in one TS packet each.
// Refuse multiplexes, encryption and unsupported codecs rather than guess PIDs.
struct Probe {
    unsigned pmt=0,program=0;
    bool invalid=false;
    std::optional<NativeTsRoute> packet(const unsigned char* p,unsigned port) {
        if(p[0]!=0x47||(p[1]&0x80)||(p[3]&0xc0)){invalid=true;return {};}
        if(!(p[1]&0x40)||!(p[3]&0x10))return {};
        const unsigned id=pid(p+1);
        if(id&&id!=pmt)return {};
        unsigned offset=4;
        if(p[3]&0x20)offset+=1+p[4];
        if(offset>=188)return {};
        offset+=1+p[offset];
        if(offset+12>188)return {};
        const auto* s=p+offset;
        const unsigned size=3+length12(s+1);
        if(size<12||offset+size>188||!(s[5]&1)||s[6]||s[7]||!crcOk(s,size))return {};
        if(!id&&s[0]==0) {
            for(unsigned i=8;i+4<=size-4;i+=4) {
                unsigned service=(s[i]<<8)|s[i+1];
                if(!service)continue;
                if(program&&service!=program){invalid=true;return {};}
                program=service;pmt=pid(s+i+2);
            }
        } else if(id&&id==pmt&&s[0]==2&&size>=16&&unsigned((s[3]<<8)|s[4])==program) {
            NativeTsRoute route{port,0,0,0,0};
            unsigned i=12+length12(s+10);
            for(;i+5<=size-4;) {
                const auto type=s[i];
                const auto stream=pid(s+i+1);
                if(!route.videoPid&&(type==2||type==27||type==36)){route.videoPid=stream;route.videoType=type;}
                if(!route.audioPid&&(type==3||type==4||type==15||type==17)){route.audioPid=stream;route.audioType=type;}
                i+=5+length12(s+i+3);
            }
            if(i==size-4&&route.videoPid&&route.audioPid)return route;
        }
        return {};
    }
};
}
IptvNativeRelay::IptvNativeRelay(Database& db,IptvCatalogRepository& catalog,M3uSourceRuntime& runtime,
    std::string backend,unsigned uid,Enabled enabled,unsigned port)
    : db_(db),catalog_(catalog),runtime_(runtime),backend_(std::move(backend)),uid_(uid),port_(port),enabled_(std::move(enabled)) {
    bool needed=false;
    {
        auto lease=db_.acquireTransactionLease();
        sqlite3_stmt* q=nullptr;
        if(sqlite3_prepare_v2(db_.handle(),"SELECT 1 FROM iptv_native_binding WHERE backend=? AND verified=1 LIMIT 1",-1,&q,nullptr)==SQLITE_OK&&
            sqlite3_bind_text(q,1,backend_.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK)needed=sqlite3_step(q)==SQLITE_ROW;
        sqlite3_finalize(q);
    }
    if(needed)listenLocal();
}
IptvNativeRelay::~IptvNativeRelay() {
    stop_=true;
    if(listenerThread_.joinable())listenerThread_.join();
    if(listener_>=0)::close(listener_);
    for(auto& slot:slots_)if(slot.thread.joinable())slot.thread.join();
}
bool IptvNativeRelay::listenLocal() {
    std::lock_guard<std::mutex> lock(mutex_);
    if(listener_>=0)return true;
    if(port_<1024||port_>65535)return false;
    Fd fd{::socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0)};
    sockaddr_in a{};a.sin_family=AF_INET;a.sin_port=htons(port_);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    int reuse=1;
    if(fd.n<0||::setsockopt(fd.n,SOL_SOCKET,SO_REUSEADDR,&reuse,sizeof reuse)||
        ::bind(fd.n,reinterpret_cast<sockaddr*>(&a),sizeof a)||::listen(fd.n,4))return false;
    listener_=fd.n;
    try{listenerThread_=std::thread([this]{acceptLocal();});}
    catch(...){listener_=-1;return false;}
    fd.n=-1;return true;
}
std::optional<NativeTsRoute> IptvNativeRelay::prepare(const SourceMetadata& source,const CatalogRow& row) {
    if(source.backendId!=backend_||!enabled_())return {};
    auto locator=runtime_.resolve(source,row.entryId);
    if(!locator)return {};
    auto feed=IptvLiveHttpInput::open(*locator);
    if(!feed)return {};
    Fd fd{feed->takeReadFd()};
    std::array<unsigned char,188> packet{};
    size_t pos=0;
    Probe probe;
    const auto deadline=Clock::now()+std::chrono::seconds(6);
    for(size_t bytes=0;bytes<2*1024*1024&&!stop_&&Clock::now()<deadline;) {
        if(!input(fd.n,250))continue;
        const auto n=::read(fd.n,packet.data()+pos,packet.size()-pos);
        if(n<=0||feed->fragmentedMp4())return {};
        bytes+=n;pos+=n;
        if(pos==packet.size()) {
            pos=0;
            auto route=probe.packet(packet.data(),port_);
            if(probe.invalid)return {};
            if(route&&enabled_()&&listenLocal())return route;
        }
    }
    return {};
}
void IptvNativeRelay::acceptLocal() {
    while(!stop_) {
        if(!input(listener_,200))continue;
        sockaddr_in a{};socklen_t n=sizeof a;
        Fd client{::accept4(listener_,reinterpret_cast<sockaddr*>(&a),&n,SOCK_CLOEXEC)};
        if(client.n<0||a.sin_addr.s_addr!=htonl(INADDR_LOOPBACK))continue;
        try {
            if(!vdrPeer(ntohs(a.sin_port),port_,uid_))continue;
            for(auto& slot:slots_) {
                if(slot.busy)continue;
                if(slot.thread.joinable())slot.thread.join();
                slot.busy=true;
                try {
                    slot.thread=std::thread([this,&slot,fd=client.n]{
                        Fd peer{fd};
                        try{stream(fd);}catch(...){}
                        slot.busy=false;
                    });
                    client.n=-1;
                }catch(...){slot.busy=false;}
                break;
            }
        }catch(...){}
    }
}
std::optional<std::string> IptvNativeRelay::resolve(const std::string& sourceId,const std::string& entry) {
    if(!enabled_())return {};
    auto source=catalog_.read(backend_,sourceId);
    if(!source||source->activeRevision!=source->revision)return {};
    {
        auto lease=db_.acquireTransactionLease();
        sqlite3_stmt* q=nullptr;
        bool verified=sqlite3_prepare_v2(db_.handle(),"SELECT 1 FROM iptv_native_binding WHERE backend=? AND source=? "
            "AND entry=? AND revision=? AND verified=1",-1,&q,nullptr)==SQLITE_OK&&
            sqlite3_bind_text(q,1,backend_.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK&&
            sqlite3_bind_text(q,2,sourceId.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK&&
            sqlite3_bind_text(q,3,entry.c_str(),-1,SQLITE_TRANSIENT)==SQLITE_OK&&
            sqlite3_bind_int64(q,4,source->revision)==SQLITE_OK&&sqlite3_step(q)==SQLITE_ROW;
        sqlite3_finalize(q);
        if(!verified)return {};
    }
    return runtime_.resolve(*source,entry);
}
void IptvNativeRelay::stream(int client) {
    timeval timeout{3,0};
    if(::setsockopt(client,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout))return;
    std::string header;
    char data[32768];
    const auto deadline=Clock::now()+std::chrono::seconds(3);
    while(header.find("\r\n\r\n")==header.npos) {
        if(stop_||Clock::now()>=deadline||header.size()>=8192||!input(client,500))return;
        auto n=::recv(client,data,2048,0);
        if(n<=0)return;
        header.append(data,n);
    }
    const auto end=header.find(" HTTP/1.");
    if(header.rfind("GET /iptv/",0)!=0||end!=80||header[42]!='/')return;
    const auto source=header.substr(10,32),entry=header.substr(43,37);
    if(!parsePlaybackIdentity("iptv:"+source+":"+std::string(32,'0')+":"+entry))return;
    auto locator=resolve(source,entry);
    if(!locator)return;
    auto feed=IptvLiveHttpInput::open(*locator);
    if(!feed)return;
    Fd fd{feed->takeReadFd()};
    const std::string response="HTTP/1.0 200 OK\r\nContent-Type: video/mp2t\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
    bool started=false;
    auto check=Clock::now();
    while(!stop_) {
        if(Clock::now()>=check) {
            if(!enabled_())return;
            check=Clock::now()+std::chrono::seconds(5);
        }
        pollfd events[]={{fd.n,POLLIN,0},{client,POLLIN,0}};
        int rc=::poll(events,2,250);
        if(rc<0||events[1].revents)return;
        if(!rc)continue;
        const auto n=::read(fd.n,data,sizeof data);
        if(n<=0||feed->fragmentedMp4())return;
        if(!started) {
            if(static_cast<unsigned char>(data[0])!=0x47||!sendAll(client,response.data(),response.size()))return;
            started=true;
        }
        if(!sendAll(client,data,n))return;
    }
}
}
