// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "WeatherRuntime.h"
#include "DashboardController.h"
#include <functional>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string_view>

namespace vdrsuite::weatheraddon {
enum class Endpoint { Forecast, Settings };
struct Request { Endpoint endpoint=Endpoint::Forecast; std::string backendId; };

inline bool parseRequest(const std::string &uri,Request &out) {
    constexpr std::string_view forecast="/api/v1/addons/weather/forecast?backendId=";
    constexpr std::string_view settings="/api/v1/addons/weather/settings?backendId=";
    Request q;
    if(uri.compare(0,forecast.size(),forecast)==0)q.backendId=uri.substr(forecast.size());
    else if(uri.compare(0,settings.size(),settings)==0) {
        q.endpoint=Endpoint::Settings;q.backendId=uri.substr(settings.size());
    } else return false;
    if(q.backendId.empty()||q.backendId.size()>128||q.backendId=="."||q.backendId=="..")return false;
    for(unsigned char c:q.backendId)
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'))return false;
    out=std::move(q);return true;
}

// Explicit fields only, with the established bounded JSON cursor. The browser
// sends null for unchanged fields; a blank API key also preserves it.
inline bool parseUpdate(const std::string &body,native::ConfigUpdate &out) {
    if(body.size()>2048)return false;
    detail::Cursor c(body);native::ConfigUpdate u;
    if(!c.consume('{')||!c.key("location"))return false;
    if(!c.consumeNullIf()) {
        double lat=0,lon=0;
        if(!c.consume('{')||!c.key("city")||!c.string(u.city,99)||
           !detail::key(c,"latitude")||!c.number(lat)||lat < -90||lat > 90||
           !detail::key(c,"longitude")||!c.number(lon)||lon < -180||lon > 180||
           !c.consume('}'))return false;
        u.setLocation=true;u.latitude=static_cast<float>(lat);u.longitude=static_cast<float>(lon);
    }
    if(!detail::key(c,"updateInterval"))return false;
    if(!c.consumeNullIf()) {
        std::int64_t n=0;if(!c.signedInteger(n)||n<10||n>1440)return false;
        u.setInterval=true;u.updateInterval=static_cast<int>(n);
    }
    if(!detail::key(c,"apiKey"))return false;
    if(!c.consumeNullIf()) {
        if(!c.string(u.apiKey,99))return false;
        u.replaceApiKey=!u.apiKey.empty();
    }
    if(!c.consume('}')||!c.finished()||!native::validUpdate(u))return false;
    out=std::move(u);return true;
}
namespace api_detail {
inline ApiResponse json(int code,std::string body) {
    return {code,"application/json",std::move(body),
            {{"Cache-Control","no-store"},{"X-Content-Type-Options","nosniff"}}};
}
inline ApiResponse error(int code,const char *reason) {
    return json(code,std::string("{\"error\":{\"code\":\"")+reason+"\"}}");
}
inline const char *boolean(bool v){return v?"true":"false";}
inline void text(std::ostringstream &o,const std::string &s) {
    constexpr char hex[]="0123456789abcdef";
    o<<'"';
    for(unsigned char c:s) {
        if(c=='"'||c=='\\')o<<'\\'<<static_cast<char>(c);
        else if(c<32)o<<"\\u00"<<hex[c>>4]<<hex[c&15];
        else o<<static_cast<char>(c);
    }
    o<<'"';
}
inline void number(std::ostringstream &o,const std::optional<double> &n) {
    if(n&&std::isfinite(*n))o<<*n;else o<<"null";
}
inline std::ostringstream stream() {
    std::ostringstream o;o.imbue(std::locale::classic());o<<std::setprecision(9);return o;
}
inline void config(std::ostringstream &o,const Config &c) {
    o<<"{\"city\":";text(o,c.city);o<<",\"latitude\":";number(o,c.latitude);
    o<<",\"longitude\":";number(o,c.longitude);
    o<<",\"updateInterval\":"<<c.updateInterval<<",\"apiKeyConfigured\":"<<boolean(c.apiKeyConfigured)
      <<",\"refreshPending\":"<<boolean(c.refreshPending)<<'}';
}
inline void point(std::ostringstream &o,const Point &p) {
    o<<"{\"timeStamp\":"<<p.timeStamp;
    auto n=[&](const char *name,const std::optional<double>&v){o<<",\""<<name<<"\":";number(o,v);};
    auto t=[&](const char *name,const std::string &v){o<<",\""<<name<<"\":";text(o,v);};
    n("temperature",p.temperature);n("apparentTemperature",p.apparentTemperature);
    n("minTemperature",p.minTemperature);n("maxTemperature",p.maxTemperature);
    t("summary",p.summary);t("icon",p.icon);
    n("precipitationAmount",p.precipitationAmount);n("precipitationProbability",p.precipitationProbability);
    t("precipitationType",p.precipitationType);n("humidity",p.humidity);n("windSpeed",p.windSpeed);
    o<<",\"windBearing\":"<<p.windBearing;
    n("visibility",p.visibility);n("cloudCover",p.cloudCover);n("pressure",p.pressure);
    o<<",\"sunrise\":"<<p.sunrise<<",\"sunset\":"<<p.sunset<<'}';
}
inline void points(std::ostringstream &o,const std::vector<Point> &v) {
    o<<'[';bool first=true;
    for(const auto &p:v){if(!first)o<<',';first=false;point(o,p);}o<<']';
}
}
inline ApiResponse readApi(const Request &q,bool enabled,const std::function<SnapshotRead()> &get) {
    using namespace api_detail;
    auto o=stream();o<<"{\"backendId\":";text(o,q.backendId);o<<",\"enabled\":"<<boolean(enabled);
    if(!enabled)return json(200,o.str()+",\"providerAvailable\":false}");
    if(!get)return error(503,"weather_provider_unavailable");
    const auto read=get();
    if(read.status!=ReadStatus::Ready||!read.snapshot)return error(503,
        read.status==ReadStatus::Unavailable?"weather_provider_unavailable":"weather_provider_failed");
    const auto &s=*read.snapshot;
    o<<",\"providerAvailable\":true";
    if(q.endpoint==Endpoint::Settings) {
        o<<",\"configurationAvailable\":"<<boolean(s.config.has_value())<<",\"config\":";
        if(s.config)config(o,*s.config);else o<<"null";
    } else {
        // Display clients never receive the administrative configuration.
        o<<",\"city\":";if(s.config)text(o,s.config->city);else o<<"null";
        o<<",\"refreshPending\":";if(s.config)o<<boolean(s.config->refreshPending);else o<<"null";
        o<<",\"currentIsForecast\":"<<boolean(s.currentIsForecast)<<",\"current\":";
        if(s.current)point(o,*s.current);else o<<"null";
        o<<",\"hourly\":";points(o,s.hourly);o<<",\"daily\":";points(o,s.daily);
    }
    o<<'}';return json(200,o.str());
}
inline ApiResponse updateApi(const Request &q,bool enabled,const native::ConfigUpdate &update,
                             const std::function<UpdateRead(const native::ConfigUpdate&)> &apply) {
    using namespace api_detail;
    if(q.endpoint!=Endpoint::Settings||!native::validUpdate(update))return error(422,"invalid_weather_settings");
    if(!enabled)return error(404,"weather_disabled");
    if(!apply)return error(503,"weather_provider_unavailable");
    const auto result=apply(update);
    if(result.outcomeUnknown)return error(503,"weather_update_outcome_unknown");
    if(result.status!=ReadStatus::Ready||!result.reply)return error(503,"weather_provider_unavailable");
    switch(result.reply->result) {
        case ConfigResult::InvalidInput:return error(422,"invalid_weather_settings");
        case ConfigResult::SaveFailed:return error(503,"weather_save_failed");
        case ConfigResult::WrongThread:return error(503,"weather_provider_failed");
        case ConfigResult::Applied:break;
        default:return error(503,"weather_provider_failed");
    }
    auto o=stream();o<<"{\"backendId\":";text(o,q.backendId);o<<",\"applied\":true,\"config\":";
    config(o,result.reply->config);o<<'}';return json(200,o.str());
}
}
