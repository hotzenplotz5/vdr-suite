#include "Database.h"
#include "VdrChannelCacheRepository.h"

#include <cassert>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

namespace
{
VdrChannel channel(
    const std::string& id,
    int number,
    const std::string& name)
{
    VdrChannel value;
    value.id = id;
    value.number = number;
    value.name = name;
    value.provider = "provider";
    value.group = "group";
    value.radio = false;
    value.encrypted = false;
    value.enabled = true;
    return value;
}
}

int main()
{
    const std::string filename =
        "/tmp/vdr-suite-channel-cache-repository-test.sqlite";
    std::remove(filename.c_str());

    {
        Database database;
        assert(database.open(filename));

        VdrChannelCacheRepository repository(database);
        assert(repository.ensureSchema());
        assert(repository.replaceChannelsForBackend(
            "default",
            {channel("C-1", 1, "Das Erste"),
             channel("C-2", 2, "ZDF")}));
        assert(repository.replaceChannelsForBackend(
            "remote",
            {channel("R-1", 1, "Remote One")}));

        assert(repository.countForBackend("default") == 2);
        assert(repository.countForBackend("remote") == 1);

        const std::vector<VdrChannel> initial =
            repository.findAllForBackend("default");
        assert(initial.size() == 2);
        assert(initial.front().id == "C-1");
        assert(initial.front().name == "Das Erste");

        // Any physical write to the unchanged backend would now fail.
        assert(database.execute(
            "CREATE TRIGGER reject_same_delete BEFORE DELETE ON vdr_channel_cache "
            "WHEN OLD.backend_id='default' BEGIN SELECT RAISE(ABORT,'delete'); END;"
            "CREATE TRIGGER reject_same_insert BEFORE INSERT ON vdr_channel_cache "
            "WHEN NEW.backend_id='default' BEGIN SELECT RAISE(ABORT,'insert'); END;"
            "CREATE TRIGGER reject_same_update BEFORE UPDATE ON vdr_channel_cache "
            "WHEN OLD.backend_id='default' BEGIN SELECT RAISE(ABORT,'update'); END;"));
        assert(repository.replaceChannelsForBackend("default", {
            channel("C-2", 2, "ZDF"), channel("", 0, "Ignored"),
            channel("C-1", 1, "Das Erste")}));
        assert(database.execute(
            "DROP TRIGGER reject_same_delete; DROP TRIGGER reject_same_insert;"
            "DROP TRIGGER reject_same_update;"));

        // The old duplicate-ID failure must still roll back the full set.
        assert(!repository.replaceChannelsForBackend("default", {
            channel("C-1", 1, "Das Erste"), channel("C-1", 1, "Das Erste")}));
        assert(repository.countForBackend("default") == 2);

        auto changed = channel("C-2", 2, "ZDF");
        changed.encrypted = true;
        changed.enabled = false;
        changed.radio = true;
        changed.provider = "changed provider";
        changed.group = "changed group";
        assert(repository.replaceChannelsForBackend("default", {
            channel("C-1", 1, "Das Erste"), changed}));
        const auto changedRows = repository.findAllForBackend("default");
        assert(changedRows.size() == 2 && changedRows.back().encrypted &&
               changedRows.back().radio && !changedRows.back().enabled &&
               changedRows.back().provider == changed.provider &&
               changedRows.back().group == changed.group);
        assert(repository.replaceChannelsForBackend("default", {}));
        assert(repository.countForBackend("default") == 0);
        assert(repository.replaceChannelsForBackend("default", {}));
        assert(repository.countForBackend("remote") == 1);
        std::cout << "CHANNEL_CACHE_UNCHANGED_NO_WRITES=PASS\n";

        assert(repository.replaceChannelsForBackend(
            "default",
            {channel("C-2", 7, "ZDF HD")}));
        assert(repository.countForBackend("default") == 1);
        assert(repository.countForBackend("remote") == 1);

        const std::vector<VdrChannel> replaced =
            repository.findAllForBackend("default");
        assert(replaced.size() == 1);
        assert(replaced.front().id == "C-2");
        assert(replaced.front().number == 7);
        assert(replaced.front().name == "ZDF HD");
    }

    {
        Database database;
        assert(database.open(filename));
        VdrChannelCacheRepository repository(database);
        const std::vector<VdrChannel> persisted =
            repository.findAllForBackend("default");
        assert(persisted.size() == 1);
        assert(persisted.front().name == "ZDF HD");
        assert(repository.countForBackend("remote") == 1);
    }

    std::remove(filename.c_str());
    std::cout << "vdr channel cache repository ok\n";
    return 0;
}
