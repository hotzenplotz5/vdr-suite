#include "PublicApiRuntime.h"
#include "PublicResourcePreconditions.h"

#include <cassert>
#include <string>

namespace
{

PublicOperationLookupResult operationResult(
    const std::string& operationId,
    const std::string& actorRef)
{
    PublicOperationLookupResult result;

    if (operationId == "invalid")
    {
        result.status = PublicOperationLookupStatus::invalid;
        return result;
    }

    if (operationId == "unavailable")
    {
        result.status = PublicOperationLookupStatus::unavailable;
        return result;
    }

    if (operationId != "op-1" ||
        actorRef != "actor-owner")
    {
        result.status = PublicOperationLookupStatus::notFound;
        return result;
    }

    result.status = PublicOperationLookupStatus::ok;
    result.operation.operationId = "op-1";
    result.operation.state = "queued";
    result.operation.backendId = "default";
    result.operation.resourceRevision = "7";
    return result;
}

}

int main()
{
    PublicApiRuntime& runtime = PublicApiRuntime::instance();
    runtime.resetOperationLookup();

    ApiResponse unavailableCapabilities;
    assert(runtime.tryHandleGet(
        "/api/v1/capabilities",
        "actor-owner",
        "request-capability-1",
        "",
        unavailableCapabilities));
    assert(unavailableCapabilities.statusCode == 200);
    assert(unavailableCapabilities.body.find(
        "{\"id\":\"public-api.durable-operations-read\","
        "\"version\":1,\"availability\":\"unavailable\"}") !=
        std::string::npos);

    runtime.registerOperationLookup(operationResult);
    assert(runtime.operationLookupConfigured());

    ApiResponse availableCapabilities;
    assert(runtime.tryHandleGet(
        "/api/v1/capabilities",
        "actor-owner",
        "request-capability-2",
        "",
        availableCapabilities));
    assert(availableCapabilities.body.find(
        "{\"id\":\"public-api.durable-operations-read\","
        "\"version\":1,\"availability\":\"available\"}") !=
        std::string::npos);

    runtime.registerMediaImportRecentLookup(
        [](const std::string& actor, const std::string& backend) {
            PublicMediaImportRecentResult result;
            result.available = true;
            if (actor == "actor-owner" && backend == "default") {
                PublicMediaImportRecentItem item;
                item.operationId = "op_12345678901234567890123456789012";
                item.backendId = "default";
                item.sourceId = "source_0123456789abcde";
                item.title = "Foundation · S01E01 · Der Kaiser";
                item.state = "dispatching";
                item.videoDecision = "local";
                item.requestedAt = 1720000000;
                item.agentOrigin = "previous_session";
                result.items.push_back(item);
                item.operationId = "op_22345678901234567890123456789012";
                item.agentOrigin = "previous_agent";
                result.items.push_back(item);
                item.operationId = "op_32345678901234567890123456789012";
                item.state = "succeeded";
                item.agentOrigin.clear();
                result.items.push_back(item);
            }
            return result;
        });
    ApiResponse recent;
    assert(runtime.tryHandleGet(
        "/api/v1/backends/default/media-imports", "actor-owner",
        "recent-imports", "", recent, "", "default"));
    assert(recent.statusCode == 200);
    assert(recent.body.find("\"state\":\"dispatching\"") != std::string::npos);
    assert(recent.body.find("\"videoDecision\":\"local\"") != std::string::npos);
    assert(recent.body.find("\"title\":\"Foundation") != std::string::npos);
    assert(recent.body.find("source_0123456789abcde") != std::string::npos);
    assert(recent.body.find("\"agentOrigin\":\"previous_session\"") != std::string::npos);
    assert(recent.body.find("\"agentOrigin\":\"previous_agent\"") != std::string::npos);
    const auto completed = recent.body.find("op_32345678901234567890123456789012");
    assert(completed != std::string::npos);
    assert(recent.body.substr(completed, recent.body.find('}', completed) - completed)
        .find("agentOrigin") == std::string::npos);
    ApiResponse foreignRecent;
    assert(runtime.tryHandleGet(
        "/api/v1/backends/default/media-imports", "foreign-actor",
        "recent-imports-foreign", "", foreignRecent, "", "default"));
    assert(foreignRecent.statusCode == 200 &&
           foreignRecent.body.find("\"items\":[]") != std::string::npos);
    ApiResponse wrongBackend;
    assert(runtime.tryHandleGet(
        "/api/v1/backends/default/media-imports", "actor-owner",
        "recent-imports-unscoped", "", wrongBackend));
    assert(wrongBackend.statusCode == 404);
    runtime.resetMediaImportRecentLookup();

    const std::string requestId = "request-operation-1";
    const std::string correlationId = "correlation-operation-1";

    ApiResponse read;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1?ignored=true",
        "actor-owner",
        requestId,
        correlationId,
        read));
    assert(read.statusCode == 200);
    assert(read.contentType == "application/json; charset=utf-8");
    assert(read.headers.at("Cache-Control") == "no-store");
    assert(read.headers.at("X-Content-Type-Options") == "nosniff");
    assert(read.headers.at("X-Request-ID") == requestId);
    assert(read.headers.at("X-Correlation-ID") == correlationId);

    const std::string expectedTag =
        vdrsuite::http::publicStrongEntityTag("7");
    assert(!expectedTag.empty());
    assert(read.headers.at("ETag") == expectedTag);

    assert(read.body.find(
        "\"operationId\":\"op-1\"") != std::string::npos);
    assert(read.body.find(
        "\"state\":\"queued\"") != std::string::npos);
    assert(read.body.find(
        "\"backendId\":\"default\"") != std::string::npos);
    assert(read.body.find(
        "\"self\":\"/api/v1/operations/op-1\"") !=
        std::string::npos);
    assert(read.body.find("\"sourceCleanup\"") == std::string::npos);
    assert(read.body.find("\"failureCode\"") == std::string::npos);

    runtime.registerOperationLookup(
        [](const std::string& operationId, const std::string& actorRef) {
            auto value = operationResult(operationId, actorRef);
            if (value.status == PublicOperationLookupStatus::ok) {
                value.operation.sourceCleanup = "removed";
                value.operation.resourceRevision = "7:media-cleanup:removed";
            }
            return value;
        });
    ApiResponse cleanupRead;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1", "actor-owner",
        "cleanup-projection", "", cleanupRead));
    assert(cleanupRead.statusCode == 200);
    assert(cleanupRead.body.find(
        "\"sourceCleanup\":\"removed\"") != std::string::npos);
    assert(cleanupRead.headers.at("ETag") != expectedTag);
    runtime.registerOperationLookup(
        [](const std::string& operationId, const std::string& actorRef) {
            auto value = operationResult(operationId, actorRef);
            if (value.status == PublicOperationLookupStatus::ok) {
                value.operation.sourceCleanup = "outcome_unknown";
                value.operation.resourceRevision =
                    "7:media-cleanup:outcome_unknown";
            }
            return value;
        });
    ApiResponse interruptedRead;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1", "actor-owner",
        "cleanup-interruption", "", interruptedRead));
    assert(interruptedRead.statusCode == 200);
    assert(interruptedRead.body.find(
        "\"sourceCleanup\":\"outcome_unknown\"") != std::string::npos);
    assert(interruptedRead.headers.at("ETag") != cleanupRead.headers.at("ETag"));
    runtime.registerOperationLookup(
        [](const std::string& operationId, const std::string& actorRef) {
            auto value = operationResult(operationId, actorRef);
            if (value.status == PublicOperationLookupStatus::ok) {
                value.operation.state = "outcome_unknown";
                value.operation.failureCode = "worker_signaled";
                value.operation.resourceRevision = "7:media-failure:worker_signaled";
            }
            return value;
        });
    ApiResponse encodeFailureRead;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1", "actor-owner",
        "encode-failure-projection", "", encodeFailureRead));
    assert(encodeFailureRead.statusCode == 200);
    assert(encodeFailureRead.body.find(
        "\"failureCode\":\"worker_signaled\"") != std::string::npos);
    assert(encodeFailureRead.headers.at("ETag") != expectedTag);
    runtime.registerOperationLookup(operationResult);

    for (const std::string& forbidden :
         {std::string("idempotency"),
          std::string("fingerprint"),
          std::string("payload"),
          std::string("resultReference"),
          std::string("resourceRevision"),
          std::string("operationRevision")})
    {
        assert(read.body.find(forbidden) == std::string::npos);
    }

    ApiResponse notModified;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1",
        "actor-owner",
        requestId,
        correlationId,
        notModified,
        expectedTag));
    assert(notModified.statusCode == 304);
    assert(notModified.body.empty());
    assert(notModified.headers.at("ETag") == expectedTag);
    assert(notModified.headers.at("X-Request-ID") == requestId);

    ApiResponse weakNotModified;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1",
        "actor-owner",
        requestId,
        "",
        weakNotModified,
        "W/" + expectedTag));
    assert(weakNotModified.statusCode == 304);
    assert(weakNotModified.headers.at("ETag") == expectedTag);

    ApiResponse wildcardNotModified;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1",
        "actor-owner",
        requestId,
        "",
        wildcardNotModified,
        "*"));
    assert(wildcardNotModified.statusCode == 304);
    assert(wildcardNotModified.headers.at("ETag") == expectedTag);

    ApiResponse listNotModified;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1",
        "actor-owner",
        requestId,
        "",
        listNotModified,
        "\"other\", " + expectedTag));
    assert(listNotModified.statusCode == 304);

    ApiResponse changed;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1",
        "actor-owner",
        requestId,
        "",
        changed,
        "\"other\""));
    assert(changed.statusCode == 200);
    assert(changed.headers.at("ETag") == expectedTag);

    ApiResponse malformed;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1",
        "actor-owner",
        requestId,
        correlationId,
        malformed,
        "*, " + expectedTag));
    assert(malformed.statusCode == 400);
    assert(malformed.contentType == "application/problem+json");
    assert(malformed.body.find(
        "\"code\":\"invalid_request\"") != std::string::npos);

    ApiResponse anonymous;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1",
        "",
        requestId,
        "",
        anonymous));
    assert(anonymous.statusCode == 401);
    assert(anonymous.body.find(
        "\"code\":\"unauthorized\"") != std::string::npos);

    ApiResponse hidden;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1",
        "actor-other",
        requestId,
        "",
        hidden));
    assert(hidden.statusCode == 404);
    assert(hidden.body.find(
        "\"code\":\"not_found\"") != std::string::npos);

    ApiResponse missing;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/missing",
        "actor-owner",
        requestId,
        "",
        missing));
    assert(missing.statusCode == 404);

    ApiResponse invalid;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/invalid",
        "actor-owner",
        requestId,
        "",
        invalid));
    assert(invalid.statusCode == 400);

    ApiResponse unavailable;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/unavailable",
        "actor-owner",
        requestId,
        "",
        unavailable));
    assert(unavailable.statusCode == 503);
    assert(unavailable.body.find(
        "\"code\":\"service_unavailable\"") != std::string::npos);

    ApiResponse post;
    assert(runtime.tryHandlePost(
        "/api/v1/operations/op-1",
        requestId,
        "",
        post));
    assert(post.statusCode == 405);
    assert(post.headers.at("Allow") == "GET");

    for (const std::string& method :
         {std::string("PUT"),
          std::string("PATCH"),
          std::string("DELETE"),
          std::string("HEAD"),
          std::string("OPTIONS")})
    {
        ApiResponse methodMismatch;
        assert(runtime.tryHandleUnsupportedMethod(
            method,
            "/api/v1/operations/op-1",
            requestId,
            "",
            methodMismatch));
        assert(methodMismatch.statusCode == 405);
        assert(methodMismatch.headers.at("Allow") == "GET");
        assert(methodMismatch.body.find(
            "\"code\":\"method_not_allowed\"") !=
            std::string::npos);
    }

    ApiResponse nested;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1/private",
        "actor-owner",
        requestId,
        "",
        nested));
    assert(nested.statusCode == 404);

    runtime.resetOperationLookup();
    assert(!runtime.operationLookupConfigured());

    ApiResponse unconfigured;
    assert(runtime.tryHandleGet(
        "/api/v1/operations/op-1",
        "actor-owner",
        requestId,
        "",
        unconfigured));
    assert(unconfigured.statusCode == 503);

    return 0;
}
