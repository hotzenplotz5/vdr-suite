#include "services.h"
#include "suitebridge_tvscraper_adapter.h"
#include "suitebridge_image_dimensions.h"

#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <string>

namespace {
std::string logLine;
std::string imagePath;
int imageCalls = 0;
int dimensionCalls = 0;
tvType videoType = tNone;

class FakeVideo : public cScraperVideo {
public:
  tvType getVideoType() override { return videoType; }
  int getDbId() override { return 0; }
  int getEpisodeNumber() override { return 0; }
  int getSeasonNumber() override { return 0; }
  bool getOverview(std::string *, std::string *, std::string *, int *,
                   std::string *, int *, std::string *) override { return false; }
  cTvMedia getImage(cImageLevels, cOrientations, bool fullPath) override {
    assert(fullPath);
    ++imageCalls;
    cTvMedia media;
    media.path = imagePath;
    return media;
  }
  std::vector<cTvMedia> getImages(eOrientation, int, bool) override { return {}; }
  std::vector<std::unique_ptr<cCharacter>> getCharacters(bool) override { return {}; }
  int getDurationDeviation() override { return 0; }
  int getHD() override { return 0; }
  int getLanguage() override { return 0; }
  bool getMovieOrTv(std::string *, std::string *, std::string *, std::string *,
      std::vector<std::string> *, std::string *, std::string *, bool *, int *,
      float *, float *, int *, std::vector<std::string> *, std::string *, int *,
      int *, int *, std::string *, std::string *, std::vector<std::string> *,
      int *) override { return false; }
  bool getEpisode(std::string *, std::string *, int *, std::string *, int *,
      float *, int *, std::string *) override { return false; }
};
class FakePlugin : public cPlugin {
public:
  bool Service(const char *name, void *data) override {
    assert(std::string(name) == "GetScraperVideo");
    auto &request = *static_cast<cGetScraperVideo *>(data);
    assert(request.m_event && !request.m_recording);
    request.m_scraperVideo = std::make_unique<FakeVideo>();
    return true;
  }
} plugin;
} // namespace

cPlugin *cPluginManager::CallFirstService(const char *name, void *data) {
  return plugin.Service(name, data) ? &plugin : nullptr;
}
void isyslog(const char *format, ...) {
  char line[1024];
  va_list args;
  va_start(args, format);
  std::vsnprintf(line, sizeof line, format, args);
  va_end(args);
  logLine = line;
}
bool SuiteBridgeReadImageDimensions(const std::string &path,
    SuiteBridgeImageDimensions &dimensions) noexcept {
  ++dimensionCalls;
  if (path != "/valid.jpg") return false;
  dimensions = {640, 360};
  return true;
}
int main() {
  const cEvent event;
  const SuiteBridgeTvScraperAdapter adapter;
  // tNone may have valid EPG artwork; empty is NOT an invalid file.
  assert(!adapter.ResolvePreferredArtwork(event).Valid());
  assert(imageCalls == 1 && dimensionCalls == 0);
  assert(logLine.find("result=no-artwork") != std::string::npos);
  imagePath = "/missing.jpg";
  assert(!adapter.ResolvePreferredArtwork(event).Valid());
  assert(imageCalls == 2 && dimensionCalls == 1);
  assert(logLine.find("result=invalid-artwork-file") != std::string::npos);
  imagePath = "/valid.jpg";
  for (auto type : {tNone, tMovie, tSeries}) {
    videoType = type;
    const auto artwork = adapter.ResolvePreferredArtwork(event);
    assert(artwork.Valid() && artwork.width == 640 && artwork.height == 360);
    assert(logLine.find("result=artwork") != std::string::npos);
  }
  assert(imageCalls == 5 && dimensionCalls == 4);
}
