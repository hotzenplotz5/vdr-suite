#include "IptvCatalogRepository.h"
#include "Database.h"
#include "IptvSearchFold.h"

#include <sqlite3.h>
#include <algorithm>
#include <climits>
#include <sstream>


namespace vdrsuite::iptv {
namespace {
class Statement {
public:
    Statement(Database& db, const char* sql) {
        if (db.handle() && sqlite3_prepare_v2(db.handle(), sql, -1, &s_, nullptr) != SQLITE_OK)
            s_ = nullptr;
    }
    ~Statement() { sqlite3_finalize(s_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;
    bool text(int i, const std::string& v) {
        return s_ && v.size() <= INT_MAX && sqlite3_bind_text(s_, i, v.data(),
            static_cast<int>(v.size()), SQLITE_TRANSIENT) == SQLITE_OK;
    }
    bool number(int i, std::int64_t v) { return s_ && sqlite3_bind_int64(s_, i, v) == SQLITE_OK; }
    int step() { return s_ ? sqlite3_step(s_) : SQLITE_ERROR; }
    bool reset() { return s_ && sqlite3_reset(s_) == SQLITE_OK && sqlite3_clear_bindings(s_) == SQLITE_OK; }
    std::string value(int i) {
        const auto* p = sqlite3_column_text(s_, i);
        return p ? std::string(reinterpret_cast<const char*>(p), sqlite3_column_bytes(s_, i)) : std::string{};
    }
    std::int64_t integer(int i) { return sqlite3_column_int64(s_, i); }
private:
    sqlite3_stmt* s_ = nullptr;
};
// SQLite's lower() folds ASCII only. Deterministic, connection local, no schema.
void foldFunction(sqlite3_context* context, int, sqlite3_value** values) {
    const auto* p = sqlite3_value_text(values[0]);
    const auto folded = foldSearch(p ? std::string(reinterpret_cast<const char*>(p),
        static_cast<std::size_t>(sqlite3_value_bytes(values[0]))) : std::string{});
    sqlite3_result_text(context, folded.data(), static_cast<int>(folded.size()), SQLITE_TRANSIENT);
}
// Per query, so a reopened connection needs no schema initialization. A busy
// re-registration keeps the existing function; a missing one fails the prepare.
void registerFold(Database& db) {
    if (db.handle()) sqlite3_create_function_v2(db.handle(), "iptv_fold", 1,
        SQLITE_UTF8 | SQLITE_DETERMINISTIC, nullptr, foldFunction, nullptr, nullptr, nullptr);
}
class Transaction {
public:
    explicit Transaction(Database& db) : db_(db), active_(!db.transactionActive() && db.execute("BEGIN IMMEDIATE;")) {}
    ~Transaction() { if (active_) db_.execute("ROLLBACK;"); }
    bool active() const { return active_; }
    bool commit() { if (!active_ || !db_.execute("COMMIT;")) return false; active_ = false; return true; }
private:
    Database& db_;
    bool active_;
};
std::string randomId(Database& db) {
    Statement s(db, "SELECT lower(hex(randomblob(16)));");
    return s.step() == SQLITE_ROW ? s.value(0) : std::string{};
}
bool key(Statement& s, const SourceMetadata& e) { return s.text(1,e.backendId) && s.text(2,e.sourceId); }
bool pending(Statement& s, const SourceMetadata& e, const std::string& g) {
    return key(s,e) && s.number(3,e.revision) && s.text(4,g);
}
bool changed(Database& db, Statement& s) { return s.step() == SQLITE_DONE && sqlite3_changes(db.handle()) == 1; }
SourceMetadata sourceRow(Statement& s) {
    return {s.value(0),s.value(1),s.value(2),s.value(3),s.integer(4),s.integer(5),s.value(6)};
}
}

bool IptvCatalogRepository::ensureSchema() {
    auto lease = db_.acquireTransactionLease();
    Transaction tx(db_);
    if (!tx.active() || !db_.execute(
        "CREATE TABLE IF NOT EXISTS iptv_sources ("
        "backend_id TEXT NOT NULL,source_id TEXT NOT NULL,name TEXT NOT NULL,kind TEXT NOT NULL,"
        "revision INTEGER NOT NULL,active_revision INTEGER NOT NULL DEFAULT 0,"
        "active_generation TEXT NOT NULL DEFAULT '',pending_generation TEXT NOT NULL DEFAULT '',"
        "PRIMARY KEY(backend_id,source_id));"
        "CREATE TABLE IF NOT EXISTS iptv_catalog_config (backend_id TEXT PRIMARY KEY,enabled INTEGER NOT NULL,"
        "countries TEXT NOT NULL,version INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS iptv_catalog_logo_consent (backend_id TEXT PRIMARY KEY);"
        "CREATE TABLE IF NOT EXISTS iptv_catalog_mapping (backend_id TEXT,source_id TEXT,name TEXT,grp TEXT,"
        "kind TEXT,hint_key TEXT,channel_id TEXT NOT NULL,feed_id TEXT NOT NULL,channel_name TEXT NOT NULL,"
        "PRIMARY KEY(backend_id,source_id,name,grp,kind,hint_key));"
        "CREATE TABLE IF NOT EXISTS iptv_schedule (backend_id TEXT,source_id TEXT,revision INTEGER NOT NULL,"
        "actor TEXT NOT NULL,activation INTEGER NOT NULL,version INTEGER NOT NULL,hours INTEGER NOT NULL,"
        "due INTEGER NOT NULL,PRIMARY KEY(backend_id,source_id));"
        "CREATE TABLE IF NOT EXISTS iptv_guide (backend_id TEXT,source_id TEXT,revision INTEGER NOT NULL,"
        "version INTEGER NOT NULL,settings TEXT NOT NULL,PRIMARY KEY(backend_id,source_id));"
        "CREATE TABLE IF NOT EXISTS iptv_selection (backend_id TEXT,source_id TEXT,version INTEGER NOT NULL,"
        "choices TEXT NOT NULL,PRIMARY KEY(backend_id,source_id));"
        "CREATE TABLE IF NOT EXISTS iptv_language (backend_id TEXT,source_id TEXT,group_name TEXT,language TEXT NOT NULL,"
        "PRIMARY KEY(backend_id,source_id,group_name));"
        "CREATE TABLE IF NOT EXISTS iptv_catalog_entries ("
        "backend_id TEXT NOT NULL,source_id TEXT NOT NULL,generation TEXT NOT NULL,"
        "entry_id TEXT NOT NULL,position INTEGER NOT NULL CHECK(position>=0),"
        "name TEXT NOT NULL,group_name TEXT NOT NULL,kind TEXT NOT NULL,provider_hint TEXT NOT NULL,"
        "PRIMARY KEY(backend_id,source_id,generation,entry_id),"
        "UNIQUE(backend_id,source_id,generation,position),"
        "FOREIGN KEY(backend_id,source_id) REFERENCES iptv_sources(backend_id,source_id));"
        "CREATE INDEX IF NOT EXISTS iptv_catalog_group_page ON iptv_catalog_entries"
        "(backend_id,source_id,generation,group_name,position);"
        "CREATE TABLE IF NOT EXISTS iptv_vod_state (backend_id TEXT NOT NULL,source_id TEXT NOT NULL,"
        "revision INTEGER NOT NULL,generation TEXT NOT NULL,PRIMARY KEY(backend_id,source_id));"
        "CREATE TABLE IF NOT EXISTS iptv_vod_entries (backend_id TEXT NOT NULL,source_id TEXT NOT NULL,"
        "generation TEXT NOT NULL,vod_id TEXT NOT NULL,type TEXT NOT NULL,series_id TEXT NOT NULL,"
        "season INTEGER NOT NULL,episode INTEGER NOT NULL,title TEXT NOT NULL,search_title TEXT NOT NULL,"
        "category TEXT NOT NULL,year INTEGER NOT NULL,rating INTEGER NOT NULL,language TEXT NOT NULL,"
        "quality TEXT NOT NULL,plot TEXT NOT NULL,container TEXT NOT NULL,provider_id INTEGER NOT NULL,"
        "PRIMARY KEY(backend_id,source_id,generation,vod_id));"
        "CREATE INDEX IF NOT EXISTS iptv_vod_browse ON iptv_vod_entries"
        "(backend_id,source_id,generation,type,search_title,vod_id);"
        "CREATE INDEX IF NOT EXISTS iptv_vod_episodes ON iptv_vod_entries"
        "(backend_id,source_id,generation,series_id,season,episode,vod_id);"))return false;
    // Existing generations have no derived metadata until their next refresh.
    Statement columns(db_,"SELECT count(*) FROM pragma_table_info('iptv_catalog_entries') WHERE name='classification'");
    if(columns.step()!=SQLITE_ROW)return false;
    const bool present=columns.integer(0)!=0;
    if(columns.step()!=SQLITE_DONE)return false;
    // Schema initialization precedes worker startup. Discard invisible staging
    // generations left by an interrupted VOD refresh, never the active snapshot.
    return (present||db_.execute("ALTER TABLE iptv_catalog_entries ADD COLUMN classification TEXT NOT NULL DEFAULT 'ZZot:xx:'"))&&
        db_.execute("DELETE FROM iptv_vod_entries WHERE NOT EXISTS (SELECT 1 FROM iptv_vod_state s "
            "WHERE s.backend_id=iptv_vod_entries.backend_id AND s.source_id=iptv_vod_entries.source_id "
            "AND s.generation=iptv_vod_entries.generation)")&&tx.commit();
}
std::optional<std::string> IptvCatalogRepository::allocateSourceId() {
    auto lease = db_.acquireTransactionLease();
    auto id = randomId(db_);
    return id.empty() ? std::nullopt : std::optional<std::string>{std::move(id)};
}
std::optional<SourceMetadata> IptvCatalogRepository::create(const std::string& backend,
    const std::string& name, const std::string& kind) {
    const auto id = allocateSourceId();
    return id ? createPrepared(backend,*id,name,kind) : std::nullopt;
}
std::optional<SourceMetadata> IptvCatalogRepository::createPrepared(const std::string& backend,
    const std::string& id, const std::string& name, const std::string& kind) {
    if (id.size()!=32 || !std::all_of(id.begin(),id.end(),[](char c) {
        return (c>='0'&&c<='9')||(c>='a'&&c<='f');
    })) return std::nullopt;
    auto lease = db_.acquireTransactionLease();
    Statement s(db_, "INSERT INTO iptv_sources(backend_id,source_id,name,kind,revision) "
        "SELECT ?1,?2,?3,?4,1 WHERE NOT EXISTS (SELECT 1 FROM iptv_sources WHERE source_id=?2);");
    if (backend.empty() || name.empty() || kind.empty() || !s.text(1,backend) ||
        !s.text(2,id) || !s.text(3,name) || !s.text(4,kind) || !changed(db_,s)) return std::nullopt;
    return SourceMetadata{backend,id,name,kind,1,0,{}};
}
std::optional<SourceMetadata> IptvCatalogRepository::read(const std::string& backend, const std::string& source) {
    auto lease = db_.acquireTransactionLease();
    Statement s(db_, "SELECT backend_id,source_id,name,kind,revision,active_revision,active_generation "
        "FROM iptv_sources WHERE backend_id=?1 AND source_id=?2;");
    if (!s.text(1,backend) || !s.text(2,source) || s.step()!=SQLITE_ROW) return std::nullopt;
    return sourceRow(s);
}
std::optional<std::vector<SourceMetadata>> IptvCatalogRepository::list(const std::string& backend) {
    auto lease = db_.acquireTransactionLease();
    Statement s(db_, "SELECT backend_id,source_id,name,kind,revision,active_revision,active_generation "
        "FROM iptv_sources WHERE backend_id=?1 ORDER BY name,source_id;");
    if (!s.text(1,backend)) return std::nullopt;
    std::vector<SourceMetadata> result;
    int rc;
    while ((rc=s.step())==SQLITE_ROW) result.push_back(sourceRow(s));
    if (rc!=SQLITE_DONE) return std::nullopt;
    return result;
}
bool IptvCatalogRepository::update(const SourceMetadata& e, const std::string& name, const std::string& kind) {
    auto lease = db_.acquireTransactionLease();
    Statement s(db_, "UPDATE iptv_sources SET name=?4,kind=?5,revision=revision+1,pending_generation='' "
        "WHERE backend_id=?1 AND source_id=?2 AND revision=?3;");
    return !name.empty() && !kind.empty() && key(s,e) && s.number(3,e.revision) &&
        s.text(4,name) && s.text(5,kind) && changed(db_,s);
}
std::optional<std::string> IptvCatalogRepository::begin(const SourceMetadata& e) {
    auto lease = db_.acquireTransactionLease();
    const auto g = randomId(db_);
    Statement s(db_, "UPDATE iptv_sources SET pending_generation=?4 "
        "WHERE backend_id=?1 AND source_id=?2 AND revision=?3 AND active_generation=?5;");
    if (g.empty() || !pending(s,e,g) || !s.text(5,e.activeGeneration) || !changed(db_,s)) return std::nullopt;
    return g;
}
bool IptvCatalogRepository::append(const SourceMetadata& e, const std::string& g, const std::vector<CatalogRow>& rows) {
    if (g.empty() || rows.empty() || rows.size()>1000) return false;
    auto lease = db_.acquireTransactionLease();
    Transaction tx(db_);
    if (!tx.active()) return false;
    Statement check(db_, "SELECT 1 FROM iptv_sources WHERE backend_id=?1 AND source_id=?2 AND revision=?3 AND pending_generation=?4;");
    if (!pending(check,e,g) || check.step()!=SQLITE_ROW || check.step()!=SQLITE_DONE) return false;
    Statement s(db_, "INSERT INTO iptv_catalog_entries(backend_id,source_id,generation,entry_id,position,name,group_name,kind,provider_hint,classification) "
        "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10);");
    for (const auto& row : rows) {
        if (row.entryId.empty() || !key(s,e) || !s.text(3,g) || !s.text(4,row.entryId) || !s.number(5,row.position) ||
            !s.text(6,row.name) || !s.text(7,row.group) || !s.text(8,row.kind) || !s.text(9,row.providerHint) || !s.text(10,row.classification) ||
            s.step()!=SQLITE_DONE || !s.reset()) return false;
    }
    return tx.commit();
}
bool IptvCatalogRepository::publish(const SourceMetadata& e, const std::string& g, std::int64_t count,
    const std::function<bool()>& mayPublish) {
    if (g.empty() || count<=0) return false;
    auto lease = db_.acquireTransactionLease();
    if(mayPublish&&!mayPublish()) return false;
    // Unique nonnegative positions plus count and endpoints prove a complete contiguous generation.
    Statement s(db_, "UPDATE iptv_sources SET active_generation=?4,active_revision=revision,pending_generation='' "
        "WHERE backend_id=?1 AND source_id=?2 AND revision=?3 AND pending_generation=?4 "
        "AND (SELECT count(*)=?5 AND min(position)=0 AND max(position)=?5-1 FROM iptv_catalog_entries "
        "WHERE backend_id=?1 AND source_id=?2 AND generation=?4);");
    return pending(s,e,g) && s.number(5,count) && changed(db_,s);
}
std::optional<CatalogRow> IptvCatalogRepository::resolveActive(const SourceMetadata& e, const std::string& entryId) {
    if (e.activeGeneration.empty() || entryId.empty() || e.revision!=e.activeRevision) return std::nullopt;
    auto lease = db_.acquireTransactionLease();
    Statement s(db_, "SELECT c.entry_id,c.name,c.group_name,c.kind,c.provider_hint,c.position "
        "FROM iptv_catalog_entries c JOIN iptv_sources m ON m.backend_id=c.backend_id AND m.source_id=c.source_id "
        "WHERE m.backend_id=?1 AND m.source_id=?2 AND m.revision=?3 AND m.active_revision=m.revision "
        "AND m.active_generation=?4 AND c.generation=m.active_generation AND c.entry_id=?5;");
    if (!pending(s,e,e.activeGeneration) || !s.text(5,entryId) || s.step()!=SQLITE_ROW) return std::nullopt;
    return CatalogRow{s.value(0),s.value(1),s.value(2),s.value(3),s.value(4),s.integer(5)};
}
bool IptvCatalogRepository::abandon(const SourceMetadata& e, const std::string& g) {
    if (g.empty()) return false;
    auto lease = db_.acquireTransactionLease();
    Statement s(db_, "UPDATE iptv_sources SET pending_generation='' "
        "WHERE backend_id=?1 AND source_id=?2 AND revision=?3 AND pending_generation=?4;");
    return pending(s,e,g) && changed(db_,s);
}
std::optional<std::int64_t> IptvCatalogRepository::pruneInactive(const SourceMetadata& e, const std::string& g) {
    if (g.empty()) return std::nullopt;
    auto lease = db_.acquireTransactionLease();
    Statement s(db_, "DELETE FROM iptv_catalog_entries WHERE rowid IN (SELECT rowid FROM iptv_catalog_entries "
        "WHERE backend_id=?1 AND source_id=?2 AND generation=?3 LIMIT 1000) AND NOT EXISTS "
        "(SELECT 1 FROM iptv_sources WHERE backend_id=?1 AND source_id=?2 "
        "AND (active_generation=?3 OR pending_generation=?3));");
    if (!key(s,e) || !s.text(3,g) || s.step()!=SQLITE_DONE) return std::nullopt;
    return sqlite3_changes(db_.handle());
}
namespace {
bool code(const std::string& value,bool upper=false) {
    return value.size()==2 && value.find_first_not_of(upper?"ABCDEFGHIJKLMNOPQRSTUVWXYZ":"abcdefghijklmnopqrstuvwxyz")==value.npos;
}
bool choicesValid(const std::string& value) {
    if(value.size()>2048 || std::count(value.begin(),value.end(),'|')!=2)return false;
    std::istringstream input(value);
    for(int i=0;i<3;++i) {
        std::string part;
        if(!std::getline(input,part,'|')||part.empty()||part.back()==',')return false;
        if(part=="*"||part=="-")continue;
        if(std::count(part.begin(),part.end(),',')>=256)return false;
        std::istringstream list(part);
        for(std::string item;std::getline(list,item,',');)if(!code(item,i==1))return false;
    }
    return true;
}
bool preferences(Database& db,const SourceMetadata& e,IptvSelection& result) {
    Statement s(db,"SELECT version,choices FROM iptv_selection WHERE backend_id=?1 AND source_id=?2");
    if(!key(s,e))return false;
    const auto rc=s.step();
    if(rc==SQLITE_DONE)return true;
    if(rc!=SQLITE_ROW)return false;
    result.version=s.integer(0);
    result.choices=s.value(1);
    return choicesValid(result.choices);
}
// All SQL fragments below are fixed or consist of validated two-letter codes.
// Keep the unfiltered query for internal generation matching and initial imports.
std::optional<std::string> predicate(Database& db,const SourceMetadata& e,bool filtered) {
    IptvSelection prefs;
    if(filtered&&!preferences(db,e,prefs))return {};
    std::istringstream input(prefs.choices);
    std::string sql;
    for(int i=0;i<3;++i) {
        std::string part;
        std::getline(input,part,'|');
        if(part=="*")continue;
        if(part=="-")return " AND 0 ";
        if(i==0) {
            sql+=" AND EXISTS (SELECT 1 FROM (SELECT '";
            for(char c:part) {
                if(c==',')sql+="' AS lang UNION ALL SELECT '";
                else sql+=c;
            }
            sql+="' AS lang) WHERE instr(COALESCE((SELECT ':'||language||':' FROM iptv_language l "
                "WHERE l.backend_id=?1 AND l.source_id=?2 AND l.group_name=iptv_catalog_entries.group_name),"
                "CASE WHEN classification LIKE '____:%' THEN classification ELSE ':xx:' END),':'||lang||':')>0) ";
        } else {
            sql+=" AND instr(',"+part+",', ','||";
            sql+=i==1?"CASE WHEN classification LIKE '____:%' THEN substr(classification,1,2) ELSE 'ZZ' END":
                "CASE WHEN classification LIKE '____:%' THEN substr(classification,3,2) ELSE 'ot' END";
            sql+="||',')>0 ";
        }
    }
    return sql;
}
}
std::optional<IptvSelection> IptvCatalogRepository::selection(const SourceMetadata& e) {
    auto lease=db_.acquireTransactionLease();
    const auto current=read(e.backendId,e.sourceId);
    IptvSelection result;
    if(!current||current->activeGeneration!=e.activeGeneration||e.activeGeneration.empty()||
        !preferences(db_,e,result))return {};
    Statement schedule(db_,"SELECT version,hours,due FROM iptv_schedule WHERE backend_id=?1 AND source_id=?2 AND revision=?3");
    if(!key(schedule,e)||!schedule.number(3,current->revision))return {};
    const int scheduled=schedule.step();
    if(scheduled==SQLITE_ROW) {
        result.schedule.version=schedule.integer(0);
        result.schedule.hours=schedule.integer(1);
        result.schedule.due=schedule.integer(2);
    } else if(scheduled!=SQLITE_DONE)return {};
    Statement guide(db_,"SELECT version,settings FROM iptv_guide WHERE backend_id=?1 AND source_id=?2 AND revision=?3");
    if(!key(guide,e)||!guide.number(3,current->revision))return {};
    const int state=guide.step();
    if(state==SQLITE_ROW) {
        result.guideVersion=guide.integer(0);
        result.guide=guide.value(1);
    } else if(state!=SQLITE_DONE)return {};
    Statement rows(db_,"SELECT classification,c.group_name,coalesce(l.language,''),count(*) FROM iptv_catalog_entries c "
        "LEFT JOIN iptv_language l ON l.backend_id=c.backend_id AND l.source_id=c.source_id AND l.group_name=c.group_name "
        "WHERE c.backend_id=?1 AND c.source_id=?2 AND c.generation=?3 GROUP BY classification,c.group_name LIMIT 8193");
    if(!key(rows,e)||!rows.text(3,e.activeGeneration))return {};
    int rc;
    size_t bytes=0;
    while((rc=rows.step())==SQLITE_ROW) {
        auto tag=rows.value(0),group=rows.value(1);
        // Project only validated classification codes.
        if(tag.size()<8 || tag[4]!=':' || !code(tag.substr(0,2),true) || !code(tag.substr(2,2)) ||
            tag.back()!=':' || (tag.size()-5)%3!=0)tag="ZZot:xx:";
        for(size_t n=5;n<tag.size();n+=3)if(!code(tag.substr(n,2))||tag[n+2]!=':'){tag="ZZot:xx:";break;}
        bytes+=group.size()+tag.size();
        if(bytes>1024*1024 || result.facets.size()>=8192)return {};
        result.facets.push_back({tag,group,rows.value(2),rows.integer(3)});
    }
    if(rc!=SQLITE_DONE)return {};
    return result;
}
bool IptvCatalogRepository::saveSchedule(const SourceMetadata& e,const PlaylistSchedule& p) {
    if(p.actor.empty()||p.actor.size()>160||p.activation<=0||p.version<0||p.version==INT64_MAX||
       (p.hours!=0&&p.hours!=6&&p.hours!=12&&p.hours!=24)||e.activeGeneration.empty())return false;
    auto lease=db_.acquireTransactionLease();
    Statement save(db_,"INSERT INTO iptv_schedule SELECT ?1,?2,?3,?4,?5,?6+1,?7,"
        "CASE WHEN ?7=0 THEN 0 ELSE CAST(strftime('%s','now') AS INTEGER)+?7*3600 END "
        "FROM iptv_sources WHERE backend_id=?1 AND source_id=?2 AND revision=?3 AND active_revision=?3 "
        "AND active_generation=?8 AND ?6=COALESCE((SELECT version FROM iptv_schedule "
        "WHERE backend_id=?1 AND source_id=?2 AND revision=?3),0) "
        "ON CONFLICT(backend_id,source_id) DO UPDATE SET revision=?3,actor=?4,activation=?5,"
        "version=?6+1,hours=?7,due=excluded.due");
    return key(save,e)&&save.number(3,e.revision)&&save.text(4,p.actor)&&save.number(5,p.activation)&&
        save.number(6,p.version)&&save.number(7,p.hours)&&save.text(8,e.activeGeneration)&&changed(db_,save);
}
std::optional<PlaylistSchedule> IptvCatalogRepository::nextSchedule(const std::string& backend,std::int64_t time) {
    auto lease=db_.acquireTransactionLease();
    Statement s(db_,"SELECT p.source_id,p.actor,p.revision,p.activation,p.version,p.due,p.hours "
        "FROM iptv_schedule p JOIN iptv_sources c USING(backend_id,source_id,revision) "
        "WHERE p.backend_id=?1 AND p.hours IN (6,12,24) AND p.due<=?2 AND c.active_revision=p.revision "
        "ORDER BY p.due,p.source_id LIMIT 1");
    if(!s.text(1,backend)||!s.number(2,time)||s.step()!=SQLITE_ROW)return {};
    return PlaylistSchedule{s.value(0),s.value(1),s.integer(2),s.integer(3),s.integer(4),s.integer(5),s.integer(6)};
}
void IptvCatalogRepository::deferSchedule(const std::string& backend,const PlaylistSchedule& p,std::int64_t next) {
    auto lease=db_.acquireTransactionLease();
    Statement s(db_,"UPDATE iptv_schedule SET due=?1 WHERE backend_id=?2 AND source_id=?3 "
        "AND revision=?4 AND version=?5 AND due=?6");
    if(s.number(1,next)&&s.text(2,backend)&&s.text(3,p.source)&&s.number(4,p.revision)&&
       s.number(5,p.version)&&s.number(6,p.due))s.step();
}
bool IptvCatalogRepository::scheduleCurrent(const std::string& backend,const PlaylistSchedule& p) {
    auto lease=db_.acquireTransactionLease();
    Statement s(db_,"SELECT c.pending_generation FROM iptv_schedule p JOIN iptv_sources c "
        "USING(backend_id,source_id,revision) WHERE backend_id=?1 AND source_id=?2 AND revision=?3 "
        "AND p.version=?4 AND p.hours>0");
    if(!s.text(1,backend)||!s.text(2,p.source)||!s.number(3,p.revision)||!s.number(4,p.version)||
       s.step()!=SQLITE_ROW)return false;
    const auto pending=s.value(0);
    if(pending.empty())return true;
    Statement table(db_,"SELECT count(*) FROM sqlite_master WHERE type='table' AND name='iptv_native_binding'");
    if(table.step()!=SQLITE_ROW)return false;
    if(!table.integer(0))return true;
    Statement lost(db_,"SELECT 1 FROM iptv_native_binding b WHERE backend=?1 AND source=?2 "
        "AND revision=?3 AND verified=1 AND NOT EXISTS (SELECT 1 FROM iptv_catalog_entries c "
        "WHERE c.backend_id=?1 AND c.source_id=?2 AND c.generation=?4 AND c.entry_id=b.entry AND c.kind='live') LIMIT 1");
    return lost.text(1,backend)&&lost.text(2,p.source)&&lost.number(3,p.revision)&&lost.text(4,pending)&&
        lost.step()==SQLITE_DONE;
}
IptvCatalogConfig IptvCatalogRepository::catalogConfig(const std::string& backend) {
    auto lease=db_.acquireTransactionLease();
    Statement s(db_,"SELECT enabled,countries,version,EXISTS(SELECT 1 FROM iptv_catalog_logo_consent "
        "WHERE backend_id=?1) FROM iptv_catalog_config WHERE backend_id=?1");
    if(!s.text(1,backend)||s.step()!=SQLITE_ROW)return {};
    return {s.integer(0)!=0,s.value(1),s.integer(2),s.integer(3)!=0};
}
bool IptvCatalogRepository::saveCatalogConfig(const std::string& backend,std::int64_t version,
    bool enabled,const std::string& countries,bool logos) {
    if(backend.empty()||version<0||version==INT64_MAX||countries.size()>256||
       countries.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ,")!=countries.npos)return false;
    auto lease=db_.acquireTransactionLease();
    Transaction tx(db_);
    if(!tx.active()||catalogConfig(backend).version!=version)return false;
    Statement s(db_,"INSERT OR REPLACE INTO iptv_catalog_config VALUES(?1,?2,?3,?4)");
    return s.text(1,backend)&&s.number(2,enabled?1:0)&&s.text(3,countries)&&s.number(4,version+1)&&
        changed(db_,s)&&[&]{
            Statement consent(db_,enabled&&logos?"INSERT OR REPLACE INTO iptv_catalog_logo_consent VALUES(?1)":
                "DELETE FROM iptv_catalog_logo_consent WHERE backend_id=?1");
            return consent.text(1,backend)&&consent.step()==SQLITE_DONE;
        }()&&tx.commit();
}
std::vector<IptvCatalogMapping> IptvCatalogRepository::catalogMappings(const SourceMetadata& e) {
    auto lease=db_.acquireTransactionLease();
    std::vector<IptvCatalogMapping> out;
    Statement s(db_,"SELECT name,grp,kind,hint_key,channel_id,feed_id,channel_name "
        "FROM iptv_catalog_mapping WHERE backend_id=?1 AND source_id=?2");
    if(!key(s,e))return out;
    while(s.step()==SQLITE_ROW)
        out.push_back({s.value(0),s.value(1),s.value(2),s.value(3),s.value(4),s.value(5),s.value(6)});
    return out;
}
bool IptvCatalogRepository::saveCatalogMapping(const SourceMetadata& e,const IptvCatalogMapping& m) {
    auto lease=db_.acquireTransactionLease();
    Transaction tx(db_);
    if(!tx.active())return false;
    const auto current=read(e.backendId,e.sourceId);
    if(!current||current->revision!=e.revision||current->activeGeneration!=e.activeGeneration)return false;
    const bool remove=m.channelId.empty();
    Statement s(db_,remove?"DELETE FROM iptv_catalog_mapping WHERE backend_id=?1 AND source_id=?2 "
        "AND name=?3 AND grp=?4 AND kind=?5 AND hint_key=?6":
        "INSERT OR REPLACE INTO iptv_catalog_mapping VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9)");
    if(!key(s,e)||!s.text(3,m.name)||!s.text(4,m.group)||!s.text(5,m.kind)||!s.text(6,m.hintKey))return false;
    if(!remove&&(!s.text(7,m.channelId)||!s.text(8,m.feedId)||!s.text(9,m.channelName)))return false;
    return s.step()==SQLITE_DONE&&tx.commit();
}
bool IptvCatalogRepository::saveGuide(const SourceMetadata& e,std::int64_t version,const std::string& settings) {
    if(version<0||version==INT64_MAX||settings.size()>32768||e.activeGeneration.empty())return false;
    const auto first=settings.find('|'),second=settings.find('|',first+1);
    if(first==settings.npos||second==settings.npos)return false;
    const auto hours=settings.substr(0,first),minutes=settings.substr(first+1,second-first-1);
    const auto third=settings.find('|',second+1);
    const auto mapping=settings.substr(second+1,third==settings.npos?settings.npos:third-second-1);
    const auto backend=third==settings.npos?std::string{}:settings.substr(third+1);
    if(third!=settings.npos&&backend!="server"&&backend!="extepg"&&backend!="epgd")return false;
    if(minutes.empty())return false;
    if(hours!="0"&&hours!="6"&&hours!="12"&&hours!="24")return false;
    const auto digits=minutes.substr(minutes.front()=='-'?1:0);
    if(digits.empty()||digits.size()>4||digits.find_first_not_of("0123456789")!=digits.npos||
       (digits.size()==4&&digits>"1440"))return false;
    std::vector<std::string> ids;
    std::istringstream pairs(mapping);
    std::string pair;
    while(std::getline(pairs,pair,',')) {
        const auto id=pair.substr(0,11);
        if(pair.size()<13||pair.size()>140||id.substr(0,4)!="I-1-"||id.substr(9)!="-1"||
           id.substr(4,5).find_first_not_of("0123456789")!=id.npos||pair[11]!='='||
           !validXmltvGuideId(pair.substr(12))||ids.size()>=256||std::find(ids.begin(),ids.end(),id)!=ids.end())return false;
        ids.push_back(id);
    }
    if(!mapping.empty()&&mapping.back()==',')return false;
    auto lease=db_.acquireTransactionLease();
    Transaction tx(db_);
    if(!tx.active())return false;
    const auto current=read(e.backendId,e.sourceId);
    if(!current||current->revision!=e.revision||current->activeRevision!=e.revision||
       current->activeGeneration!=e.activeGeneration)return false;
    if(!ids.empty()) {
        Statement bound(db_,"SELECT 1 FROM iptv_native_binding WHERE backend=?1 AND source=?2 "
            "AND revision=?3 AND verified=1 AND tid=?4");
        for(const auto& id:ids) {
            if(!key(bound,e)||!bound.number(3,e.revision)||!bound.number(4,std::stoi(id.substr(4,5)))||
               bound.step()!=SQLITE_ROW||!bound.reset())return false;
        }
    }
    // Older clients sending the three-field guide format keep the explicitly
    // selected backend. Only a new client sending |server resets the choice.
    std::string stored=backend=="server"?settings.substr(0,third):settings;
    if(third==settings.npos) {
        Statement existing(db_,"SELECT settings FROM iptv_guide WHERE backend_id=?1 AND source_id=?2 AND revision=?3");
        if(!key(existing,e)||!existing.number(3,e.revision))return false;
        const int row=existing.step();
        if(row==SQLITE_ROW) {
            const auto prior=existing.value(0);
            const auto a=prior.find('|'),b=prior.find('|',a+1),c=prior.find('|',b+1);
            if(a!=prior.npos&&b!=prior.npos&&c!=prior.npos) {
                const auto old=prior.substr(c+1);
                if(old!="server"&&old!="extepg"&&old!="epgd")return false;
                if(old!="server")stored+='|'+old;
            }
        } else if(row!=SQLITE_DONE)return false;
    }
    if(stored.size()>32768)return false;
    Statement save(db_,"INSERT INTO iptv_guide(backend_id,source_id,revision,version,settings) "
        "SELECT ?1,?2,?3,?4+1,?5 WHERE ?4=COALESCE((SELECT version FROM iptv_guide "
        "WHERE backend_id=?1 AND source_id=?2 AND revision=?3),0) "
        "ON CONFLICT(backend_id,source_id) DO UPDATE SET revision=?3,version=?4+1,settings=?5");
    return key(save,e)&&save.number(3,e.revision)&&save.number(4,version)&&save.text(5,stored)&&
           changed(db_,save)&&tx.commit();
}
bool IptvCatalogRepository::saveSelection(const SourceMetadata& e,std::int64_t version,
    const std::string& choices,const std::vector<std::pair<std::string,std::string>>& corrections) {
    if(!choicesValid(choices)||corrections.size()>256||e.activeGeneration.empty())return false;
    auto lease=db_.acquireTransactionLease();
    Transaction tx(db_);
    if(!tx.active())return false;
    const auto current=read(e.backendId,e.sourceId);
    IptvSelection prefs;
    if(!current||current->activeGeneration!=e.activeGeneration||current->revision!=e.revision||
        !preferences(db_,e,prefs)||prefs.version!=version||version==INT64_MAX)return false;
    Statement save(db_,"INSERT OR REPLACE INTO iptv_selection VALUES(?1,?2,?3,?4)");
    if(!key(save,e)||!save.number(3,version+1)||!save.text(4,choices)||!changed(db_,save))return false;
    Statement set(db_,"INSERT OR REPLACE INTO iptv_language VALUES(?1,?2,?3,?4)");
    Statement clear(db_,"DELETE FROM iptv_language WHERE backend_id=?1 AND source_id=?2 AND group_name=?3");
    Statement exists(db_,"SELECT 1 FROM iptv_catalog_entries WHERE backend_id=?1 AND source_id=?2 "
        "AND generation=?3 AND group_name=?4 LIMIT 1");
    for(const auto& item:corrections) {
        if(!key(exists,e)||!exists.text(3,e.activeGeneration)||!exists.text(4,item.first)||
            exists.step()!=SQLITE_ROW||!exists.reset())return false;
        const bool remove=item.second.empty();
        auto& stmt=remove?clear:set;
        if(item.first.size()>4096||!key(stmt,e)||!stmt.text(3,item.first)||
            (!remove&&(!code(item.second)||!stmt.text(4,item.second)))||
            stmt.step()!=SQLITE_DONE||!stmt.reset())return false;
    }
    return tx.commit();
}

std::optional<std::vector<CatalogRow>> IptvCatalogRepository::page(const SourceMetadata& e,
    const std::optional<std::string>& group, std::int64_t after, std::int64_t limit, const std::string& search, bool filtered,
    const std::vector<std::string>& entryIds, std::int64_t* total, bool nativeOnly) {
    auto lease = db_.acquireTransactionLease();
    const auto current = read(e.backendId,e.sourceId);
    if (!current || current->activeGeneration!=e.activeGeneration || limit<0 ||
        search.size()>256 || search.find('\0')!=search.npos) return std::nullopt;
    std::vector<CatalogRow> result;
    if (e.activeGeneration.empty()) return result;
    if(nativeOnly) {
        if(total)*total=0;
        if(current->activeRevision!=current->revision)return result;
        Statement table(db_,"SELECT count(*) FROM sqlite_master WHERE type='table' AND name='iptv_native_binding'");
        if(table.step()!=SQLITE_ROW)return {};
        if(!table.integer(0))return result;
    }
    const auto where=predicate(db_,e,filtered);
    if(!where)return {};
    if(entryIds.size()>100)return {};
    registerFold(db_);
    std::string scope=" FROM iptv_catalog_entries WHERE backend_id=?1 AND source_id=?2 AND generation=?3 ";
    if(group)scope+="AND group_name=?6 ";
    scope+="AND (?7='' OR instr(iptv_fold(name),?7)>0 OR instr(iptv_fold(group_name),?7)>0) ";
    scope+=*where;
    const int nativeRevisionParameter=8+static_cast<int>(entryIds.size());
    if(nativeOnly)scope+=" AND kind='live' AND EXISTS (SELECT 1 FROM iptv_native_binding b "
        "WHERE b.backend=iptv_catalog_entries.backend_id AND b.source=iptv_catalog_entries.source_id "
        "AND b.entry=iptv_catalog_entries.entry_id AND b.revision=?"+std::to_string(nativeRevisionParameter)+
        " AND b.verified=1 AND b.tid BETWEEN 10000 AND 65535)";
    if(!entryIds.empty()){
        scope+=" AND entry_id IN (";
        for(std::size_t i=0;i<entryIds.size();++i)
            scope+=(i?",?":"?")+std::to_string(8+i);
        scope+=")";
    }
    auto bindScope=[&](Statement& query){
        if(!key(query,e)||!query.text(3,e.activeGeneration)||(group&&!query.text(6,*group))||
           !query.text(7,foldSearch(search))||(nativeOnly&&!query.number(nativeRevisionParameter,current->revision)))return false;
        for(std::size_t i=0;i<entryIds.size();++i)
            if(!query.text(static_cast<int>(8+i),entryIds[i]))return false;
        return true;
    };
    // Count only on the first page. Both queries use the same source, filters and lease.
    if(total){
        Statement count(db_,("SELECT count(*)"+scope).c_str());
        if(!bindScope(count)||count.step()!=SQLITE_ROW)return {};
        *total=count.integer(0);
    }
    const auto sql="SELECT entry_id,name,group_name,kind,provider_hint,position,classification"+
        scope+" AND position>?4 ORDER BY position LIMIT ?5;";
    Statement s(db_,sql.c_str());
    if(!bindScope(s)||!s.number(4,after)||!s.number(5,std::min<std::int64_t>(100,limit)))return {};
    int rc;
    while ((rc=s.step())==SQLITE_ROW) result.push_back({s.value(0),s.value(1),s.value(2),s.value(3),s.value(4),s.integer(5),s.value(6)});
    if (rc!=SQLITE_DONE) return std::nullopt;
    // Bindings are optional until the first import. Only enrich a visible page.
    if ((filtered||nativeOnly) && !result.empty() && current->activeRevision == current->revision) {
        Statement binding(db_, "SELECT tid FROM iptv_native_binding WHERE backend=?1 AND source=?2 "
            "AND entry=?3 AND revision=?4 AND verified=1 AND tid BETWEEN 10000 AND 65535");
        for (auto& row : result) {
            if (row.kind != "live") continue;
            if (!binding.text(1,e.backendId) || !binding.text(2,e.sourceId) ||
                !binding.text(3,row.entryId) || !binding.number(4,current->revision)) break;
            if (binding.step()==SQLITE_ROW) row.verifiedTid=static_cast<int>(binding.integer(0));
            if (!binding.reset()) break;
        }
    }
    return result;
}
std::optional<std::vector<CatalogGroup>> IptvCatalogRepository::groups(const SourceMetadata& e,
    const std::optional<std::string>& after, std::int64_t limit, const std::string& search, bool filtered) {
    auto lease = db_.acquireTransactionLease();
    const auto current = read(e.backendId,e.sourceId);
    if (!current || current->activeGeneration!=e.activeGeneration || limit<0 ||
        search.size()>256 || search.find('\0')!=search.npos) return std::nullopt;
    std::vector<CatalogGroup> result;
    if (e.activeGeneration.empty()) return result;
    const auto where=predicate(db_,e,filtered);
    if(!where)return {};
    registerFold(db_);
    const std::string sql=std::string(after ?
        "SELECT group_name,count(*) FROM iptv_catalog_entries WHERE backend_id=?1 AND source_id=?2 AND generation=?3 "
        "AND group_name>?4 AND (?6='' OR instr(iptv_fold(name),?6)>0 OR instr(iptv_fold(group_name),?6)>0) "
        :
        "SELECT group_name,count(*) FROM iptv_catalog_entries WHERE backend_id=?1 AND source_id=?2 AND generation=?3 "
        "AND (?6='' OR instr(iptv_fold(name),?6)>0 OR instr(iptv_fold(group_name),?6)>0) "
        ) + *where + " GROUP BY group_name ORDER BY group_name LIMIT ?5;";
    Statement s(db_,sql.c_str());
    if (!key(s,e) || !s.text(3,e.activeGeneration) || (after && !s.text(4,*after)) ||
        !s.number(5,std::min<std::int64_t>(100,limit)) || !s.text(6,foldSearch(search))) return std::nullopt;
    int rc;
    while ((rc=s.step())==SQLITE_ROW) result.push_back({s.value(0),s.integer(1)});
    if (rc!=SQLITE_DONE) return std::nullopt;
    return result;
}
namespace {
constexpr const char* VodInsert = "INSERT INTO iptv_vod_entries(backend_id,source_id,generation,vod_id,type,series_id,season,episode,title,search_title,category,year,rating,language,quality,plot,container,provider_id) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17,?18)";
constexpr const char* VodColumns = "vod_id,title,category,year,rating,language,quality,plot,container,provider_id,series_id,season,episode";
std::int64_t storedProviderId(std::uint64_t id) {
    // SQLite INTEGER is signed. Preserve the full opaque unsigned provider ID.
    return id <= static_cast<std::uint64_t>(INT64_MAX) ? static_cast<std::int64_t>(id) :
        -1-static_cast<std::int64_t>(UINT64_MAX-id);
}
bool sameVod(const VodState& a,const VodState& b) {return a.revision==b.revision&&a.generation==b.generation;}
bool vodKey(Statement& s,const SourceMetadata& source,const std::string& generation) {
    return key(s,source)&&s.text(3,generation);
}
bool validVodId(const SourceMetadata& source,const std::string& id) {
    return id.size()<=128&&id.rfind("vod_"+source.sourceId+"_",0)==0&&
        id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")==id.npos;
}
bool writeVod(Statement& s,const SourceMetadata& source,const std::string& generation,
    const VodItem& item,const std::string& type,const std::string& series={},int season=0,int episode=0) {
    return validVodId(source,item.id)&&vodKey(s,source,generation)&&s.text(4,item.id)&&s.text(5,type)&&
        s.text(6,series)&&s.number(7,season)&&s.number(8,episode)&&s.text(9,item.title)&&
        s.text(10,foldSearch(item.title))&&s.text(11,item.category)&&s.number(12,item.year)&&s.number(13,item.rating)&&
        s.text(14,item.language)&&s.text(15,item.quality)&&s.text(16,item.plot)&&s.text(17,item.container)&&
        s.number(18,storedProviderId(item.providerId))&&s.step()==SQLITE_DONE&&s.reset();
}
VodEpisode readVod(Statement& s) {
    VodEpisode row;
    row.id=s.value(0);row.title=s.value(1);row.category=s.value(2);row.year=static_cast<int>(s.integer(3));
    row.rating=static_cast<int>(s.integer(4));row.language=s.value(5);row.quality=s.value(6);row.plot=s.value(7);
    row.container=s.value(8);row.providerId=static_cast<std::uint64_t>(s.integer(9));row.seriesId=s.value(10);
    row.season=static_cast<int>(s.integer(11));row.episode=static_cast<int>(s.integer(12));return row;
}
}
std::optional<VodState> IptvCatalogRepository::vodState(const SourceMetadata& source) {
    auto lease=db_.acquireTransactionLease();
    const auto current=read(source.backendId,source.sourceId);
    if(!current||current->revision!=source.revision)return {};
    Statement s(db_,"SELECT revision,generation FROM iptv_vod_state WHERE backend_id=?1 AND source_id=?2");
    if(!key(s,source))return {};
    const int rc=s.step();
    if(rc==SQLITE_DONE)return VodState{};
    if(rc!=SQLITE_ROW)return {};
    return VodState{s.integer(0),s.value(1)};
}
bool IptvCatalogRepository::publishVod(const SourceMetadata& source,const VodState& expected,
    const VodCatalog& catalog,bool carryEpisodes,const std::function<bool()>& mayPublish,
    const std::function<bool(const std::string&)>& prepareGeneration) {
    // Stage bounded batches outside the active generation. A failed or interrupted
    // refresh never replaces the last-good state. Only the single source owner publishes.
    const auto allowed=[&]{return !mayPublish||mayPublish();};
    std::string generation;
    {
        auto lease=db_.acquireTransactionLease();
        const auto state=vodState(source);
        if(!state||!sameVod(*state,expected)||!allowed())return false;
        generation=randomId(db_);
    }
    if(generation.empty()||(prepareGeneration&&!prepareGeneration(generation)))return false;
    const auto clean=[&](const std::string& retired){
        if(retired.empty())return;
        for(;;){
            auto lease=db_.acquireTransactionLease();
            Statement s(db_,"DELETE FROM iptv_vod_entries WHERE rowid IN (SELECT rowid FROM iptv_vod_entries "
                "WHERE backend_id=?1 AND source_id=?2 AND generation=?3 LIMIT 1000) AND NOT EXISTS "
                "(SELECT 1 FROM iptv_vod_state WHERE backend_id=?1 AND source_id=?2 AND generation=?3)");
            if(!vodKey(s,source,retired)||s.step()!=SQLITE_DONE||sqlite3_changes(db_.handle())<1000)break;
        }
    };
    const auto stage=[&](const auto& rows,const char* type,auto write){
        for(std::size_t offset=0;offset<rows.size();){
            auto lease=db_.acquireTransactionLease();
            const auto state=vodState(source);
            if(!state||!sameVod(*state,expected)||!allowed())return false;
            Transaction tx(db_);if(!tx.active())return false;
            Statement insert(db_,VodInsert);
            const auto end=std::min(rows.size(),offset+1000);
            for(;offset<end;++offset)if(!write(insert,rows[offset],type))return false;
            if(!tx.commit())return false;
        }
        return true;
    };
    const auto top=[&](Statement& s,const VodItem& item,const char* type){return writeVod(s,source,generation,item,type);};
    const auto episode=[&](Statement& s,const VodEpisode& row,const char* type){
        return row.season>=0&&row.episode>0&&validVodId(source,row.seriesId)&&
            writeVod(s,source,generation,row,type,row.seriesId,row.season,row.episode);};
    bool ok=stage(catalog.movies,"movie",top)&&stage(catalog.series,"series",top)&&stage(catalog.episodes,"episode",episode);
    if(ok){
        auto lease=db_.acquireTransactionLease();
        const auto state=vodState(source);
        Transaction tx(db_);
        ok=state&&sameVod(*state,expected)&&tx.active()&&allowed();
        if(ok){
            Statement orphan(db_,"SELECT 1 FROM iptv_vod_entries e WHERE e.backend_id=?1 AND e.source_id=?2 AND e.generation=?3 AND e.type='episode' AND NOT EXISTS (SELECT 1 FROM iptv_vod_entries s WHERE s.backend_id=e.backend_id AND s.source_id=e.source_id AND s.generation=e.generation AND s.type='series' AND s.vod_id=e.series_id) LIMIT 1");
            ok=vodKey(orphan,source,generation)&&orphan.step()==SQLITE_DONE;
        }
        // Xtream episodes are carried only within the same source revision and
        // only for series whose provider identity still exists. M3U supplies
        // the complete hierarchy in each playlist, so never carries old rows.
        if(ok&&carryEpisodes&&expected.revision==source.revision&&!expected.generation.empty()){
            Statement carry(db_,"INSERT INTO iptv_vod_entries SELECT e.backend_id,e.source_id,?3,e.vod_id,e.type,e.series_id,e.season,e.episode,e.title,e.search_title,e.category,e.year,e.rating,e.language,e.quality,e.plot,e.container,e.provider_id FROM iptv_vod_entries e JOIN iptv_vod_entries n ON n.backend_id=e.backend_id AND n.source_id=e.source_id AND n.generation=?3 AND n.type='series' AND n.vod_id=e.series_id JOIN iptv_vod_entries old ON old.backend_id=e.backend_id AND old.source_id=e.source_id AND old.generation=e.generation AND old.type='series' AND old.vod_id=e.series_id AND old.provider_id=n.provider_id WHERE e.backend_id=?1 AND e.source_id=?2 AND e.generation=?4 AND e.type='episode'");
            ok=vodKey(carry,source,generation)&&carry.text(4,expected.generation)&&carry.step()==SQLITE_DONE;
        }
        if(ok){
            Statement save(db_,"INSERT INTO iptv_vod_state(backend_id,source_id,revision,generation) VALUES(?1,?2,?3,?4) ON CONFLICT(backend_id,source_id) DO UPDATE SET revision=excluded.revision,generation=excluded.generation");
            ok=allowed()&&key(save,source)&&save.number(3,source.revision)&&save.text(4,generation)&&save.step()==SQLITE_DONE&&tx.commit();
        }
    }
    clean(ok?expected.generation:generation);
    return ok;
}
std::optional<VodItem> IptvCatalogRepository::vodSeries(const SourceMetadata& source,const VodState& state,const std::string& series) {
    auto lease=db_.acquireTransactionLease();const auto current=vodState(source);
    if(!current||!sameVod(*current,state)||state.generation.empty())return {};
    Statement s(db_,(std::string("SELECT ")+VodColumns+" FROM iptv_vod_entries WHERE backend_id=?1 AND source_id=?2 AND generation=?3 AND type='series' AND vod_id=?4").c_str());
    if(!vodKey(s,source,state.generation)||!s.text(4,series)||s.step()!=SQLITE_ROW)return {};
    return readVod(s);
}
std::optional<VodItem> IptvCatalogRepository::vodPlayable(const SourceMetadata& source,
    const VodState& state,const std::string& type,const std::string& id) {
    if((type!="movie"&&type!="episode")||!validVodId(source,id)||
        state.generation.empty()||state.revision!=source.revision)return {};
    auto lease=db_.acquireTransactionLease();
    const auto current=vodState(source);
    if(!current||!sameVod(*current,state))return {};
    Statement s(db_,(std::string("SELECT ")+VodColumns+
        " FROM iptv_vod_entries WHERE backend_id=?1 AND source_id=?2 AND generation=?3 AND vod_id=?4 AND type=?5").c_str());
    if(!vodKey(s,source,state.generation)||!s.text(4,id)||!s.text(5,type)||s.step()!=SQLITE_ROW)return {};
    return readVod(s);
}
bool IptvCatalogRepository::saveVodEpisodes(const SourceMetadata& source,const VodState& state,const std::string& series,
    const std::vector<VodEpisode>& episodes,const std::function<bool()>& mayPublish) {
    auto lease=db_.acquireTransactionLease();
    const auto parent=vodSeries(source,state,series);
    if(!parent||!parent->providerId||state.revision!=source.revision||episodes.size()>10000||(mayPublish&&!mayPublish()))return false;
    Transaction tx(db_);if(!tx.active())return false;
    Statement clear(db_,"DELETE FROM iptv_vod_entries WHERE backend_id=?1 AND source_id=?2 AND generation=?3 AND type='episode' AND series_id=?4");
    if(!vodKey(clear,source,state.generation)||!clear.text(4,series)||clear.step()!=SQLITE_DONE)return false;
    Statement insert(db_,VodInsert);
    for(const auto& row:episodes)if(row.seriesId!=series||row.season<0||row.episode<=0||
        !writeVod(insert,source,state.generation,row,"episode",series,row.season,row.episode))return false;
    return (!mayPublish||mayPublish())&&tx.commit();
}
namespace {
template<class T> std::optional<VodPage<T>> readVodPage(Database& db,const SourceMetadata& source,const VodState& state,
    const std::string& type,const VodQuery& q,const std::string& series,int season) {
    if(q.offset>static_cast<std::size_t>(INT64_MAX))return VodPage<T>{};
    const auto scope=std::string(" FROM iptv_vod_entries WHERE backend_id=?1 AND source_id=?2 AND generation=?3 AND type=?4 AND (?5='' OR category=?5) AND (?6='' OR instr(search_title,?6)>0)")+
        (type=="episode"?" AND series_id=?7 AND season=?8":"");
    const auto search=foldSearch(q.search);
    const auto bind=[&](Statement& s){return vodKey(s,source,state.generation)&&s.text(4,type)&&s.text(5,q.category)&&s.text(6,search)&&
        (type!="episode"||(s.text(7,series)&&s.number(8,season)));};
    Statement count(db,("SELECT count(*)"+scope).c_str());
    if(!bind(count)||count.step()!=SQLITE_ROW)return {};
    VodPage<T> result;result.total=static_cast<std::size_t>(count.integer(0));
    const auto limit=std::min<std::size_t>(q.limit,100);
    if(!limit||q.offset>=result.total)return result;
    Statement s(db,(std::string("SELECT ")+VodColumns+scope+(type=="episode"?" ORDER BY episode,vod_id":" ORDER BY search_title,year,vod_id")+" LIMIT ?9 OFFSET ?10").c_str());
    if(!bind(s)||!s.number(9,static_cast<std::int64_t>(limit))||!s.number(10,static_cast<std::int64_t>(q.offset)))return {};
    int rc;while((rc=s.step())==SQLITE_ROW)result.items.push_back(readVod(s));
    if(rc!=SQLITE_DONE)return {};
    if(q.offset+result.items.size()<result.total)result.nextOffset=q.offset+result.items.size();
    return result;
}
}
std::optional<VodPage<VodItem>> IptvCatalogRepository::vodPage(const SourceMetadata& source,const VodState& state,const std::string& type,const VodQuery& q) {
    auto lease=db_.acquireTransactionLease();const auto current=vodState(source);
    if(!current||!sameVod(*current,state)||state.generation.empty()||(type!="movie"&&type!="series"))return {};
    return readVodPage<VodItem>(db_,source,state,type,q,{},0);
}
std::optional<VodPage<VodEpisode>> IptvCatalogRepository::vodEpisodes(const SourceMetadata& source,const VodState& state,const std::string& series,int season,const VodQuery& q) {
    auto lease=db_.acquireTransactionLease();
    if(!vodSeries(source,state,series))return {};
    return readVodPage<VodEpisode>(db_,source,state,"episode",q,series,season);
}
std::optional<std::vector<int>> IptvCatalogRepository::vodSeasons(const SourceMetadata& source,const VodState& state,const std::string& series) {
    auto lease=db_.acquireTransactionLease();if(!vodSeries(source,state,series))return {};
    Statement s(db_,"SELECT DISTINCT season FROM iptv_vod_entries WHERE backend_id=?1 AND source_id=?2 AND generation=?3 AND type='episode' AND series_id=?4 ORDER BY season");
    if(!vodKey(s,source,state.generation)||!s.text(4,series))return {};
    std::vector<int> result;int rc;while((rc=s.step())==SQLITE_ROW)result.push_back(static_cast<int>(s.integer(0)));
    if(rc!=SQLITE_DONE)return {};
    return result;
}
} // namespace vdrsuite::iptv
