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
        {"ITA","it"},{"ITALIAN","it"},{"ITALIANO","it"},{"SPA","es"},{"SPANISH","es"},{"ESPANOL","es"},{"FRANCAIS","fr"},{"ESPAÑOL","es"},{"ESPAñOL","es"},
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
    // A feed's origin and its spoken language are separate hints. A .de
    // suffix alone is insufficient (e.g. DW's international programmes).
    const bool declaredCountry=!country.empty();
    auto id=attr("tvg-id");
    if(id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-@")!=id.npos)id.clear();
    id=id.substr(0,id.find('@'));
    const auto dot=id.rfind('.');
    const auto region=dot==id.npos?std::string{}:id.substr(dot+1);
    const bool regionKnown=defaults.count(region)||region=="CH"||region=="BE"||region=="CA";
    auto name=upper(entry.name.substr(0,256));
    const auto suffix=name.find(" (GERMANY)");
    if(country.empty()&&regionKnown)country=region;
    if(country.empty()&&suffix!=name.npos)country="DE";
    auto compact=[](std::string value) {
        std::string key;
        for(char c:value)if(c!=' '&&c!='-'&&c!='.'&&c!='_')key+=c;
        if(key.size()>2&&key.compare(key.size()-2,2,"HD")==0)key.resize(key.size()-2);
        return key;
    };
    static const std::set<std::string> german={
        "3SAT","DASERSTE","ARDALPHA","TAGESSCHAU24","ZDF","ZDFNEO","ZDFINFO","KIKA","PHOENIX",
        "BRFERNSEHEN","HRFERNSEHEN","NDRFERNSEHEN","MDRFERNSEHEN","WDRFERNSEHEN","SRFERNSEHEN",
        "RADIOBREMENTV","SWRFERNSEHEN","RBBFERNSEHEN","ARTEGERMANY","DMAXGERMANY","SPORT1",
        "ALEXBERLIN","ALLGAUTV","ALTENBURGTV","ANIXE+","ANIXEHDSERIE","AUGSBURGTV","BADENTV",
        "BIBELTV","BIBELTVIMPULS","BIBELTVMUSIK","BLKREGIONALTV","DOKUSAT","DIENEUEZEITTV",
        "MÜNCHENTV","MüNCHENTV","HAMBURG1","TVBERLIN","WELT","NTV","RTLZWEI","PROSIEBEN",
        "FRANKENFERNSEHEN","MDF1","NACHRICHTEN360","MCLEODSTOCHTER","ALLEHASSENCHRIS",
        "ERZTVSTOLLBERG","ECHTJETZTV","HANDYSTAR","GERMANYSHORE","NARUTOGERMANY",
        "KABELEINS","SAT1","TELE5","SUPERRTL","ORF1","ORF2","ORFIII","SRF1","SRFZWEI"};
    auto known=[&](const std::string& key) {
        if(key=="DWRUSSIAN")langs.insert("ru");
        else if(key=="DWENGLISH")langs.insert("en");
        else if(key=="DWARABIC")langs.insert("ar");
        else if(key=="DWDEUTSCH"||german.count(key))langs.insert("de");
    };
    // A full language name at the end of a title identifies a feed even
    // when several languages share the same network and country suffix.
    if(langs.empty()){
        auto title=name.substr(0,name.find_first_of("(["));
        const auto end=title.find_last_not_of(" ");
        if(end!=title.npos){
            title.resize(end+1);
            const auto space=title.rfind(' ');
            if(space!=title.npos){
                const auto word=title.substr(space+1);
                if(word.size()>3&&languages.count(word))add(word);
            }
        }
    }
    if(langs.empty()&&country==region&&(region=="DE"||region=="AT"||region=="CH"))
        known(compact(id.substr(0,dot)));
    if(langs.empty()){
        const auto key=compact(name.substr(0,name.find_first_of("([")));
        if(key=="DWENGLISH"||key=="DWRUSSIAN"||key=="DWARABIC"||key=="DWDEUTSCH")known(key);
        else if(country.empty()||country=="DE"||country=="AT"||country=="CH"){
            static const std::set<std::string> regional={
                "WDRFERNSEHEN","NDRFERNSEHEN","MDRFERNSEHEN","RBBFERNSEHEN","BRFERNSEHEN","SWRFERNSEHEN"};
            const auto network=name.find("FERNSEHEN ");
            if(network!=name.npos&&regional.count(compact(name.substr(0,network+9))))langs.insert("de");
            else if(key=="ARTE"||key=="DMAX"){if(country=="DE")langs.insert("de");}
            else if(country=="DE"&&(key=="AXNBLACK"||key=="AXNWHITE"||key=="COMEDYCENTRAL"||
                    key=="BECKER"||key=="AUCTIONHUNTERS"||key=="AWKWARD"))langs.insert("de");
            else if(country=="DE"||(key!="PHOENIX"&&key!="NTV"&&key!="SPORT1"&&key!="TELE5"))known(key);
        }
    }
    // An explicit language marker in the group outranks a name estimate.
    const auto stationHint=langs;
    if(explicitLang.empty())langs.clear();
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
    if(langs.empty())langs=stationHint;
    if(langs.empty()&&defaults.count(country)&&(declaredCountry||(!regionKnown&&suffix==name.npos)))langs.insert(defaults.at(country));
    if(country.empty())country="ZZ";
    if(langs.empty())langs.insert("xx");
    std::string category="ot";
    static const std::map<std::string,std::string> types={
        {"NEWS","ne"},{"NACHRICHTEN","ne"},{"SPORT","sp"},{"SPORTS","sp"},{"FILM","fi"},{"FILME","fi"},
        {"MOVIES","fi"},{"CINEMA","fi"},{"SERIEN","se"},{"SERIES","se"},{"DOKU","do"},{"DOKUS","do"},
        {"DOCUMENTARY","do"},{"DOCUMENTARIES","do"},{"SHOPPING","sh"},{"ADULT","ad"},{"XXX","ad"},{"18+","ad"},{"KIDS","ki"},
        {"KINDER","ki"},{"MUSIC","mu"},{"MUSIK","mu"}};
    auto words=group;
    for(auto& c:words)if(std::string_view("|:;/-[]()._").find(c)!=std::string_view::npos)c=' ';
    std::istringstream tokens(words);
    for(std::string s;tokens>>s;)if(types.count(s)){category=types.at(s);break;}
    std::string result=country+category+":";
    for(const auto& l:langs)result+=l+":";
    return result;
}
}
