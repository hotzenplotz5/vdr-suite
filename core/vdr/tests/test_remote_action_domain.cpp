#include "RemoteActionDomain.h"

#include <cassert>

int main()
{
    assert(remoteActionTypeFromName("up") == RemoteActionType::Up);
    assert(remoteActionTypeFromName("volumeUp") == RemoteActionType::VolumeUp);
    assert(remoteActionTypeFromName("switchChannel") == RemoteActionType::SwitchChannel);
    assert(remoteActionTypeFromName("Volume+") == RemoteActionType::Invalid);
    assert(remoteActionTypeFromName("seq") == RemoteActionType::Invalid);
    assert(remoteActionTypeName(RemoteActionType::FastForward) == "fastForward");
    assert(isRemoteActionAllowlisted(RemoteActionType::Previous));
    assert(!isRemoteActionAllowlisted(RemoteActionType::Invalid));
    assert(isRemoteActionRequestToken("remote-4711", 128));
    assert(!isRemoteActionRequestToken("", 128));
    assert(!isRemoteActionRequestToken("bad token", 128));
    RemoteActionRequest pip;
    pip.action = remoteActionTypeFromName("pipStatus");
    assert(remotePipOption(pip) == "");
    pip.action = remoteActionTypeFromName("pipCorner");
    assert(remotePipOption(pip) == "corner");
    pip.action = RemoteActionType::PipChannel;
    pip.channelId = "C-1-2-3";
    assert(remotePipOption(pip) == "C-1-2-3");
    pip.channelId = "up";
    assert(!remotePipOption(pip));
    pip.channelId = "1\r\nPLUG";
    assert(!remotePipOption(pip));
    return 0;
}
