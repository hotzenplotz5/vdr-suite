#pragma once

#include <functional>
#include <memory>
#include <string>

class ApiRouter;
class Database;
class IHttpServer;
class SimpleHttpListener;
class HttpListenerWakeup;
class VdrRecordingQueryService;
class MusicMediaSessionRuntime;
class MediaByteSessionRuntime;
class LiveMediaSessionController;
class DeviceLiveEventHub;
namespace vdrsuite::agent::native_replay { struct Observation; }

int runRecordingMediaHttpRuntime(
    Database& database,
    ApiRouter& apiRouter,
    VdrRecordingQueryService& recordingQueryService,
    std::unique_ptr<IHttpServer>& httpServer,
    std::unique_ptr<SimpleHttpListener>& httpListener,
    const std::string& listenHost,
    int listenPort,
    std::function<bool()> shouldStop,
    std::function<void()> onTick,
    const HttpListenerWakeup& lifecycleWakeup,
    std::function<void(const std::string&)> onIndexCompleted,
    MusicMediaSessionRuntime*& musicRuntime,
    MediaByteSessionRuntime*& byteRuntime,
    LiveMediaSessionController*& liveController,
    std::shared_ptr<DeviceLiveEventHub> eventHub,
    std::function<bool(const vdrsuite::agent::native_replay::Observation&)> consumeNativeReplay);
