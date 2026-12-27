#include "RestfulApiSearchTimerCommandExecutor.h"

#include "HttpRequest.h"
#include "HttpResponse.h"
#include "IHttpClient.h"
#include "SearchTimerCreateRequest.h"
#include "SearchTimerUpdateRequest.h"

#include <cassert>
#include <iostream>
#include <string>
#include <vector>

namespace
{
class SequencedHttpClient final : public IHttpClient
{
public:
    explicit SequencedHttpClient(
        std::vector<HttpResponse> responses)
        : responses_(std::move(responses))
    {
    }

    HttpResponse execute(
        const HttpRequest& request) const override
    {
        requests_.push_back(request);

        assert(nextResponse_ < responses_.size());

        return responses_[nextResponse_++];
    }

    const std::vector<HttpRequest>& requests() const
    {
        return requests_;
    }

private:
    std::vector<HttpResponse> responses_;
    mutable std::vector<HttpRequest> requests_;
    mutable std::size_t nextResponse_ = 0;
};

SearchTimerCreateRequest makeCreateRequest(
    const std::string& query)
{
    SearchTimerCreateRequest request;
    request.backendId = "default";
    request.name = query;
    request.query = query;
    request.active = true;
    request.directory = "VDR-Suite-Validation";
    request.compareTitle = true;
    request.compareSubtitle = true;
    request.compareSummary = true;
    request.matchMode = 5;
    request.matchTolerance = 2;
    return request;
}

SearchTimerUpdateRequest makeUpdateRequest(
    const std::string& nativeId,
    const std::string& query)
{
    SearchTimerUpdateRequest request;
    request.backendId = "default";
    request.backendNativeId = nativeId;
    request.name = query;
    request.query = query;
    request.active = true;
    request.directory = "VDR-Suite-Validation";
    request.compareTitle = true;
    request.compareSubtitle = true;
    request.compareSummary = true;
    request.matchMode = 5;
    request.matchTolerance = 2;
    return request;
}

void createUsesReturnedTextIdWhenAvailable()
{
    HttpResponse createResponse;
    createResponse.statusCode = 200;
    createResponse.body = "Id: 17";

    SequencedHttpClient httpClient({createResponse});
    RestfulApiSearchTimerCommandExecutor executor(httpClient);

    const auto result =
        executor.create(
            makeCreateRequest("VDR-Suite Native Fuzzy Direct Id"));

    assert(result.success);
    assert(result.searchTimer.backendId() == "default");
    assert(result.searchTimer.backendNativeId() == "17");
    assert(result.searchTimer.query() == "VDR-Suite Native Fuzzy Direct Id");
    assert(httpClient.requests().size() == 1);
    assert(httpClient.requests()[0].method == "POST");
    assert(httpClient.requests()[0].url == "/searchtimers");
}

void createDefersMissingNativeIdToDurableDispatcher()
{
    HttpResponse createResponse;
    createResponse.statusCode = 200;
    createResponse.body = "";
    SequencedHttpClient httpClient({createResponse});
    RestfulApiSearchTimerCommandExecutor executor(httpClient);
    const auto result = executor.create(
        makeCreateRequest("VDR-Suite Native Fuzzy Empty Body"));
    assert(result.success);
    assert(result.searchTimer.backendId() == "default");
    assert(result.searchTimer.backendNativeId().empty());
    // The command executor is not a second query-only readback owner.
    assert(httpClient.requests().size() == 1);
    assert(httpClient.requests()[0].method == "POST");
    assert(httpClient.requests()[0].url == "/searchtimers");
}

void createInactiveStagingNeverEnablesNativeEpgsearchAutomation()
{
    HttpResponse createResponse;
    createResponse.statusCode = 200;
    createResponse.body = "Id: 79";

    SequencedHttpClient httpClient({createResponse});
    RestfulApiSearchTimerCommandExecutor executor(httpClient);
    SearchTimerCreateRequest request = makeCreateRequest("Terra X");
    request.active = false;
    const auto created = executor.create(request);
    assert(created.success);
    assert(!created.searchTimer.isActive());
    assert(httpClient.requests().size() == 1);
    const auto& write = httpClient.requests().front();
    assert(write.method == "POST");
    assert(write.url == "/searchtimers");
    assert(write.body.find("\"use_as_searchtimer\":0") !=
        std::string::npos);
    assert(write.body.find("\"use_as_searchtimer\":1") ==
        std::string::npos);
}

void createMapsTitleOnlySearchFieldsToRestfulApiBody()
{
    HttpResponse createResponse;
    createResponse.statusCode = 200;
    createResponse.body = "Id: 77";

    SequencedHttpClient httpClient({createResponse});
    RestfulApiSearchTimerCommandExecutor executor(httpClient);

    SearchTimerCreateRequest request =
        makeCreateRequest("Amerika");

    request.compareTitle = true;
    request.compareSubtitle = false;
    request.compareSummary = false;
    request.compareCategories = false;

    const auto result =
        executor.create(request);

    assert(result.success);
    assert(httpClient.requests().size() == 1);

    const std::string& body =
        httpClient.requests()[0].body;

    assert(body.find("\"search\":\"Amerika\"") != std::string::npos);
    assert(body.find("\"use_title\":1") != std::string::npos);
    assert(body.find("\"use_subtitle\":0") != std::string::npos);
    assert(body.find("\"use_description\":0") != std::string::npos);
    assert(body.find("\"compare_title\":1") != std::string::npos);
    assert(body.find("\"compare_subtitle\":0") != std::string::npos);
    assert(body.find("\"compare_summary\":0") != std::string::npos);
}

void independentRepeatFieldsAreWrittenSeparately()
{
    HttpResponse response;
    response.statusCode = 200;
    response.body = "Id: 79";
    SequencedHttpClient httpClient({response, response});
    RestfulApiSearchTimerCommandExecutor executor(httpClient);
    auto request = makeCreateRequest("Amerika");
    request.compareTitle = true;
    request.compareSubtitle = false;
    request.compareSummary = true;
    request.repeatCompareTitle = false;
    request.repeatCompareSubtitle = true;
    request.repeatCompareSummary = false;
    assert(executor.create(request).success);
    SearchTimerUpdateRequest update;
    update.backendNativeId = "79";
    update.name = "Amerika";
    update.query = "Amerika";
    update.compareTitle = true;
    update.compareSubtitle = false;
    update.compareSummary = true;
    update.repeatCompareTitle = false;
    update.repeatCompareSubtitle = true;
    update.repeatCompareSummary = false;
    assert(executor.update(update).success);
    assert(httpClient.requests().size() == 2);
    for (const auto& write : httpClient.requests())
    {
        assert(write.body.find("\"use_title\":1") != std::string::npos);
        assert(write.body.find("\"use_subtitle\":0") != std::string::npos);
        assert(write.body.find("\"use_description\":1") != std::string::npos);
        assert(write.body.find("\"compare_title\":0") != std::string::npos);
        assert(write.body.find("\"compare_subtitle\":1") != std::string::npos);
        assert(write.body.find("\"compare_summary\":0") != std::string::npos);
    }
}

void createMapsSubtitleAndSummarySearchFieldsToRestfulApiBody()
{
    HttpResponse createResponse;
    createResponse.statusCode = 200;
    createResponse.body = "Id: 78";

    SequencedHttpClient httpClient({createResponse});
    RestfulApiSearchTimerCommandExecutor executor(httpClient);

    SearchTimerCreateRequest request =
        makeCreateRequest("Amerika");

    request.compareTitle = false;
    request.compareSubtitle = true;
    request.compareSummary = true;

    const auto result =
        executor.create(request);

    assert(result.success);
    assert(httpClient.requests().size() == 1);

    const std::string& body =
        httpClient.requests()[0].body;

    assert(body.find("\"use_title\":0") != std::string::npos);
    assert(body.find("\"use_subtitle\":1") != std::string::npos);
    assert(body.find("\"use_description\":1") != std::string::npos);
    assert(body.find("\"compare_title\":0") != std::string::npos);
    assert(body.find("\"compare_subtitle\":1") != std::string::npos);
    assert(body.find("\"compare_summary\":1") != std::string::npos);
}

void createTransmitsNativeBoundedActivation()
{
    HttpResponse response;
    response.statusCode = 200;
    response.body = "OK, Id: 91";
    SequencedHttpClient client({response, response, response});
    RestfulApiSearchTimerCommandExecutor executor(client);
    auto request = makeCreateRequest("From date");
    request.active = true;
    request.activeFrom = "01795046400";
    request.activeUntil = "1795132800";
    assert(executor.create(request).success);
    request.activeUntil.clear();
    assert(executor.create(request).success);
    request.active = false;
    assert(executor.create(request).success);
    assert(client.requests().size() == 3);
    const auto& first = client.requests()[0].body;
    assert(first.find("\"use_as_searchtimer\":2") != std::string::npos);
    assert(first.find("\"use_as_searchtimer_from\":1795046400") != std::string::npos);
    assert(first.find("\"use_as_searchtimer_til\":1795132800") != std::string::npos);
    assert(client.requests()[1].body.find("\"use_as_searchtimer\":2") != std::string::npos);
    assert(client.requests()[1].body.find("\"use_as_searchtimer_til\":0") != std::string::npos);
    assert(client.requests()[2].body.find("\"use_as_searchtimer\":0") != std::string::npos);
}

void createFtaSuppliesNativePlaceholder()
{
    HttpResponse response;
    response.statusCode = 200;
    response.body = "OK, Id: 89";
    SequencedHttpClient client({response});
    RestfulApiSearchTimerCommandExecutor executor(client);
    auto request = makeCreateRequest("FTA");
    request.useChannel = 3;
    request.channels.clear();
    assert(executor.create(request).success);
    assert(client.requests().size() == 1);
    assert(client.requests()[0].body.find("\"use_channel\":3") != std::string::npos);
    assert(client.requests()[0].body.find("\"channels\":\"0\"") != std::string::npos);
}

void createSerializesStructuredSearchTimerOptionListsAsJsonArrays()
{
    HttpResponse createResponse;
    createResponse.statusCode = 200;
    createResponse.body = "Id: 88";

    SequencedHttpClient httpClient({createResponse});
    RestfulApiSearchTimerCommandExecutor executor(httpClient);

    SearchTimerCreateRequest request =
        makeCreateRequest("Advanced Options");

    request.blacklistMode = 1;
    request.blacklistIdList = {"3", "7"};
    request.useExtendedEpgInfo = true;
    request.extendedEpgInfoList = {"category=movie", "actor=John Doe"};

    const auto result =
        executor.create(request);

    assert(result.success);
    assert(httpClient.requests().size() == 1);

    const std::string& body =
        httpClient.requests()[0].body;

    assert(body.find("\"blacklist_ids\":[\"3\",\"7\"]")
           != std::string::npos);
    assert(body.find("\"ext_epg_info\":[\"category=movie\",\"actor=John Doe\"]")
           != std::string::npos);
    assert(body.find("\"blacklist_ids\":\"") == std::string::npos);
    assert(body.find("\"ext_epg_info\":\"") == std::string::npos);
}

void updateSerializesLegacySearchTimerOptionListsAsJsonArrays()
{
    HttpResponse updateResponse;
    updateResponse.statusCode = 200;
    updateResponse.body = "OK, Id:17";

    SequencedHttpClient httpClient({updateResponse});
    RestfulApiSearchTimerCommandExecutor executor(httpClient);

    SearchTimerUpdateRequest request =
        makeUpdateRequest(
            "17",
            "Advanced Options Updated");

    request.blacklistMode = 1;
    request.blacklistIds = "3, 7";
    request.useExtendedEpgInfo = true;
    request.extendedEpgInfo = "category=movie; actor=John Doe";

    const auto result =
        executor.update(request);

    assert(result.success);
    assert(httpClient.requests().size() == 1);

    const std::string& body =
        httpClient.requests()[0].body;

    assert(body.find("\"id\":17") != std::string::npos);
    assert(body.find("\"blacklist_ids\":[\"3\",\"7\"]")
           != std::string::npos);
    assert(body.find("\"ext_epg_info\":[\"category=movie\",\"actor=John Doe\"]")
           != std::string::npos);
}

void updateUsesRestfulApiPostContractWithNumericIdInBody()
{
    HttpResponse updateResponse;
    updateResponse.statusCode = 200;
    updateResponse.body = "OK, Id:17";

    SequencedHttpClient httpClient({updateResponse});
    RestfulApiSearchTimerCommandExecutor executor(httpClient);

    const auto result =
        executor.update(
            makeUpdateRequest(
                "17",
                "VDR-Suite Native Fuzzy Updated"));

    assert(result.success);
    assert(result.searchTimer.backendId() == "default");
    assert(result.searchTimer.backendNativeId() == "17");
    assert(result.searchTimer.query() == "VDR-Suite Native Fuzzy Updated");

    assert(httpClient.requests().size() == 1);
    assert(httpClient.requests()[0].method == "POST");
    assert(httpClient.requests()[0].url == "/searchtimers");
    assert(httpClient.requests()[0].headers.at("Accept") == "text/plain");
    assert(httpClient.requests()[0].headers.at("Content-Type") == "application/json");

    const std::string& body =
        httpClient.requests()[0].body;

    assert(body.find("\"id\":17") != std::string::npos);
    assert(body.find("\"search\":\"VDR-Suite Native Fuzzy Updated\"")
           != std::string::npos);
    assert(body.find("\"use_as_searchtimer\":1") != std::string::npos);
}

void createNeverGuessesIdFromAmbiguousQuery()
{
    HttpResponse createResponse;
    createResponse.statusCode = 200;
    createResponse.body = "";
    SequencedHttpClient httpClient({createResponse});
    RestfulApiSearchTimerCommandExecutor executor(httpClient);
    const auto result = executor.create(
        makeCreateRequest("VDR-Suite Native Fuzzy Ambiguous"));
    assert(result.success);
    assert(result.searchTimer.backendNativeId().empty());
    assert(httpClient.requests().size() == 1);
}

}

int main()
{
    createUsesReturnedTextIdWhenAvailable();
    createDefersMissingNativeIdToDurableDispatcher();
    createInactiveStagingNeverEnablesNativeEpgsearchAutomation();
    createMapsTitleOnlySearchFieldsToRestfulApiBody();
    independentRepeatFieldsAreWrittenSeparately();
    createMapsSubtitleAndSummarySearchFieldsToRestfulApiBody();
    createTransmitsNativeBoundedActivation();
    createFtaSuppliesNativePlaceholder();
    createSerializesStructuredSearchTimerOptionListsAsJsonArrays();
    updateSerializesLegacySearchTimerOptionListsAsJsonArrays();
    updateUsesRestfulApiPostContractWithNumericIdInBody();
    createNeverGuessesIdFromAmbiguousQuery();

    std::cout
        << "test_restful_api_search_timer_command_executor passed"
        << std::endl;

    return 0;
}
