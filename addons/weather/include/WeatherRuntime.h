// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SuiteBridgeLocalControlTransport.h"
#include "OsdJsonCursor.h"
#include <optional>
#include <chrono>
#include <mutex>
#include <utility>
#include <vector>

namespace vdrsuite::weatheraddon {
namespace native=agent::weather;
struct Point {
    std::int64_t timeStamp=0, windBearing=0, sunrise=0, sunset=0;
    std::optional<double> temperature, apparentTemperature, minTemperature, maxTemperature;
    std::optional<double> precipitationAmount, precipitationProbability, humidity, windSpeed;
    std::optional<double> visibility, cloudCover, pressure;
    std::string summary, icon, precipitationType;
};
struct Config {
    std::string city;
    std::optional<double> latitude, longitude;
    std::int64_t updateInterval=30;
    bool apiKeyConfigured=false, refreshPending=false;
};
struct Snapshot {
    std::optional<Config> config;
    std::optional<Point> current;
    bool currentIsForecast=false;
    std::vector<Point> hourly, daily;
};
namespace detail {
using Cursor=agent::osd_json::Cursor;
inline bool key(Cursor &c,const char *name) {return c.consume(',') && c.key(name);}
inline bool optionalNumber(Cursor &c,std::optional<double> &out) {
    if(c.consumeNullIf()) {out.reset();return true;}
    double n=0;if(!c.number(n))return false;
    out=n;return true;
}
inline bool config(Cursor &c,Config &v) {
    return c.consume('{') && c.key("city") && c.string(v.city,1536) &&
        key(c,"latitude") && optionalNumber(c,v.latitude) &&
        key(c,"longitude") && optionalNumber(c,v.longitude) &&
        key(c,"updateInterval") && c.signedInteger(v.updateInterval) &&
        key(c,"apiKeyConfigured") && c.boolean(v.apiKeyConfigured) &&
        key(c,"refreshPending") && c.boolean(v.refreshPending) && c.consume('}');
}
inline bool point(Cursor &c,Point &p) {
    const auto num=[&](const char *name,std::optional<double> &v) {
        return key(c,name)&&optionalNumber(c,v);
    };
    const auto text=[&](const char *name,std::string &v) {
        return key(c,name)&&c.string(v,1536);
    };
    return c.consume('{')&&c.key("timeStamp")&&c.signedInteger(p.timeStamp)&&
        num("temperature",p.temperature)&&num("apparentTemperature",p.apparentTemperature)&&
        num("minTemperature",p.minTemperature)&&num("maxTemperature",p.maxTemperature)&&
        text("summary",p.summary)&&text("icon",p.icon)&&
        num("precipitationAmount",p.precipitationAmount)&&
        num("precipitationProbability",p.precipitationProbability)&&
        text("precipitationType",p.precipitationType)&&num("humidity",p.humidity)&&
        num("windSpeed",p.windSpeed)&&key(c,"windBearing")&&c.signedInteger(p.windBearing)&&
        num("visibility",p.visibility)&&num("cloudCover",p.cloudCover)&&num("pressure",p.pressure)&&
        key(c,"sunrise")&&c.signedInteger(p.sunrise)&&key(c,"sunset")&&c.signedInteger(p.sunset)&&c.consume('}');
}
inline bool points(Cursor &c,std::vector<Point> &out,std::size_t limit) {
    if(!c.consume('['))return false;
    if(c.consumeIf(']'))return true;
    do {
        if(out.size()>=limit)return false;
        Point p;
        if(!point(c,p))return false;
        out.push_back(std::move(p));
        if(c.consumeIf(']'))return true;
    } while(c.consume(','));
    return false;
}
}
inline bool decodeSnapshot(const std::string &body,Snapshot &out) {
    if(body.size()>agent::control::MaximumResponsePayloadBytes)return false;
    detail::Cursor c(body);Snapshot s;std::uint64_t schema=0;
    if(!c.consume('{')||!c.key("schema")||!c.unsignedInteger(schema)||schema!=1||
       !detail::key(c,"config"))return false;
    if(!c.consumeNullIf()) {
        Config config;if(!detail::config(c,config))return false;
        s.config=std::move(config);
    }
    if(!detail::key(c,"currentIsForecast")||!c.boolean(s.currentIsForecast)||
       !detail::key(c,"current"))return false;
    if(!c.consumeNullIf()) {
        Point p;if(!detail::point(c,p))return false;
        s.current=std::move(p);
    } else if(s.currentIsForecast)return false;
    if(!detail::key(c,"hourly")||!detail::points(c,s.hourly,16)||
       !detail::key(c,"daily")||!detail::points(c,s.daily,7)||
       !c.consume('}')||!c.finished())return false;
    out=std::move(s);return true;
}
enum class ConfigResult { NotApplied=0, Applied=1, InvalidInput=2, SaveFailed=3, WrongThread=4 };
struct ConfigReply { ConfigResult result=ConfigResult::NotApplied; Config config; };
inline bool decodeConfigReply(const std::string &body,ConfigReply &out) {
    if(body.size()>8192)return false;
    detail::Cursor c(body);std::uint64_t schema=0,status=0;ConfigReply reply;
    if(!c.consume('{')||!c.key("schema")||!c.unsignedInteger(schema)||schema!=1||
       !detail::key(c,"result")||!c.unsignedInteger(status)||status<1||status>4||
       !detail::key(c,"config")||!detail::config(c,reply.config)||
       !c.consume('}')||!c.finished())return false;
    reply.result=static_cast<ConfigResult>(status);out=std::move(reply);return true;
}
enum class ReadStatus { Ready,Unavailable,Failed };
struct SnapshotRead { ReadStatus status=ReadStatus::Failed;std::optional<Snapshot> snapshot; };
struct UpdateRead {
    ReadStatus status=ReadStatus::Failed;
    bool outcomeUnknown=false;
    std::optional<ConfigReply> reply;
};
// Reuse the local backend's existing transport; no secondary socket server,
// persistent cache, new worker or activation authority. Call only after Core
// has admitted the exact actor/backend and optional feature.
class WeatherRuntime final {
public:
    WeatherRuntime(std::string backendId,agent::SuiteBridgeLocalControlTransport &transport)
        :backendId_(std::move(backendId)),transport_(transport){}
    const std::string &backendId()const{return backendId_;}
    // The local provider owns the real cache. A five-second in-memory burst
    // reuse coalesces header, rail and settings reads on the backend worker.
    // No mutex is held across the local socket call or a native mutation.
    SnapshotRead snapshot() {
        std::uint64_t revision=0;
        {
            std::lock_guard<std::mutex> guard(cacheMutex_);
            if(updating_)return {};
            if(cache_&&std::chrono::steady_clock::now()-cachedAt_<std::chrono::seconds(5))
                return *cache_;
            revision=revision_;
        }
        const auto reply=transport_.readWeatherSnapshot();
        if(!reply.transportSucceeded())
            return {unavailable(reply)?ReadStatus::Unavailable:ReadStatus::Failed,std::nullopt};
        Snapshot decoded;
        if(reply.replyCode!=900||!decodeSnapshot(reply.payload,decoded))return {};
        SnapshotRead read{ReadStatus::Ready,std::move(decoded)};
        std::lock_guard<std::mutex> guard(cacheMutex_);
        if(updating_||revision!=revision_)return {};
        cache_=read;cachedAt_=std::chrono::steady_clock::now();
        return read;
    }
    void invalidateCache() {
        std::lock_guard<std::mutex> guard(cacheMutex_);
        ++revision_;cache_.reset();
    }
    UpdateRead update(const native::ConfigUpdate &request) {
        if(!native::validUpdate(request))return {};
        {
            std::lock_guard<std::mutex> guard(cacheMutex_);
            if(updating_)return {};
            updating_=true;++revision_;cache_.reset();
        }
        agent::SuiteBridgeCommandReply reply;
        try {reply=transport_.updateWeatherConfig(request);}
        catch (...) {
            endMutation();
            return {ReadStatus::Failed,true,std::nullopt};
        }
        endMutation();
        if(!reply.transportSucceeded()) {
            // A disconnected or expired mutation may already have reached
            // native Setup.Save. Report uncertainty; never retry implicitly.
            const bool missing=unavailable(reply);
            return {missing?ReadStatus::Unavailable:ReadStatus::Failed,
                !missing,std::nullopt};
        }
        ConfigReply decoded;
        if((reply.replyCode!=900&&reply.replyCode!=451)||
           !decodeConfigReply(reply.payload,decoded)||
           ((reply.replyCode==900)!=(decoded.result==ConfigResult::Applied)))
            return {ReadStatus::Failed,true,std::nullopt};
        return {ReadStatus::Ready,false,std::move(decoded)};
    }
private:
    void endMutation() {
        std::lock_guard<std::mutex> guard(cacheMutex_);
        updating_=false;++revision_;cache_.reset();
    }
    std::mutex cacheMutex_;
    std::optional<SnapshotRead> cache_;
    std::chrono::steady_clock::time_point cachedAt_{};
    std::uint64_t revision_=0;
    bool updating_=false;
    static bool unavailable(const agent::SuiteBridgeCommandReply &reply) {
        return reply.transportStatus==agent::SuiteBridgeTransportStatus::Unavailable||
            reply.diagnostic=="provider_unavailable";
    }
    std::string backendId_;
    agent::SuiteBridgeLocalControlTransport &transport_;
};
}
