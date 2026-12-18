// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "M3uCatalog.h"
#include <set>
#include <sstream>

namespace vdrsuite::iptv {
// Derived browse codes only. Do not copy raw tags, URLs or guide IDs into SQL.
inline std::string classifyIptv(const M3uEntry& entry) {
    auto upper=[](std::string s) {
        for(auto& c:s)if(c>='a'&&c<='z')c-=32;
        return s;
    };
    auto attr=[&](const char* k) {
        const auto i=entry.attributes.find(k);
        return i==entry.attributes.end()?std::string{}:upper(i->second.substr(0,256));
    };
    static const std::map<std::string,std::string> languages={
        {"DEU","de"},{"GER","de"},{"GERMAN","de"},{"DEUTSCH","de"},
        {"ENG","en"},{"ENGLISH","en"},{"ENGLISCH","en"},{"FRANÇAIS","fr"},{"FRANçAIS","fr"},{"FRANZÖSISCH","fr"},{"FRANZöSISCH","fr"},{"FRENCH","fr"},{"FRA","fr"},{"FRE","fr"},
        {"ITA","it"},{"ITALIAN","it"},{"ITALIANO","it"},{"SPA","es"},{"SPANISH","es"},{"ESPAÑOL","es"},{"ESPAñOL","es"},
        {"TUR","tr"},{"TURKISH","tr"},{"TÜRKÇE","tr"},{"TüRKçE","tr"},{"TüRKISCH","tr"},{"POL","pl"},{"POLISH","pl"},{"POLSKI","pl"},
        {"RUS","ru"},{"RUSSIAN","ru"},{"ARABIC","ar"},{"ARA","ar"},{"NLD","nl"},{"DUT","nl"},{"DUTCH","nl"},
        {"POR","pt"},{"PORTUGUESE","pt"},{"GREEK","el"},{"ELL","el"},{"UKR","uk"},{"RON","ro"},{"SWE","sv"},
        {"CES","cs"},{"HUN","hu"},{"DAN","da"},{"FIN","fi"},{"NOR","no"},{"HIN","hi"},{"ZHO","zh"},{"JPN","ja"}};
    static const std::map<std::string,std::string> countries={
        {"GERMANY","DE"},{"DEUTSCHLAND","DE"},{"DEU","DE"},{"GER","DE"},{"AUSTRIA","AT"},{"ÖSTERREICH","AT"},{"öSTERREICH","AT"},
        {"AUT","AT"},{"SCHWEIZ","CH"},{"SWITZERLAND","CH"},{"CHE","CH"},{"UK","GB"},{"USA","US"},
        {"FRANCE","FR"},{"ITALY","IT"},{"SPAIN","ES"},{"TURKEY","TR"},{"POLAND","PL"},{"NETHERLANDS","NL"}};
    static const std::map<std::string,std::string> defaults={
        {"DE","de"},{"AT","de"},{"GB","en"},{"US","en"},{"AU","en"},{"FR","fr"},{"IT","it"},{"ES","es"},
        {"TR","tr"},{"PL","pl"},{"NL","nl"},{"PT","pt"},{"BR","pt"},{"RU","ru"},{"GR","el"},{"RO","ro"},
        {"SE","sv"},{"NO","no"},{"DK","da"},{"CZ","cs"},{"HU","hu"},{"JP","ja"},{"FI","fi"}};
    auto pair=[](const std::string& s){return s.size()==2&&s.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ")==s.npos;};
    auto country=attr("tvg-country");
    if(countries.count(country))country=countries.at(country);
    if(!pair(country))country="";
    std::set<std::string> langs;
    auto add=[&](std::string s) {
        if(languages.count(s))langs.insert(languages.at(s));
        else if(pair(s))langs.insert(std::string{char(s[0]+32),char(s[1]+32)});
    };
    auto explicitLang=attr("tvg-language");
    for(auto& c:explicitLang)if(std::string_view(",;/|+").find(c)!=std::string_view::npos)c=' ';
    std::istringstream input(explicitLang);
    for(std::string s;input>>s;)add(s.substr(0,s.find_first_of("-_")));
    const auto group=upper(entry.group.substr(0,256));
    for(auto s:{group,upper(entry.name.substr(0,64))}) {
        const auto start=s.find_first_not_of(" [|(");
        if(start==s.npos)continue;
        const auto end=s.find_first_of(" ]|):-_/",start);
        auto code=s.substr(start,end-start);
        if(countries.count(code))code=countries.at(code);
        if(code=="DACH"){if(langs.empty())langs.insert("de");break;}
        if(defaults.count(code)||code=="CH"||code=="BE"||code=="CA") {
            if(country.empty())country=code;
            break;
        }
        if(languages.count(code)||code=="EN"||code=="AR") {
            if(langs.empty())add(code);
            break;
        }
    }
    if(langs.empty()&&defaults.count(country))langs.insert(defaults.at(country));
    if(country.empty())country="ZZ";
    if(langs.empty())langs.insert("xx");
    std::string category="ot";
    static const std::map<std::string,std::string> types={
        {"NEWS","ne"},{"NACHRICHTEN","ne"},{"SPORT","sp"},{"SPORTS","sp"},{"FILM","fi"},{"FILME","fi"},
        {"MOVIES","fi"},{"CINEMA","fi"},{"SERIEN","se"},{"SERIES","se"},{"DOKU","do"},{"DOKUS","do"},
        {"DOCUMENTARIES","do"},{"SHOPPING","sh"},{"ADULT","ad"},{"XXX","ad"},{"18+","ad"},{"KIDS","ki"},
        {"KINDER","ki"},{"MUSIC","mu"},{"MUSIK","mu"}};
    auto words=group;
    for(auto& c:words)if(std::string_view("|:/-[]()._").find(c)!=std::string_view::npos)c=' ';
    std::istringstream tokens(words);
    for(std::string s;tokens>>s;)if(types.count(s)){category=types.at(s);break;}
    std::string result=country+category+":";
    for(const auto& l:langs)result+=l+":";
    return result;
}
}
