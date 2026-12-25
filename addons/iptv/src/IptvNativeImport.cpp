// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvNativeImport.h"
#include "IptvPlaybackIdentity.h"
#include "Database.h"
#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <map>
#include <mutex>
#include <poll.h>
#include <set>
#include <sqlite3.h>
#include <sys/socket.h>
#include <unistd.h>

namespace vdrsuite::iptv {
namespace {
using State=NativeImportState;
using Clock=std::chrono::steady_clock;
using Lines=std::vector<std::string>;
std::mutex serial;

bool positive(const std::string& value,int& number) {
    const auto end=value.data()+value.size();
    const auto parsed=std::from_chars(value.data(),end,number);
    return parsed.ec==std::errc{}&&parsed.ptr==end&&number>0;
}

// No shell, configurable host, command passthrough or logging of VDR replies.
// Bound the complete exchange as well as each line and response.
class Session {
    int fd_=-1;
    std::string pending_;
    Clock::time_point deadline_=Clock::now()+std::chrono::seconds(12);
    bool wait(short events) {
        while(true) {
            const auto left=std::chrono::duration_cast<std::chrono::milliseconds>(deadline_-Clock::now()).count();
            if(left<=0)return false;
            pollfd p{fd_,events,0};
            int rc=::poll(&p,1,static_cast<int>(left));
            if(rc<0&&errno==EINTR)continue;
            return rc>0&&(p.revents&events);
        }
    }
    bool sendLine(const std::string& command) {
        if(command.size()>1024||command.find_first_of("\r\n")!=command.npos)return false;
        const auto wire=command+"\r\n";
        for(size_t offset=0;offset<wire.size();) {
            if(!wait(POLLOUT))return false;
            const auto sent=::send(fd_,wire.data()+offset,wire.size()-offset,MSG_NOSIGNAL);
            if(sent<0&&(errno==EINTR||errno==EAGAIN))continue;
            if(sent<=0)return false;
            offset+=sent;
        }
        return true;
    }
    bool receive(const std::string& code,Lines& lines,const std::string& empty={}) {
        size_t bytes=0;
        while(lines.size()<100000) {
            auto end=pending_.find('\n');
            while(end==pending_.npos) {
                if(pending_.size()>65536||!wait(POLLIN))return false;
                char data[8192];
                const auto n=::recv(fd_,data,sizeof data,0);
                if(n<0&&(errno==EINTR||errno==EAGAIN))continue;
                if(n<=0)return false;
                pending_.append(data,n);
                end=pending_.find('\n');
            }
            if(end>65536||(bytes+=end+1)>16*1024*1024)return false;
            auto line=pending_.substr(0,end);
            pending_.erase(0,end+1);
            if(!line.empty()&&line.back()=='\r')line.pop_back();
            if(!empty.empty()&&lines.empty()&&line==empty)return pending_.empty();
            if(line.size()<4||line.compare(0,3,code)||(line[3]!='-'&&line[3]!=' ')||
                line.find('\0')!=line.npos)return false;
            lines.push_back(line.substr(4));
            if(line[3]==' ')return pending_.empty();
        }
        return false;
    }
public:
    ~Session(){if(fd_>=0)::close(fd_);}
    bool open(unsigned port) {
        if(!port||port>65535)return false;
        fd_=::socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC|SOCK_NONBLOCK,0);
        if(fd_<0)return false;
        sockaddr_in a{};
        a.sin_family=AF_INET;a.sin_port=htons(port);a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        if(::connect(fd_,reinterpret_cast<sockaddr*>(&a),sizeof a)<0&&errno!=EINPROGRESS)return false;
        int error=0;socklen_t size=sizeof error;
        Lines greeting;
        return wait(POLLOUT)&&!::getsockopt(fd_,SOL_SOCKET,SO_ERROR,&error,&size)&&!error&&
            receive("220",greeting)&&greeting.size()==1&&greeting.front().find("VideoDiskRecorder")!=std::string::npos;
    }
    bool list(Lines& all,Lines& plugin) {
        return sendLine("LSTC :ids")&&receive("250",all,"550 No channels defined")&&
            sendLine("PLUG iptv LIPT")&&receive("250",plugin,"550 No iptv channels found");
    }
    bool create(const std::string& definition) {
        Lines reply;
        return sendLine("NEWC "+definition)&&receive("250",reply)&&reply.size()==1;
    }
};

struct Channel {int number;std::string definition;};
struct Inventory {
    std::map<std::string,Channel> channels;
    std::set<int> used;
    Lines plugin;
    bool read(Session& session) {
        Lines lines;
        if(!session.list(lines,plugin))return false;
        std::set<int> numbers;
        for(const auto& line:lines) {
            const auto a=line.find(' '),b=line.find(' ',a+1);
            int number=0;
            if(a==line.npos||b==line.npos||b<=a+1||!positive(line.substr(0,a),number)||
                !numbers.insert(number).second)return false;
            const auto id=line.substr(a+1,b-a-1),definition=line.substr(b+1);
            const auto colon=definition.find(':');
            if(colon==definition.npos||!channels.emplace(id,Channel{number,definition}).second)return false;
            if(id.rfind("I-",0)==0) {
                int frequency=0;
                if(!positive(definition.substr(colon+1,definition.find(':',colon+1)-colon-1),frequency))return false;
                used.insert(frequency);
            }
        }
        return true;
    }
    int verify(const std::string& id,const std::string& definition) const {
        const auto found=channels.find(id);
        if(found==channels.end()||found->second.definition!=definition)return 0;
        const auto n=found->second.number;
        const auto line=std::to_string(n)+" "+id+":"+definition.substr(0,definition.find(':'))+":CURL";
        return std::count(plugin.begin(),plugin.end(),line)==1?n:0;
    }
};
std::string nativeId(int tid){return "I-1-"+std::to_string(tid)+"-1";}
std::string definition(const NativeImportTarget& t,const NativeTsRoute& route,const std::string& name,int tid) {
    const auto id=std::to_string(tid);
    return name+":"+id+":S=0|P=0|F=CURL|U=http%3A//127.0.0.1%3A"+std::to_string(route.port)+
        "/iptv/"+t.source.sourceId+"/"+t.entryId+"|A=0:I:0:"+std::to_string(route.videoPid)+"="+
        std::to_string(route.videoType)+":"+std::to_string(route.audioPid)+"=@"+std::to_string(route.audioType)+
        ":0:0:1:1:"+id+":0";
}
bool valid(const NativeTsRoute& r) {
    return r.port>1023&&r.port<=65535&&r.videoPid>=32&&r.videoPid<8191&&r.audioPid>=32&&r.audioPid<8191&&
        r.audioPid!=r.videoPid&&(r.videoType==2||r.videoType==27||r.videoType==36)&&
        (r.audioType==3||r.audioType==4||r.audioType==15||r.audioType==17);
}
struct Query {
    sqlite3_stmt* s=nullptr;
    ~Query(){sqlite3_finalize(s);}
    bool bind(Database& db,const char* sql,const NativeImportTarget& t) {
        if(sqlite3_prepare_v2(db.handle(),sql,-1,&s,nullptr)!=SQLITE_OK)return false;
        int i=0;
        for(const auto* v:{&t.source.backendId,&t.source.sourceId,&t.entryId})
            if(sqlite3_bind_text(s,++i,v->data(),v->size(),SQLITE_TRANSIENT)!=SQLITE_OK)return false;
        return sqlite3_bind_int64(s,4,t.source.revision)==SQLITE_OK;
    }
};
bool reserve(Database& db,const NativeImportTarget& target,const Inventory& before,const std::string& name,int& tid,bool& existing) {
    auto lease=db.acquireTransactionLease();
    if(db.transactionActive()||!db.execute("CREATE TABLE IF NOT EXISTS iptv_native_binding("
        "backend TEXT NOT NULL,source TEXT NOT NULL,entry TEXT NOT NULL,revision INTEGER NOT NULL,"
        "tid INTEGER NOT NULL,verified INTEGER NOT NULL DEFAULT 0,"
        "PRIMARY KEY(backend,source,entry,revision),UNIQUE(backend,tid))"))return false;
    Query get;
    if(!get.bind(db,"SELECT tid FROM iptv_native_binding WHERE backend=?1 AND source=?2 AND entry=?3 AND revision=?4",target))return false;
    const int rc=sqlite3_step(get.s);
    if(rc==SQLITE_ROW) {
        existing=true;tid=sqlite3_column_int(get.s,0);
        return tid>=10000&&tid<=65535;
    }
    if(rc!=SQLITE_DONE)return false;
    std::set<std::string> native,plugin;
    for(const auto& line:before.plugin) {
        const auto sep=line.find(':');
        if(sep==line.npos||!plugin.insert(line.substr(0,sep)).second)return false;
    }
    for(const auto& item:before.channels) {
        if(item.first.rfind("I-",0)==0)native.insert(std::to_string(item.second.number)+" "+item.first);
        const auto& d=item.second.definition;
        if(d.substr(0,d.find_first_of(":,;"))==name){tid=-1;return false;}
    }
    if(native!=plugin){tid=-1;return false;}
    Query add;
    if(!add.bind(db,"INSERT OR IGNORE INTO iptv_native_binding(backend,source,entry,revision,tid) VALUES(?1,?2,?3,?4,?5)",target))return false;
    for(tid=10000;tid<=65535;++tid) {
        if(before.used.count(tid)||before.channels.count(nativeId(tid)))continue;
        if(sqlite3_bind_int(add.s,5,tid)!=SQLITE_OK||sqlite3_step(add.s)!=SQLITE_DONE)return false;
        if(sqlite3_changes(db.handle())==1)return true;
        // A competing owner may have reserved this entry. Never try another ID.
        if(sqlite3_reset(get.s)!=SQLITE_OK||sqlite3_step(get.s)!=SQLITE_DONE||sqlite3_reset(add.s)!=SQLITE_OK)return false;
    }
    return false;
}
bool verifyBinding(Database& db,const NativeImportTarget& t,int tid) {
    auto lease=db.acquireTransactionLease();
    Query q;
    return q.bind(db,"UPDATE iptv_native_binding SET verified=1 WHERE backend=?1 AND source=?2 AND entry=?3 "
        "AND revision=?4 AND tid=?5",t)&&sqlite3_bind_int(q.s,5,tid)==SQLITE_OK&&
        sqlite3_step(q.s)==SQLITE_DONE&&sqlite3_changes(db.handle())==1;
}
}

NativeImportResult IptvNativeImport::append(const NativeImportTarget& target,const Admission& allow,const Route& route) {
    std::unique_lock<std::mutex> lock(serial,std::try_to_lock);
    if(!lock||!allow||!route||!allow())return {State::notAdmitted};
    const auto& source=target.source;
    if(!parsePlaybackIdentity("iptv:"+source.sourceId+":"+source.activeGeneration+":"+target.entryId))
        return {State::stale};
    auto current=[&]()->std::optional<CatalogRow>{
        auto lease=db_.acquireTransactionLease();
        const auto item=catalog_.resolveActive(source,target.entryId);
        if(!item||item->kind!="live")return {};
        const auto selection=catalog_.selection(source);
        if(!selection||selection->version!=target.selectionVersion)return {};
        const auto page=catalog_.page(source,{},item->position-1,1,"",true);
        if(!page||page->size()!=1||page->front().entryId!=target.entryId)return {};
        return item;
    };
    const auto row=current();
    if(!row)return {State::stale};
    const auto& name=row->name;
    if(name.empty()||name.size()>128||name.front()==' '||name.back()==' '||name.find_first_of(":;,|")!=name.npos||
        std::any_of(name.begin(),name.end(),[](unsigned char c){return c<32||c==127;}))return {State::conflict};
    const auto ts=route(source,*row);
    if(!ts||!valid(*ts)||ts->port==port_)return {State::unavailable};
    Session session;
    Inventory before;
    if(!session.open(port_)||!before.read(session))return {State::unavailable};
    if(!allow()||!current())return {State::stale};
    int tid=0;bool existing=false;
    if(!reserve(db_,target,before,name,tid,existing))return {tid<0?State::conflict:State::unavailable};
    const auto id=nativeId(tid),line=definition(target,*ts,name,tid);
    auto verified=[&](const Inventory& inventory)->NativeImportResult {
        const int n=inventory.verify(id,line);
        if(!n||!allow()||!current()||!verifyBinding(db_,target,tid))return {State::outcomeUnknown};
        return {existing?State::alreadyVerified:State::verified,id,n};
    };
    if(existing)return verified(before);
    if(!allow()||!current()) {
        // This reservation is ours and NEWC has definitely not been sent.
        auto lease=db_.acquireTransactionLease();
        Query release;
        if(release.bind(db_,"DELETE FROM iptv_native_binding WHERE backend=?1 AND source=?2 "
            "AND entry=?3 AND revision=?4 AND tid=?5 AND verified=0",target)&&
            sqlite3_bind_int(release.s,5,tid)==SQLITE_OK)sqlite3_step(release.s);
        return {State::stale};
    }
    const bool acknowledged=session.create(line);
    Inventory after;
    if(acknowledged&&after.read(session))return verified(after);
    // A lost acknowledgement is not proof of failure. Reconnect for reads only.
    Session recovery;
    Inventory observed;
    if(recovery.open(port_)&&observed.read(recovery))return verified(observed);
    return {State::outcomeUnknown};
}
}
