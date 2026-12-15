"""Run with the patched RESTfulAPI source directory as argument (C++17)."""
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(sys.argv[1])
src = (root / "events.cpp").read_text()
hdr = (root / "events.h").read_text()
row = hdr.split("struct SerEvent\n{", 1)[1].split("};", 1)[0]
assert "cEvent" not in row and "*" not in row
assert "e.Instance" not in src
assert "FileCaches" not in src.split("void JsonEventList::addEvent", 1)[1].split("void JsonEventList::finish", 1)[0]
bulk = src[src.index("  if ( from <= -1 )"):src.index("#endif", src.index("RESTFULAPI_EPG_SNAPSHOT"))+6]
# Exercise the exact request logic with scoped lock guards and a disappearing channel.
fixture = r"""
#include <cassert>
#include <chrono>
#include <string>
#include <vector>
#include <ctime>
using namespace std;
#define APIVERSNUM 20804
#define isyslog(...) ((void)0)
static int depth, releases, totalSeen, limit, fromValue, span, wanted;
static bool countOnly;
static vector<int> seen;
struct Guard {
    int level;
    Guard(int n):level(n) { assert(depth==n-1); ++depth; }
    ~Guard() { assert(depth==level); --depth; if(level==1) ++releases; }
};
#define LOCK_TIMERS_READ Guard t(1)
#define LOCK_CHANNELS_READ Guard c(depth==0?1:2)
#define LOCK_SCHEDULES_READ Guard s(3)
using tChannelID=int;
struct cChannel {
    int n;
    bool GroupSep() const { return n==2; }
    int GetChannelID() const { return n; }
};
struct {
    cChannel cs[4]={{1},{2},{3},{4}};
    const cChannel* First() const { return cs; }
    const cChannel* Next(const cChannel* p) const { return p==cs+3?nullptr:p+1; }
    bool GetByChannelID(int n) { assert(depth==3); return n!=3; }
} channels, *Channels=&channels;
struct cEvent {
    int n;
    int StartTime() const { return n*10; }
    int Duration() const { return 10; }
    int EventID() const { return n; }
};
struct cSchedule {
    cEvent es[4]={{1},{2},{3},{4}};
    const cSchedule* Events() const { return this; }
    const cEvent* First() const { return es; }
    const cEvent* Next(const cEvent* p) const { return p==es+3?nullptr:p+1; }
    int Count() const { return 4; }
} schedule;
struct {
    const cSchedule* GetSchedule(int id) { assert(id==1||id==4); return &schedule; }
} schedules, *Schedules=&schedules;
struct List {
    void activateLimit(int,int) {}
    void init() {}
    void addEvent(const cEvent* e) { assert(depth==3); seen.push_back(e->n); }
    void setTotal(int n) { totalSeen=n; }
    void finish() { assert(!depth && releases==4); }
};
void run() {
    struct {
        int getOptionAsInt(string k) { return k=="chevents"?limit:-1; }
        bool isFormat(string k) { return k==".json"; }
    } q;
    string channel_id, onlyCount=countOnly?"true":"";
    int from=fromValue, timespan=span, event_id=wanted, start_filter=-1, limit_filter=-1;
    auto eventList=new List;
    seen.clear(); releases=0;
"""
checks = r"""
    assert(false);
}
int main() {
    fromValue=20; span=10; wanted=-1; limit=160;
    run(); assert(totalSeen==6 && seen==vector<int>({2,3,2,3}));
    limit=1; run(); assert(seen==vector<int>({2,2}));
    wanted=3; run(); assert(seen==vector<int>({3,3}));
    wanted=-1; limit=0; span=0; run(); assert(seen==vector<int>({2,3,4,2,3,4}));
    countOnly=true; run(); assert(seen.empty() && totalSeen==6);
}
"""
with tempfile.TemporaryDirectory() as work:
    exe = Path(work) / "test"
    subprocess.run(["c++", "-std=c++17", "-x", "c++", "-", "-o", str(exe)],
                   input=fixture + bulk + checks, text=True, check=True)
    subprocess.run([str(exe)], check=True)
print("EPG_CHANNEL_LOCK_SCOPE_AND_FILTERS=PASS")
