#include "IHttpClient.h"
#include "RestfulApiNativeTimerInventoryReader.h"
#include "RestfulApiNativeTimerModifyReadbackReader.h"

#include <cassert>
#include <deque>
#include <iostream>
#include <string>

using namespace vdrsuite::vdr;
using namespace vdrsuite::timers;

namespace
{
class FakeHttpClient final : public IHttpClient
{
public:
    HttpResponse response;
    mutable int calls = 0;
    mutable HttpRequest lastRequest;
    mutable std::deque<HttpResponse> scripted;

    HttpResponse execute(const HttpRequest& request) const override
    {
        ++calls;
        lastRequest = request;
        if (!scripted.empty()) {
            auto next = scripted.front();
            scripted.pop_front();
            return next;
        }
        return response;
    }
};

RestfulApiNativeTimerInventoryReadRequest request()
{
    RestfulApiNativeTimerInventoryReadRequest value;
    value.backendId = "backend:a";
    value.backendGeneration = 8;
    value.observedAt = 2200;
    return value;
}

void testPassiveInventoryReuse()
{
    FakeHttpClient http;
    http.response.statusCode = 200;
    http.response.body = R"({"timers":[
        {"id":"one","channel":"C1","title":"A","start":930,"stop":1000,"flags":1},
        {"id":"two","channel":"C1","title":"B","start":1030,"stop":1100,"flags":1},
        {"id":"three","channel":"C2","title":"C","start":1130,"stop":1200,"flags":1},
        {"id":"four","channel":"C2","title":"D","start":1230,"stop":1300,"flags":1}]})";
    RestfulApiNativeTimerModifyReadbackReader reader(http);
    RestfulApiNativeTimerModifyReadbackReader::PassiveInventory pass;
    NativeTimerModifyReadRequest selected;
    selected.backendId = "backend:a";
    selected.backendGeneration = 8;
    selected.notBefore = 2200;
    selected.observedAt = 2200;
    for (const auto* id : {"one", "two", "three", "four"}) {
        selected.backendNativeTimerId = id;
        const auto read = reader.readPassive(selected, pass);
        assert(read.ok());
        assert(read.observation.backendNativeTimerId == id);
        assert(read.observation.observedAt == 2200);
        ++selected.observedAt;
    }
    assert(http.calls == 2);
    selected.backendNativeTimerId = "missing";
    assert(reader.readPassive(selected, pass).status ==
           NativeTimerModifyReadStatus::notFound);
    assert(http.calls == 2);
    selected.backendNativeTimerId = "two";
    // Mutation readback always performs the original two direct reads.
    const auto mutation = reader.read(selected);
    assert(mutation.ok() && mutation.observation.observedAt == 2204);
    assert(http.calls == 4);
    // Generation change, backend change and old evidence each require a
    // new independent pair. Original timestamps are never extended.
    selected.backendGeneration = 9;
    assert(reader.readPassive(selected, pass).ok());
    assert(http.calls == 6);
    selected.backendId = "backend:b";
    assert(reader.readPassive(selected, pass).ok());
    assert(http.calls == 8);
    selected.observedAt = 2235;
    assert(reader.readPassive(selected, pass).observation.observedAt == 2235);
    assert(http.calls == 10);
    RestfulApiNativeTimerModifyReadbackReader::PassiveInventory nextPass;
    assert(reader.readPassive(selected, nextPass).ok());
    assert(http.calls == 12);

    // Inconsistent independent inventory results cannot seed a reusable
    // snapshot. A subsequent successful request must perform both reads.
    RestfulApiNativeTimerModifyReadbackReader::PassiveInventory failedPass;
    auto inconsistent = http.response;
    inconsistent.body = R"({"timers":[]})";
    http.scripted.push_back(http.response);
    http.scripted.push_back(inconsistent);
    assert(reader.readPassive(selected, failedPass).status ==
           NativeTimerModifyReadStatus::inconsistent);
    assert(http.calls == 14);
    assert(reader.readPassive(selected, failedPass).ok());
    assert(http.calls == 16);
    std::cout << "PASSIVE_NATIVE_TIMER_INVENTORY_REUSE=PASS calls=8_to_2\n";
}
}

int main()
{
    FakeHttpClient http;
    RestfulApiNativeTimerInventoryReader reader(http);

    http.response.statusCode = 200;
    http.response.body = R"({"timers":[]})";
    auto empty = reader.read(request());
    assert(empty.ok());
    assert(nativeTimerInventoryEvidenceValid(empty.evidence));
    assert(empty.evidence.backendNativeTimerIds.empty());
    assert(http.lastRequest.method == "GET");
    assert(http.lastRequest.url == "/timers.json");
    assert(http.lastRequest.headers.at("Accept") == "application/json");

    http.response.body = R"({"timers":[{"id":"17","title":"A"},{"number":4,"title":"B"}],"count":2})";
    auto complete = reader.read(request());
    assert(complete.ok());
    assert(complete.evidence.backendNativeTimerIds.size() == 2);
    assert(complete.evidence.backendNativeTimerIds[0] == "17");
    assert(complete.evidence.backendNativeTimerIds[1] == "4");

    http.response.statusCode = 503;
    http.response.body = R"({"timers":[]})";
    auto httpError = reader.read(request());
    assert(httpError.status == RestfulApiNativeTimerInventoryReadStatus::httpError);
    assert(httpError.httpStatusCode == 503);
    assert(httpError.evidence.completeness == NativeTimerInventoryCompleteness::unknown);

    http.response.statusCode = 200;
    http.response.body = R"({"timers":)";
    assert(reader.read(request()).status == RestfulApiNativeTimerInventoryReadStatus::parseError);

    http.response.body = R"({"count":0})";
    assert(reader.read(request()).status == RestfulApiNativeTimerInventoryReadStatus::parseError);

    http.response.body = R"({"timers":[{"title":"missing id"}]})";
    assert(reader.read(request()).status == RestfulApiNativeTimerInventoryReadStatus::parseError);

    http.response.body = R"({"timers":[{"id":"17"},{"id":"17"}]})";
    assert(reader.read(request()).status == RestfulApiNativeTimerInventoryReadStatus::parseError);

    http.response.body = R"([{"id":"20"},{"number":"3"}])";
    auto rootArray = reader.read(request());
    assert(rootArray.ok());
    assert(rootArray.evidence.backendNativeTimerIds[0] == "20");
    assert(rootArray.evidence.backendNativeTimerIds[1] == "3");

    http.response.body = R"({"meta":{"nested":[true,false,null,{"x":"y"}]},"timers":[{"id":"21"}]})";
    assert(reader.read(request()).ok());

    http.response.body = R"({"timers":[{"id":"21","id":"22"}]})";
    assert(reader.read(request()).status == RestfulApiNativeTimerInventoryReadStatus::parseError);

    http.response.body = R"({"timers":[{"number":-1}]})";
    assert(reader.read(request()).status == RestfulApiNativeTimerInventoryReadStatus::parseError);

    http.response.body = R"({"timers":[{"number":4.5}]})";
    assert(reader.read(request()).status == RestfulApiNativeTimerInventoryReadStatus::parseError);

    http.response.body = std::string(4 * 1024 * 1024 + 1, 'x');
    assert(reader.read(request()).status == RestfulApiNativeTimerInventoryReadStatus::parseError);

    http.response.body = R"({"timers":[{"id":"" ,"number":7}]})";
    auto fallbackNumber = reader.read(request());
    assert(fallbackNumber.ok());
    assert(fallbackNumber.evidence.backendNativeTimerIds[0] == "7");

    const int beforeInvalid = http.calls;
    auto invalid = request();
    invalid.backendGeneration = 0;
    assert(reader.read(invalid).status == RestfulApiNativeTimerInventoryReadStatus::invalidRequest);
    assert(http.calls == beforeInvalid);

    testPassiveInventoryReuse();
    std::cout << "test_restfulapi_native_timer_inventory_reader passed\n";
    return 0;
}
