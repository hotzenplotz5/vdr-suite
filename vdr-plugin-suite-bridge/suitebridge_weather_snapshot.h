// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef VDR_SUITE_BRIDGE_WEATHER_SNAPSHOT_H
#define VDR_SUITE_BRIDGE_WEATHER_SNAPSHOT_H
#include "suitebridge_command_result.h"
#include "suitebridge_weather_service.h"
#include "suitebridge_json_text.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>

namespace suitebridge_weather {
inline void Number(std::ostringstream &out, float value)
{
  if (std::isfinite(value)) out << value;
  else out << "null";
}
inline void Text(std::ostringstream &out, const std::string &value)
{
  suitebridge_json::AppendText(out, std::string_view(value).substr(0, 512));
}
inline void Point(std::ostringstream &out, const cServiceWeatherPointV1 &p)
{
  out << "{\"timeStamp\":" << p.timeStamp;
  const auto number = [&](const char *name, float value) {
    out << ",\"" << name << "\":";
    Number(out, value);
  };
  const auto text = [&](const char *name, const std::string &value) {
    out << ",\"" << name << "\":";
    Text(out, value);
  };
  number("temperature", p.temperature);
  number("apparentTemperature", p.apparentTemperature);
  number("minTemperature", p.minTemperature);
  number("maxTemperature", p.maxTemperature);
  text("summary", p.summary);
  text("icon", p.icon);
  number("precipitationAmount", p.precipitationAmount);
  number("precipitationProbability", p.precipitationProbability);
  text("precipitationType", p.precipitationType);
  number("humidity", p.humidity);
  number("windSpeed", p.windSpeed);
  out << ",\"windBearing\":" << p.windBearing;
  number("visibility", p.visibility);
  number("cloudCover", p.cloudCover);
  number("pressure", p.pressure);
  out << ",\"sunrise\":" << p.sunrise << ",\"sunset\":" << p.sunset << '}';
}
inline void Points(std::ostringstream &out, const std::vector<cServiceWeatherPointV1> &points, std::size_t limit)
{
  out << '[';
  for (std::size_t i = 0; i < std::min(points.size(), limit); ++i) {
    if (i) out << ',';
    Point(out, points[i]);
  }
  out << ']';
}
inline bool SameConfig(const cServiceWeatherConfigV1 &a, const cServiceWeatherConfigV1 &b)
{
  return a.city == b.city && a.latitude == b.latitude && a.longitude == b.longitude &&
    a.updateInterval == b.updateInterval && a.apiKeyConfigured == b.apiKeyConfigured &&
    a.refreshPending == b.refreshPending;
}
inline void Config(std::ostringstream &out, const cServiceWeatherConfigV1 &c)
{
  out << "{\"city\":";
  Text(out, c.city);
  out << ",\"latitude\":";
  Number(out, c.latitude);
  out << ",\"longitude\":";
  Number(out, c.longitude);
  out << ",\"updateInterval\":" << c.updateInterval
      << ",\"apiKeyConfigured\":" << (c.apiKeyConfigured ? "true" : "false")
      << ",\"refreshPending\":" << (c.refreshPending ? "true" : "false") << '}';
}
} // namespace suitebridge_weather

// Background provider lane, bounded copy only, no network or disk.
// A provider supporting only the merged forecast service is still usable.
template<class ServiceCaller>
SuiteBridgeCommandResult ReadSuiteBridgeWeatherSnapshot(const std::string &payload, ServiceCaller call)
{
  if (!payload.empty()) return {true, 501, "weather_snapshot_payload_invalid"};
  cServiceWeatherConfigV1 before{}, after{};
  const bool configAvailable = call("Weatherforecast-GetConfig-v1.0", &before);
  cServiceWeatherForecastV1 forecast{};
  if (!call("Weatherforecast-GetForecast-v1.0", &forecast))
    return {false, 0, "weather_provider_unavailable"};
  if (configAvailable && (!call("Weatherforecast-GetConfig-v1.0", &after) ||
      !suitebridge_weather::SameConfig(before, after)))
    return {true, 451, "weather_configuration_changed"};
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::setprecision(std::numeric_limits<float>::max_digits10);
  out << "{\"schema\":1,\"config\":";
  if (configAvailable) suitebridge_weather::Config(out, after);
  else out << "null";
  out << ",\"currentIsForecast\":" << (forecast.hasCurrent && forecast.currentIsForecast ? "true" : "false")
      << ",\"current\":";
  if (forecast.hasCurrent) suitebridge_weather::Point(out, forecast.current);
  else out << "null";
  out << ",\"hourly\":";
  suitebridge_weather::Points(out, forecast.hourly, 16);
  out << ",\"daily\":";
  suitebridge_weather::Points(out, forecast.daily, 7);
  out << '}';
  const auto result = out.str();
  if (result.size() > 131072) return {true, 451, "weather_snapshot_too_large"};
  return {true, 900, result};
}
#endif
