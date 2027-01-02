// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic identities and replies only: no portal, subscription or network.
#include "StalkerAuth.h"
#include <algorithm>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>

using namespace vdrsuite::iptv;
using Status = StalkerAuthStatus;

namespace {
std::string fixture(const std::string& directory, const char* name) {
    std::ifstream in(directory+"/"+name);
    assert(in);
    return {std::istreambuf_iterator<char>(in),{}};
}
bool header(const StalkerRequest& r, const std::string& line) {
    return std::find(r.headers.begin(),r.headers.end(),line) != r.headers.end();
}
bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const std::string directory = argv[1];
    const std::string endpoint = "http://portal.invalid/stalker_portal/server/load.php";
    StalkerDevice device;
    device.mac = "00-1a-79-00-00-01";
    StalkerClientProfile client;
    client.userAgent = "Synthetic-Client/1";
    client.model = "SyntheticModel";

    // SHA-1 of "00:1A:79:00:00:01", computed independently with sha1sum.
    const std::string hash = "D0840DF5DE82186EDD17121FE132AE02056D561F";
    const auto hello = buildStalkerHandshake(endpoint,device,client);
    assert(hello && hello->url == endpoint+"?type=stb&action=handshake&token=&prehash="+hash+"&JsHttpRequest=1-xml");
    assert((hello->headers == std::vector<std::string>{"Cookie: mac=00:1A:79:00:00:01",
        "User-Agent: Synthetic-Client/1","X-User-Agent: Synthetic-Client/1","Accept: */*"}));

    const auto handshake = parseStalkerHandshake(fixture(directory,"handshake.json"));
    assert(handshake.status == Status::Ok && handshake.token == "SYNTHETICTOKEN0123456789");
    assert(handshake.random == "synthetic-random" && !handshake.notValid);

    // Without supplied values no identity or firmware field appears.
    const auto bare = buildStalkerGetProfile(endpoint,device,client,handshake,false);
    assert(bare && header(*bare,"Authorization: Bearer SYNTHETICTOKEN0123456789"));
    for (const char* absent : {"&sn=","&device_id","&signature","&ver=","&stb_type=","&hw_version="})
        assert(!has(bare->url,absent));
    assert(has(bare->url,"&auth_second_step=0&") && has(bare->url,"&not_valid_token=0&"));
    assert(has(bare->url,"metrics=%7B%22mac%22%3A%2200%3A1A%3A79%3A00%3A00%3A01%22%2C%22model%22%3A%22SyntheticModel%22%2C%22type%22%3A%22STB%22%2C%22random%22%3A%22synthetic-random%22%7D&"));

    device.serialNumber = "SYN-SERIAL";
    device.deviceId1 = "id one";
    device.deviceId2 = "id&two";
    device.signature1 = "sig=1";
    device.signature2 = "sig+2";
    client.language = "en";
    client.timezone = "Europe/Berlin";
    client.stbType = "SyntheticBox";
    const auto full = buildStalkerGetProfile(endpoint,device,client,handshake,true);
    assert(full && has(full->url,"&sn=SYN-SERIAL&device_id=id%20one&device_id2=id%26two&signature=sig%3D1&signature2=sig%2B2&"));
    assert(has(full->url,"&stb_type=SyntheticBox&") && has(full->url,"&auth_second_step=1&"));
    assert(has(full->url,"%22sn%22%3A%22SYN-SERIAL%22%7D"));
    assert(header(*full,"SN: SYN-SERIAL"));
    assert(header(*full,"Cookie: mac=00:1A:79:00:00:01; stb_lang=en; timezone=Europe/Berlin"));

    const auto auth = buildStalkerDoAuth(endpoint,device,client,handshake,{"user name","p&ss=w rd#"});
    assert(auth && has(auth->url,"action=do_auth&login=user%20name&password=p%26ss%3Dw%20rd%23&device_id=id%20one&"));
    assert(!has(auth->url,"signature") && header(*auth,"Authorization: Bearer SYNTHETICTOKEN0123456789"));

    // Unusable input builds nothing.
    for (const char* bad : {"","portal.invalid/load.php","ftp://portal.invalid/load.php",
            "http://portal.invalid","http://u:p@portal.invalid/load.php",
            "http://portal.invalid/load.php?x=1","http:///load.php","http://portal.invalid/a b"})
        assert(!buildStalkerHandshake(bad,device,client));
    for (const char* mac : {"","00:1A:79:00:00","00:1A:79-00:00:01","00:1A:79:00:00:0G","001A79000001"}) {
        auto broken = device;
        broken.mac = mac;
        assert(!buildStalkerHandshake(endpoint,broken,client));
    }
    auto injected = client;
    injected.userAgent = "a\r\nX-Evil: 1";
    assert(!buildStalkerHandshake(endpoint,device,injected));
    injected = client;
    injected.timezone = "UTC; mac=other";
    assert(!buildStalkerHandshake(endpoint,device,injected));
    injected = client;
    injected.userAgent.clear();
    assert(!buildStalkerHandshake(endpoint,device,injected));
    injected = client;
    injected.model.clear();
    assert(!buildStalkerGetProfile(endpoint,device,injected,handshake,false));
    auto forged = handshake;
    forged.token = "a\r\nb";
    assert(!buildStalkerGetProfile(endpoint,device,client,forged,false));
    assert(!buildStalkerDoAuth(endpoint,device,client,{},{"u","p"}));
    assert(!buildStalkerDoAuth(endpoint,device,client,handshake,{"u",""}));

    const auto profile = parseStalkerProfile(fixture(directory,"profile.json"),false);
    assert(profile.status == Status::Ok && profile.message.empty());
    assert(profile.watchdogSeconds == 120u && profile.timeslotSeconds == 90u);
    const auto login = fixture(directory,"profile_login.json");
    assert(parseStalkerProfile(login,false).status == Status::LoginRequired);
    assert(parseStalkerProfile(login,true).status == Status::LoginRejected);
    const auto conflict = parseStalkerProfile(fixture(directory,"profile_conflict.json"),false);
    assert(conflict.status == Status::DeviceConflict);
    assert(conflict.message == "Device ID mismatch - Account \xf0\x9f\x94\x92 locked");
    assert(parseStalkerProfile("{\"js\":{\"status\":1}}",false).status == Status::Blocked);
    assert(parseStalkerProfile("{\"js\":{\"status\":0,\"block_msg\":\"Expired\"}}",false).status == Status::Blocked);
    const auto longText = parseStalkerProfile("{\"js\":{\"msg\":\""+std::string(2000,'x')+"\"}}",false);
    assert(longText.status == Status::Blocked && longText.message.size() == 512);

    assert(parseStalkerDoAuth("{\"js\":true}") == Status::Ok);
    assert(parseStalkerDoAuth("{\"js\":false}") == Status::LoginRejected);
    for (const char* body : {"{\"js\":1}","{\"js\":\"true\"}","{\"js\":{}}","{\"js\":{\"ok\":true}}"})
        assert(parseStalkerDoAuth(body) == Status::Malformed);

    // Failure replies mean the same for all three actions and carry no token.
    for (const char* body : {"Authorization failed.","  authorization   failed 12 \n","{\"js\":\"Authorization failed.\"}"}) {
        assert(parseStalkerHandshake(body).status == Status::AuthFailed);
        assert(parseStalkerProfile(body,false).status == Status::AuthFailed);
        assert(parseStalkerDoAuth(body) == Status::AuthFailed);
    }
    for (const char* body : {"Access denied.", R"({"js":{"error":"Access denied."}})"}) {
        assert(parseStalkerHandshake(body).status == Status::Blocked);
        assert(parseStalkerProfile(body,false).status == Status::Blocked);
        assert(parseStalkerDoAuth(body) == Status::Blocked);
    }
    assert(parseStalkerHandshake("Unauthorized request.").status == Status::PortalError);
    assert(parseStalkerHandshake(R"({"js":{"token":123}})").status == Status::Malformed);
    assert(parseStalkerHandshake(R"({"js":{"token":"t","error":true}})").status == Status::PortalError);
    assert(parseStalkerHandshake(R"({"js":{"token":"t","error":false}})").status == Status::Ok);
    for (const char* body : {R"({"js":{"status":99}})", R"({"js":{"status":null}})",
            R"({"js":{"status":"bogus"}})", R"({"js":{"unrelated":true}})"})
        assert(parseStalkerProfile(body,false).status == Status::Malformed);
    const std::string other = "{\"js\":{\"token\":\"t\",\"error\":\"Synthetic failure\"}}";
    assert(parseStalkerHandshake(other).status == Status::PortalError);
    assert(parseStalkerHandshake(other).token.empty());
    for (const char* body : {"","<html>Authorization required</html>","{}","{\"js\":null}","{\"js\":[]}",
            "{\"js\":{}}","{\"js\":{\"token\":\"\"}}","{\"js\":{\"token\":\"a b\"}}",
            "{\"js\":{\"token\":\"a\",\"token\":\"b\"}}","{\"js\":{\"token\":\"a\"}}x"})
        assert(parseStalkerHandshake(body).status == Status::Malformed);
    assert(parseStalkerProfile("{\"js\":{}}",false).status == Status::Malformed);
    assert(parseStalkerHandshake("{\"js\":{\"token\":\"t\",\"not_valid\":\"1\"}}").notValid);
    const std::string huge(256*1024+1,' ');
    assert(parseStalkerHandshake(huge).status == Status::LimitExceeded);
    assert(parseStalkerProfile(huge,false).status == Status::LimitExceeded);
    assert(parseStalkerDoAuth(huge) == Status::LimitExceeded);

    std::cout << "stalker auth tests passed\n";
}
