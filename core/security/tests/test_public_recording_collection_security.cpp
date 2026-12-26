#include "SecurityHttpGateBrowserTestFixture.h"

#include <cassert>
#include <string>
#include <utility>
#include <vector>

namespace {
constexpr const char* Permission = "recordings.view";
constexpr const char* Route = "/api/v1/recordings";

HttpServerRequest browserGet(
    SecurityHttpGateBrowserTestFixture& fixture,
    const std::string& target)
{
    HttpServerRequest request;
    request.method = "GET";
    request.path = target;
    request.headers["X-Request-ID"] = "r2-recording-security";
    fixture.addBrowserAuthentication(request);
    return request;
}

bool hasDecision(
    const AccountabilityEventRepository& repository,
    const std::string& reason,
    const std::string& backend)
{
    for (const AccountabilityEvent& event : repository.listAll())
    {
        if (event.permission == Permission &&
            event.backendId == backend && event.reasonCode == reason)
            return true;
    }
    return false;
}
}

int main()
{
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "backend-a"));
        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, std::string(Route) +
                "?backendId=backend-a&limit=50"));
        assert(decision.allowed);
        assert(decision.authorizedBackendIds ==
            (std::vector<std::string>{"backend-a"}));
        assert(hasDecision(fixture.accountabilityRepository,
            "permission_granted", "backend-a"));
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "backend-a"));
        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, std::string(Route) +
                "?backendId=backend-a&view=folders&limit=30&offset=0"));
        assert(decision.allowed);
        assert(decision.authorizedBackendIds ==
            (std::vector<std::string>{"backend-a"}));
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, "channels.view", "backend-a"));
        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, std::string(Route) +
                "?backendId=backend-a"));
        assert(!decision.allowed);
        assert(decision.rejection.statusCode == 403);
        assert(decision.authorizedBackendIds.empty());
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "backend-a"));
        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, std::string(Route) +
                "?backendId=backend-b"));
        assert(!decision.allowed);
        assert(decision.rejection.statusCode == 403);
        assert(hasDecision(fixture.accountabilityRepository,
            "backend_scope_denied", "backend-b"));
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "*"));
        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, std::string(Route) +
                "?backendId=backend-a"));
        assert(decision.allowed);
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        for (const std::string& invalid : {
            std::string(Route),
            std::string(Route) + "?backendId=",
            std::string(Route) + "?backendId=a&backendId=b",
            std::string(Route) + "?backendId=%2Fprivate",
        })
        {
            const auto decision = fixture.gate.evaluate(
                browserGet(fixture, invalid));
            assert(!decision.allowed);
            assert(decision.rejection.statusCode == 400);
        }
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        HttpServerRequest anonymous;
        anonymous.method = "GET";
        anonymous.path = std::string(Route) + "?backendId=backend-a";
        const auto decision = fixture.gate.evaluate(anonymous);
        assert(!decision.allowed);
        assert(decision.rejection.statusCode == 401);
    }

    // nativeMatch=1 is a projection option: the existing exact backend
    // recordings.view admission decides, with and without it.
    for (const std::string& target : {
        std::string(Route) + "?backendId=backend-a&view=new&nativeMatch=1",
        std::string("/api/v1/genres/recordings"
            "?backendId=backend-a&genreId=crime&nativeMatch=1")})
    {
        {
            SecurityHttpGateBrowserTestFixture fixture;
            assert(fixture.grantRepository.ensureGrant(
                fixture.actorId, Permission, "backend-a"));
            assert(fixture.gate.evaluate(browserGet(fixture, target)).allowed);
        }
        {
            SecurityHttpGateBrowserTestFixture fixture;
            assert(fixture.grantRepository.ensureGrant(
                fixture.actorId, "channels.view", "backend-a"));
            const auto denied = fixture.gate.evaluate(browserGet(fixture, target));
            assert(!denied.allowed && denied.rejection.statusCode == 403);
        }
        {
            SecurityHttpGateBrowserTestFixture fixture;
            assert(fixture.grantRepository.ensureGrant(
                fixture.actorId, Permission, "backend-b"));
            const auto denied = fixture.gate.evaluate(browserGet(fixture, target));
            assert(!denied.allowed && denied.rejection.statusCode == 403);
        }
        {
            SecurityHttpGateBrowserTestFixture fixture;
            HttpServerRequest anonymous;
            anonymous.method = "GET";
            anonymous.path = target;
            const auto denied = fixture.gate.evaluate(anonymous);
            assert(!denied.allowed && denied.rejection.statusCode == 401);
        }
    }

    // M1 detail is authenticated and requires the same per-backend
    // recordings.view grant as the flat Recording collection.
    const std::string detail =
        "/api/v1/recordings/rec_0123456789abcdef0123456789abcdef"
        "?backendId=backend-a";
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "backend-a"));
        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, detail));
        assert(decision.allowed);
        assert(decision.authorizedBackendIds ==
            (std::vector<std::string>{"backend-a"}));
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "backend-b"));
        const auto blocked = fixture.gate.evaluate(
            browserGet(fixture, detail));
        assert(!blocked.allowed);
        assert(blocked.rejection.statusCode == 403);
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        const auto noGrant = fixture.gate.evaluate(
            browserGet(fixture, detail));
        assert(!noGrant.allowed);
        assert(noGrant.rejection.statusCode == 403);
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        HttpServerRequest anonymous;
        anonymous.method = "GET";
        anonymous.path = detail;
        const auto blocked = fixture.gate.evaluate(anonymous);
        assert(!blocked.allowed);
        assert(blocked.rejection.statusCode == 401);
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "backend-a"));
        const auto blocked = fixture.gate.evaluate(
            browserGet(fixture,
                "/api/v1/recordings/rec_0123456789abcdef0123456789abcdef"
                "?backendId=backend-a&backendId=backend-b"));
        assert(!blocked.allowed);
        assert(blocked.rejection.statusCode == 400);
    }

    // M2 Artwork list and binary bytes inherit the exact recordings.view
    // grant; a different backend grant must never authorize either.
    const std::string artwork =
        "/api/v1/recordings/rec_0123456789abcdef0123456789abcdef/artwork";
    for (const auto& target : {
        artwork + "?backendId=backend-a",
        artwork + "/0123456789abcdef0123456789abcdef?backendId=backend-a"})
    {
        SecurityHttpGateBrowserTestFixture allowed;
        assert(allowed.grantRepository.ensureGrant(
            allowed.actorId, Permission, "backend-a"));
        const auto decision = allowed.gate.evaluate(browserGet(allowed, target));
        assert(decision.allowed);
        assert(decision.authorizedBackendIds ==
            (std::vector<std::string>{"backend-a"}));

        SecurityHttpGateBrowserTestFixture denied;
        assert(denied.grantRepository.ensureGrant(
            denied.actorId, Permission, "backend-b"));
        const auto blocked = denied.gate.evaluate(browserGet(denied, target));
        assert(!blocked.allowed);
        assert(blocked.rejection.statusCode == 403);
        assert(hasDecision(denied.accountabilityRepository,
            "backend_scope_denied", "backend-a"));

        SecurityHttpGateBrowserTestFixture unauthenticated;
        HttpServerRequest request;
        request.method = "GET";
        request.path = target;
        const auto noSession = unauthenticated.gate.evaluate(request);
        assert(!noSession.allowed);
        assert(noSession.rejection.statusCode == 401);
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "backend-a"));
        const auto duplicated = fixture.gate.evaluate(browserGet(
            fixture, artwork + "?backendId=backend-a&backendId=backend-b"));
        assert(!duplicated.allowed);
        assert(duplicated.rejection.statusCode == 400);
    }

    // A public trailer uses the same existing backend grant as detail/artwork.
    const std::string trailer =
        "/api/v1/backends/backend-a/recordings/metadata/trailer"
        "?recordingId=rec_0123456789abcdef0123456789abcdef";
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(fixture.actorId, Permission, "backend-a"));
        const auto allowed = fixture.gate.evaluate(browserGet(fixture, trailer));
        assert(allowed.allowed && allowed.authorizedBackendIds ==
            (std::vector<std::string>{"backend-a"}));
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(fixture.actorId, Permission, "backend-b"));
        const auto denied = fixture.gate.evaluate(browserGet(fixture, trailer));
        assert(!denied.allowed && denied.rejection.statusCode == 403);
    }

    // Public-v1 Genre collections use the same recordings.view authorization.
    for (const std::string target : {
        "/api/v1/genres?backendId=backend-a&limit=30",
        "/api/v1/genres/recordings?backendId=backend-a&genreId=crime&limit=30"
    })
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "backend-a"));
        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, target));
        assert(decision.allowed);
        assert(decision.authorizedBackendIds ==
            (std::vector<std::string>{"backend-a"}));
    }
    {
        SecurityHttpGateBrowserTestFixture fixture;
        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "backend-a"));
        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, "/api/v1/genres?backendId=backend-b"));
        assert(!decision.allowed);
        assert(decision.rejection.statusCode == 403);
    }
    for (const auto& scenario : {
        std::pair<std::string, std::string>{
            "/api/v1/search/recordings?backendId=backend-a&query=Hobbit",
            "recordings.view"},
        {"/api/v1/search/epg?backendId=backend-a&query=Hobbit",
            "epg.view"}})
    {
        SecurityHttpGateBrowserTestFixture granted;
        assert(granted.grantRepository.ensureGrant(
            granted.actorId, scenario.second, "backend-a"));
        assert(granted.gate.evaluate(browserGet(granted, scenario.first)).allowed);

        SecurityHttpGateBrowserTestFixture denied;
        assert(denied.grantRepository.ensureGrant(
            denied.actorId, scenario.second, "backend-b"));
        const auto blocked =
            denied.gate.evaluate(browserGet(denied, scenario.first));
        assert(!blocked.allowed);
        assert(blocked.rejection.statusCode == 403);
    }
    // Combined search reads exactly the two already-authorized resources.
    {
        const std::string path = "/api/v1/search?backendId=backend-a&query=Hobbit";
        SecurityHttpGateBrowserTestFixture both;
        assert(both.grantRepository.ensureGrant(both.actorId, "recordings.view", "backend-a"));
        assert(both.grantRepository.ensureGrant(both.actorId, "epg.view", "backend-a"));
        const auto allowed = both.gate.evaluate(browserGet(both, path));
        assert(allowed.allowed && allowed.authorizedBackendIds ==
            std::vector<std::string>{"backend-a"});
        for (const auto& one : {"recordings.view", "epg.view"})
        {
            SecurityHttpGateBrowserTestFixture single;
            assert(single.grantRepository.ensureGrant(single.actorId, one, "backend-a"));
            const auto denied = single.gate.evaluate(browserGet(single, path));
            assert(!denied.allowed && denied.rejection.statusCode == 403);
        }
        SecurityHttpGateBrowserTestFixture different;
        assert(different.grantRepository.ensureGrant(different.actorId, "recordings.view", "backend-a"));
        assert(different.grantRepository.ensureGrant(different.actorId, "epg.view", "backend-b"));
        assert(!different.gate.evaluate(browserGet(different, path)).allowed);
    }

    // Public metadata artwork is read-only and backend-scoped.
    const std::string metadataArtworkTarget =
        "/api/v1/backends/backend-a/metadata/artwork"
        "?externalNamespace=movie&externalId=13"
        "&posterReference=%2Fexample.jpg";

    {
        SecurityHttpGateBrowserTestFixture fixture;

        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "backend-a"));

        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, metadataArtworkTarget));

        assert(decision.allowed);
        assert(decision.authorizedBackendIds ==
            (std::vector<std::string>{"backend-a"}));
    }

    {
        SecurityHttpGateBrowserTestFixture fixture;

        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, Permission, "backend-b"));

        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, metadataArtworkTarget));

        assert(!decision.allowed);
        assert(decision.rejection.statusCode == 403);
    }

    {
        SecurityHttpGateBrowserTestFixture fixture;

        assert(fixture.grantRepository.ensureGrant(
            fixture.actorId, "channels.view", "backend-a"));

        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, metadataArtworkTarget));

        assert(!decision.allowed);
        assert(decision.rejection.statusCode == 403);
    }

    {
        SecurityHttpGateBrowserTestFixture fixture;

        const auto decision = fixture.gate.evaluate(
            browserGet(fixture, metadataArtworkTarget));

        assert(!decision.allowed);
        assert(decision.rejection.statusCode == 403);
    }

    {
        SecurityHttpGateBrowserTestFixture fixture;

        HttpServerRequest anonymous;
        anonymous.method = "GET";
        anonymous.path = metadataArtworkTarget;

        const auto decision = fixture.gate.evaluate(anonymous);

        assert(!decision.allowed);
        assert(decision.rejection.statusCode == 401);
    }

    return 0;
}
